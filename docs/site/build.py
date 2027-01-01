"""Build the static AI-Z documentation alongside the optional Pages APT tree."""
import argparse
import hashlib
import io
import json
import posixpath
import re
import shutil
import subprocess
import zipfile
from collections import Counter
from email import message_from_string
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import urljoin, urlsplit

import markdown
from bs4 import BeautifulSoup
from jinja2 import Environment, FileSystemLoader, StrictUndefined
from pygments import highlight
from pygments.formatters import HtmlFormatter
from pygments.lexers import get_lexer_by_name

SITE = Path(__file__).resolve().parent
ROOT = SITE.parents[1]
ORIGIN = "https://www.ai-z.org"
RELEASE_TAG = re.compile(r"v[0-9]+\.[0-9]+\.[0-9]+")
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
    "GPUs": [
        ("gpus/intel.md", "Intel GPUs", "card"),
        ("gpus/amd.md", "AMD GPUs", "card"),
        ("gpus/nvidia.md", "NVIDIA GPUs", "card"),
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
        ("cpp.md", "C++ SDK", "code"),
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


def release_tags():
    if not (ROOT / ".git").exists() or not shutil.which("git"):
        return []
    tags = subprocess.check_output(["git", "tag", "--sort=-version:refname"], cwd=ROOT, text=True)
    return [tag for tag in tags.splitlines() if RELEASE_TAG.fullmatch(tag)]


def archive_releases(directory, tags):
    """Read tagged content without checking out or running historical site builders."""
    archives = {}
    for tag in tags:
        if not RELEASE_TAG.fullmatch(tag):
            raise SystemExit(f"Invalid release tag: {tag}")
        ref = "refs/tags/" + tag
        # The earliest releases predate examples/views.
        paths = subprocess.check_output(
            ["git", "ls-tree", "--name-only", ref, "--",
             "README.md", "docs", "screenshots", "examples/views", "assets/logo.png"],
            cwd=ROOT, text=True).splitlines()
        data = subprocess.check_output(["git", "archive", "--format=zip", ref, "--", *paths], cwd=ROOT)
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            archive.extractall(directory / tag)
        archives[tag] = directory / tag
    return archives


def write(output, path, content):
    dest = output / path.lstrip("/")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text(content, encoding="utf-8")


def docs_prefix(lang):
    return "/docs/" if lang == "en" else f"/docs/{lang}/"


def read_page(source, filename, lang, base):
    path = docs_prefix(lang).lstrip("/") + filename
    # Older APT artifacts only have a README and a few guides.
    if filename == "index.md" and not (source / path).exists():
        path = "README.md"
    raw = (source / path).read_text(encoding="utf-8")
    extensions = ["tables", "fenced_code", "toc"]
    if lang != "en":
        # Translated headings use explicit IDs so section links work in every language.
        extensions.append("attr_list")
    body = BeautifulSoup(markdown.markdown(raw, extensions=extensions), "html.parser")
    slug = filename.removesuffix("/index.md").removesuffix(".md")
    prefix = base + docs_prefix(lang)
    url = prefix if filename == "index.md" else f"{prefix}{slug}/"
    title = body.h1.extract().get_text(strip=True)
    return dict(url=url, title=title, raw=raw, path=base + "/" + path, body=body,
                sections=[h["id"] for h in body.select("h2, h3")],
                description=body.p.get_text(strip=False) if body.p else "")


def read_guides(source, locales, base):
    guides = {}
    legacy = source != ROOT and not (source / "docs/index.md").exists()
    for entries in NAV.values():
        for filename, _, _ in entries:
            # Keep installation options current on the default site. Pinned tags stay intact.
            root = ROOT if not base and not legacy and filename == "installation.md" else source
            if not (root / "docs" / filename).is_file():
                if source == ROOT:
                    raise SystemExit(f"Missing documentation page: {filename}")
                # Releases can predate any guide. Early ones use the README as their overview.
                if not (legacy and filename == "index.md"):
                    continue
            editions = {"en": read_page(root, filename, "en", base)}
            for lang in locales:
                if lang != "en" and not legacy and (root / "docs" / lang / filename).is_file():
                    editions[lang] = read_page(root, filename, lang, base)
            guides[filename] = editions
    return guides


def translation_markers(page):
    body = page["body"]
    # Inline commands and identifiers can move within a translated sentence.
    return {
        "section IDs": [(h.name, h["id"]) for h in body.select("h2, h3")],
        "inline code": Counter(code.get_text() for code in body.select("code") if code.parent.name != "pre"),
        "code samples": [(code.get("class"), code.get_text()) for code in body.select("pre > code:not(.language-text)")],
        "prompt count": len(body.select("pre > code.language-text")),
    }


def check_translations(guides, locales, source):
    errors = []
    for lang, strings in locales.items():
        if lang == "en":
            continue
        for group in (None, "nav", "messages"):
            expected = locales["en"][group] if group else locales["en"]
            actual = strings.get(group, {}) if group else strings
            if actual.keys() != expected.keys():
                errors.append(f"{lang} {group or 'interface'} keys differ: {actual.keys() ^ expected.keys()}")
        # Match the release checkout for guides and the website checkout for installation.
        recorded = {}
        for root in {ROOT, source}:
            sources = root / "docs" / lang / "sources.json"
            recorded[root] = json.loads(sources.read_text(encoding="utf-8")) if sources.exists() else {}
        for filename, editions in guides.items():
            name = f"docs/{lang}/{filename}"
            original = editions["en"]
            digest = hashlib.sha256(original["raw"].encode()).hexdigest()
            if lang not in editions:
                errors.append(f"Missing translation: {name}")
                continue
            root = ROOT if filename == "installation.md" else source
            if recorded[root].get(filename) != digest:
                errors.append(f"Review {name} and update docs/{lang}/sources.json (English SHA-256 {digest})")
            translated = translation_markers(editions[lang])
            for label, expected in translation_markers(original).items():
                if expected != translated[label]:
                    errors.append(f"Check {label} in {name}")
    if errors:
        raise SystemExit("\n".join(errors))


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


def export_markdown(page, fallbacks):
    """Retarget links to missing guides, preserving code, fragments and link titles."""
    if not fallbacks:
        return page["raw"]

    def retarget(match):
        path = match["path"]
        if path:
            target = fallbacks.get(urljoin(page["path"], path))
            if target:
                return "](" + posixpath.relpath(target, posixpath.dirname(page["path"]))
        return match[0]

    # Skip fenced examples and inline code before matching inline link destinations.
    return re.sub(r"(?P<code>`+|~{3,}).*?(?P=code)|\]\((?P<path>[^()\s?#]+\.md)(?=[?#\s)])",
                  retarget, page["raw"], flags=re.DOTALL)


def version_links(versions, filename, lang):
    for base, guides in versions.items():
        editions = guides.get(filename, guides["index.md"])
        target = editions.get(lang, editions["en"])
        yield dict(base=base, url=target["url"], fallback=lang not in editions,
                   overview=filename not in guides,
                   sections=target["sections"] if filename in guides else [])


def render_docs(output, template, versions, locales, lang, base, latest):
    guides = versions[base]
    strings = locales[lang]
    prefix = base + docs_prefix(lang)
    llms_path = base + "/llms.txt" if lang == "en" else prefix + "llms.txt"
    pages = []
    routes = {}
    fallbacks = {}
    for group, entries in NAV.items():
        for filename, label, icon in entries:
            if filename not in guides:
                continue
            editions = guides[filename]
            target = editions.get(lang, editions["en"])
            # Resolve links to missing translations to the English page.
            if lang not in editions:
                fallbacks[prefix + filename] = target["path"]
            routes[prefix + filename] = target["url"]
            routes[target["path"]] = target["url"]
            pages.append(dict(filename=filename, group=strings["nav"][group], icon=icon,
                              label=strings["nav"][label], url=target["url"], fallback=lang not in editions))

    search = []
    llms = ["# AI-Z", "", "> " + strings["summary"], ""]
    for i, item in enumerate(pages):
        editions = guides[item["filename"]]
        if item["fallback"]:
            continue
        page = editions[lang]
        # Archived overviews describe the version menu on the current site.
        if page["path"] == prefix + "index.md" and "`master`" in page["raw"]:
            for code in page["body"].select("p > code"):
                if code.string == "master":
                    code.string = "main"
            page["raw"] = page["raw"].replace("`master`", "`main`")
        prepare(page, routes, search)
        if page["path"] == prefix + "index.md":
            page["intro"] = page["body"].p.extract()
        html = template.render(
            page=page, pages=pages, version=base.lstrip("/") or latest, origin=ORIGIN,
            base=base, latest=latest, versions=version_links(versions, item["filename"], lang),
            lang=lang, t=strings, locales=locales, editions=editions, prefix=prefix,
            llms_path=llms_path, routes=routes,
            prev=pages[i - 1] if i else None,
            next=pages[i + 1] if i + 1 < len(pages) else None,
        )
        write(output, page["url"] + "index.html", html)
        write(output, page["path"], export_markdown(page, fallbacks))
        llms.append(f'- [{page["title"]}]({ORIGIN}{page["path"]})')
    write(output, llms_path, "\n".join(llms) + "\n")
    write(output, prefix + "search.json", json.dumps(search, ensure_ascii=False))


def preserve_master_links(output, guides):
    # Static Pages hosting needs a redirect per guide and real files for downloads.
    shutil.copytree(output / "main", output / "master", dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("index.html"))
    for editions in guides.values():
        for page in editions.values():
            url = page["url"]
            write(output, "/master" + url.removeprefix("/main") + "index.html",
                  '<!doctype html><meta charset="utf-8"><title>AI-Z</title>'
                  f'<link rel="canonical" href="{ORIGIN}{url}">'
                  f'<script>location.replace("{url}" + location.search + location.hash)</script>'
                  f'<noscript><meta http-equiv="refresh" content="0;url={url}"></noscript>'
                  f'<a href="{url}">AI-Z</a>')


def copy_guide_assets(source, output):
    # The original README from early releases links to its own logo.
    if not (source / "docs/index.md").exists() and (source / "assets/logo.png").is_file():
        (output / "assets").mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / "assets/logo.png", output / "assets/logo.png")
    if (source / "screenshots").is_dir():
        shutil.copytree(source / "screenshots", output / "screenshots", dirs_exist_ok=True)
    for preset in (source / "examples/views").glob("*.json"):
        dest = output / "examples/views" / preset.name
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(preset, dest)


