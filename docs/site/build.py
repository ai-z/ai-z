"""Build the static AI-Z documentation alongside the optional Pages APT tree."""
import argparse
import json
import shutil
from email import message_from_string
from pathlib import Path
from urllib.parse import urljoin, urlsplit

import markdown
from bs4 import BeautifulSoup
from jinja2 import Environment, FileSystemLoader
from pygments import highlight
from pygments.formatters import HtmlFormatter
from pygments.lexers import get_lexer_by_name

SITE = Path(__file__).resolve().parent
ROOT = SITE.parents[1]
ORIGIN = "https://www.ai-z.org"
# The source path doubles as the public Markdown URL.
NAV = {
    "Get started": [
        ("index.md", "Overview", "home"),
        ("installation.md", "Installation", "download"),
    ],
    "User guide": [
        ("monitoring.md", "Monitoring", "activity"),
        ("processes.md", "Processes", "list"),
        ("hardware.md", "Hardware", "chip"),
        ("custom-views/index.md", "Custom views", "grid"),
        ("assistants.md", "Coding assistants", "sparkles"),
    ],
    "Benchmarks": [
        ("benchmarks.md", "Run benchmarks", "gauge"),
        ("methodology.md", "Under the hood", "layers"),
    ],
    "Python": [
        ("python.md", "Python guide", "code"),
        ("python-api.md", "API reference", "book"),
    ],
    "Reference": [
        ("cli.md", "CLI reference", "terminal"),
        ("amd-linux.md", "AMD on Linux", "card"),
    ],
}


def apt_version(output):
    versions = set()
    for index in (output / "dists/stable/main").glob("binary-*/Packages"):
        for paragraph in index.read_text(encoding="utf-8").split("\n\n"):
            package = message_from_string(paragraph)
            if package["Package"] == "ai-z" and package["Version"]:
                versions.add(package["Version"].strip())
    if len(versions) != 1:
        raise SystemExit("Expected one AI-Z version in the stable APT package indexes")
    return versions.pop()


def write(output, path, content):
    dest = output / path.lstrip("/")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(content, encoding="utf-8")


def read_page(source, filename, label, icon, group):
    path = "docs/" + filename
    # Older APT artifacts only have a README and a few guides.
    if filename == "index.md" and not (source / path).exists():
        path = "README.md"
    raw = (source / path).read_text(encoding="utf-8")
    body = BeautifulSoup(markdown.markdown(raw, extensions=["tables", "fenced_code", "toc"]), "html.parser")
    slug = filename.removesuffix("/index.md").removesuffix(".md")
    url = "/docs/" if filename == "index.md" else f"/docs/{slug}/"
    title = body.h1.extract().get_text(strip=True)
    return dict(group=group, label=label, icon=icon, url=url, title=title, raw=raw,
                path="/" + path, body=body, description=body.p.get_text(strip=False) if body.p else "")


def prepare(page, routes, search):
    body = page["body"]
    for link in body.select("a[href], img[src]"):
        attr = "href" if link.name == "a" else "src"
        value = link[attr]
        if value.startswith("#") or urlsplit(value).scheme:
            continue
        target = urlsplit(urljoin(page["path"], value))
        link[attr] = routes.get(target.path, target.path) + ("#" + target.fragment if target.fragment else "")

    # Index by section so search results jump straight to the matching passage.
    page["toc"] = []
    section = dict(title=page["title"], heading="", url=page["url"], text="")
    search.append(section)
    for tag in body.find_all(recursive=False):
        if tag.name in ("h2", "h3"):
            heading = dict(id=tag["id"], text=tag.get_text(), level=tag.name)
            page["toc"].append(heading)
            section = dict(title=page["title"], heading=heading["text"],
                           url=page["url"] + "#" + heading["id"], text="")
            search.append(section)
        section["text"] += " " + tag.get_text(" ", strip=True)

    for table in body.find_all("table"):
        table.wrap(body.new_tag("div", attrs={"class": "table-wrap", "tabindex": "0"}))
    for code in body.select("pre > code"):
        lang = code.get("class", ["language-text"])[0].removeprefix("language-")
        snippet = code.get_text()
        lexer = get_lexer_by_name(lang, stripnl=False, ensurenl=False)
        html = highlight(snippet, lexer, HtmlFormatter(nowrap=True))
        # Keep whitespace-only tokens, including Python indentation, inside a pre.
        highlighted = BeautifulSoup(f"<pre>{html}</pre>", "html.parser")
        code.clear()
        code.extend(list(highlighted.pre.contents))
        if code.get_text() != snippet:
            raise SystemExit(f"Syntax highlighting changed a code sample in {page['path']}")
        code.parent.wrap(body.new_tag("div", attrs={"class": "snippet", "data-lang": lang}))


def build(output, release):
    source = release or ROOT
    version = apt_version(output) if release else "Development"
    env = Environment(loader=FileSystemLoader(SITE), autoescape=True, trim_blocks=True, lstrip_blocks=True)
    template = env.get_template("page.html")
    pages = []
    for group, entries in NAV.items():
        for filename, label, icon in entries:
            if filename != "index.md" and not (source / "docs" / filename).exists():
                if release and not (source / "docs/index.md").exists():
                    continue
                raise SystemExit(f"Missing documentation page: {filename}")
            # Installation options can change between releases, e.g. a new Ubuntu PPA.
            page_source = ROOT if filename == "installation.md" else source
            pages.append(read_page(page_source, filename, label, icon, group))

    shutil.copytree(SITE / "static", output / "assets/docs", dirs_exist_ok=True)
    shutil.copyfile(ROOT / "assets/favicon.ico", output / "favicon.ico")
    shutil.copyfile(ROOT / "assets/logo.png", output / "assets/logo.png")
    if (source / "screenshots").is_dir():
        shutil.copytree(source / "screenshots", output / "screenshots", dirs_exist_ok=True)
    for preset in (source / "examples/views").glob("*.json"):
        dest = output / "examples/views" / preset.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(preset, dest)

    routes = {p["path"]: p["url"] for p in pages}
    search = []
    llms = ["# AI-Z", "", "> Terminal monitoring, hardware benchmarks and Python telemetry.", ""]
    for i, page in enumerate(pages):
        prepare(page, routes, search)
        if page["path"] == "/docs/index.md":
            page["intro"] = page["body"].p.extract()
        html = template.render(
            page=page, pages=pages, version=version, origin=ORIGIN,
            prev=pages[i - 1] if i else None,
            next=pages[i + 1] if i + 1 < len(pages) else None,
        )
        write(output, page["url"] + "index.html", html)
        write(output, page["path"], page["raw"])
        llms.append(f'- [{page["title"]}]({ORIGIN}{page["path"]})')
    write(output, "llms.txt", "\n".join(llms) + "\n")
    write(output, "docs/search.json", json.dumps(search, ensure_ascii=False))
    if "/docs/index.md" in routes:
        homepage = env.get_template("landing.html").render(origin=ORIGIN, version=version)
    else:
        homepage = '<meta http-equiv="refresh" content="0;url=/docs/"><a href="/docs/">AI-Z documentation</a>'
    write(output, "index.html", homepage)
    check_links(output, ["/", *routes.values()])
    print(f"Built homepage and {len(pages)} guides ({version}) in {output}")


def check_links(output, urls):
    """Check the generated site, including in-page anchors and downloadable presets."""
    docs = {}
    for url in urls:
        path = output / url.lstrip("/") / "index.html"
        docs[url] = BeautifulSoup(path.read_text(encoding="utf-8"), "html.parser")
    for url, doc in docs.items():
        for link in doc.select("[href], [src]"):
            target = urlsplit(urljoin(url, link.get("href") or link.get("src")))
            if target.scheme or target.netloc:
                continue
            if target.path in docs:
                if not target.fragment or docs[target.path].find(id=target.fragment):
                    continue
            elif (output / target.path.lstrip("/")).is_file():
                continue
            raise SystemExit(f"Broken link in {url}: {target.geturl()}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "build/site")
    parser.add_argument("--release-source", type=Path, help="Checkout matching the APT packages in --output")
    args = parser.parse_args()
    build(args.output, args.release_source)