def build(output, release=None, check=False, *, archives=None):
    # The first archive supplies the unversioned site. Explicit APT previews can
    # also use a checkout without Git metadata or locally available tags.
    if release:
        name = apt_version(output)
        if not re.fullmatch(r"[0-9][0-9a-zA-Z.+~-]*", name):
            raise SystemExit(f"Invalid AI-Z package version: {name}")
        archives = {"v" + name: release}
    latest = next(iter(archives or {}), None)
    sources = {"": ROOT}
    if latest:
        sources = {"": archives[latest], "/main": ROOT,
                   **{"/" + tag: source for tag, source in archives.items()}}
    env = Environment(loader=FileSystemLoader(SITE), autoescape=True, trim_blocks=True,
                      lstrip_blocks=True, undefined=StrictUndefined)
    locales = {path.stem: json.loads(path.read_text(encoding="utf-8"))
               for path in sorted((SITE / "locales").glob("*.json"))}
    versions = {base: read_guides(source, locales, base) for base, source in sources.items()}
    if check:
        # Historical releases may have only some translations or none at all.
        current = versions[""] if release else versions.get("/main", versions[""])
        check_translations(current, locales, release or ROOT)

    shutil.copytree(SITE / "static", output / "assets/docs", dirs_exist_ok=True)
    shutil.copyfile(ROOT / "assets/favicon.ico", output / "favicon.ico")
    shutil.copyfile(ROOT / "assets/logo.png", output / "assets/logo.png")
    template = env.get_template("page.html")
    urls = []
    for base, guides in versions.items():
        copy_guide_assets(sources[base], output / base.lstrip("/"))
        for lang in locales:
            if any(lang in editions for editions in guides.values()):
                render_docs(output, template, versions, locales, lang, base, latest)
        urls.extend(page["url"] for editions in guides.values() for page in editions.values())
    if "/main" in versions:
        preserve_master_links(output, versions["/main"])
    if versions[""]["index.md"]["en"]["path"] == "/docs/index.md":
        homepage = env.get_template("landing.html").render(
            origin=ORIGIN, version=latest or "Development", t=locales["en"], lang="en",
            has_dmon=(sources[""] / "screenshots/dmon.png").is_file())
    else:
        homepage = '<meta http-equiv="refresh" content="0;url=/docs/"><a href="/docs/">AI-Z documentation</a>'
    write(output, "index.html", homepage)
    check_links(output, ["/", *urls])
    print(f"Built homepage and {len(urls)} guides ({latest or 'Development'}) in {output}")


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
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--release-source", type=Path, help="Checkout matching the APT packages in --output")
    mode.add_argument("--releases", nargs="+", help="Published release tags, latest first (default: local stable tags)")
    mode.add_argument("--development", action="store_true", help="Preview just the working tree at /docs/")
    parser.add_argument("--check-translations", action="store_true",
                        help="Fail on missing or outdated translations and inconsistent examples or anchors")
    args = parser.parse_args()
    with TemporaryDirectory() as directory:
        archives = {}
        if not args.development and not args.release_source:
            archives = archive_releases(Path(directory), args.releases or release_tags())
        build(args.output, args.release_source, args.check_translations, archives=archives)
