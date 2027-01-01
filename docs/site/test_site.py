"""Regression tests for the static documentation builder."""
import json
import shutil
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from urllib.parse import urljoin, urlsplit

import markdown
from bs4 import BeautifulSoup

import build


class DocumentationTests(unittest.TestCase):
    def setUp(self):
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.output = Path(directory.name) / "site"

    def read(self, path):
        return (self.output / path.lstrip("/")).read_text(encoding="utf-8")

    def page(self, path):
        return BeautifulSoup(self.read(path + "index.html"), "html.parser")

    def assert_markdown_links(self):
        for file in self.output.rglob("*.md"):
            path = "/" + file.relative_to(self.output).as_posix()
            html = markdown.markdown(self.read(path), extensions=["tables", "fenced_code", "attr_list"])
            for link in BeautifulSoup(html, "html.parser").select("a[href]"):
                target = urlsplit(urljoin(path, link["href"]))
                if not target.netloc and target.path.endswith(".md"):
                    self.assertTrue((self.output / target.path.lstrip("/")).is_file(),
                                    f"Broken Markdown link in {path} to {target.geturl()}")

    def test_translated_site(self):
        build.build(self.output, release=None, check=True)
        self.assert_markdown_links()
        prefixes = {"en": "/docs/", "zh-CN": "/docs/zh-CN/", "ja": "/docs/ja/"}
        for lang, prefix in prefixes.items():
            with self.subTest(lang=lang):
                page = self.page(prefix + "custom-views/")
                self.assertEqual(page.html["lang"], lang)
                self.assertEqual(page.select_one('link[rel="canonical"]')["href"],
                                 build.ORIGIN + prefix + "custom-views/")
                for code, root in prefixes.items():
                    self.assertEqual(page.select_one(f'.languages a[lang="{code}"]')["href"],
                                     root + "custom-views/")
                    self.assertEqual(page.select_one(f'link[hreflang="{code}"]')["href"],
                                     build.ORIGIN + root + "custom-views/")
                raw = page.select_one('link[type="text/markdown"]')["href"]
                self.assertEqual(raw, prefix + "custom-views/index.md")
                self.assertEqual(self.read(raw), (build.ROOT / raw.lstrip("/")).read_text(encoding="utf-8"))
                self.assertIn(build.ORIGIN + raw, self.read("/llms.txt" if lang == "en" else prefix + "llms.txt"))
                index = page.select_one("#search")["data-index"]
                self.assertEqual(index, prefix + "search.json")
                sections = json.loads(self.read(index))
                self.assertIn(prefix + "custom-views/#pcie-readings", {s["url"] for s in sections})
                self.assertEqual({s["url"] for s in sections if not s["heading"]},
                                 {a["href"] for a in page.select(".sidebar a:not(.version)")})
                self.assertTrue(all(s["url"].startswith(prefix) for s in sections))

    def test_release_with_missing_and_stale_translations(self):
        source = self.output.parent / "release"
        for folder in ("docs", "screenshots", "examples/views"):
            shutil.copytree(build.ROOT / folder, source / folder)
        (source / "docs/ja/cli.md").unlink()
        (source / "docs/ja/amd-linux.md").unlink()
        (source / "docs/zh-CN/python.md").unlink()
        overview = source / "docs/index.md"
        overview.write_text(overview.read_text(encoding="utf-8").replace("`main`", "`master`"), encoding="utf-8")
        with (source / "docs/python.md").open("a", encoding="utf-8") as guide:
            guide.write("\nA new section of the English guide.\n")
        with (source / "docs/installation.md").open("a", encoding="utf-8") as guide:
            guide.write("\nOriginal installation guide.\n")
        build.write(self.output, "dists/stable/main/binary-amd64/Packages", "Package: ai-z\nVersion: 1.0\n")
        with self.assertRaises(SystemExit) as failure:
            build.build(self.output, source, check=True)
        self.assertIn("Missing translation: docs/ja/cli.md", str(failure.exception))
        self.assertIn("Review docs/ja/python.md", str(failure.exception))

        build.build(self.output, source)
        self.assert_markdown_links()
        self.assertIn("](../python.md)", self.read("docs/zh-CN/installation.md"))
        self.assertIn("](../cli.md#windows-diagnostics)", self.read("docs/ja/hardware.md"))
        self.assertIn("](../../amd-linux.md)", self.read("docs/ja/custom-views/index.md"))
        self.assertIn("](python.md)", self.read("docs/ja/installation.md"))
        page = self.page("/docs/ja/hardware/")
        self.assertIsNotNone(page.select_one('article a[href="/docs/cli/#windows-diagnostics"]'))
        self.assertIn("(EN)", page.select_one('.sidebar a[href="/docs/cli/"]').text)
        self.assertIsNone(self.page("/docs/cli/").select_one('link[hreflang="ja"]'))
        self.assertNotIn("/docs/ja/cli/", self.read("/docs/ja/search.json"))

        self.assertIn("A new section", self.read("/docs/python.md"))
        self.assertIn("A new section", self.read("/v1.0/docs/python.md"))
        self.assertNotIn("A new section", self.read("/main/docs/python.md"))
        self.assertEqual(self.read("/docs/installation.md"), self.read("/main/docs/installation.md"))
        self.assertIn("Original installation guide", self.read("/v1.0/docs/installation.md"))
        self.assertEqual(self.read("dists/stable/main/binary-amd64/Packages"), "Package: ai-z\nVersion: 1.0\n")
        self.assertIn("`main`", self.read("/docs/index.md"))
        self.assertNotIn("master", self.page("/docs/").get_text())
        for path in ("/docs/", "/docs/ja/custom-views/", "/docs/zh-CN/gpus/intel/"):
            redirect = self.page("/master" + path)
            self.assertEqual(redirect.select_one('meta[http-equiv="refresh"]')["content"], "0;url=/main" + path)
            self.assertEqual(redirect.a["href"], "/main" + path)
        for path in ("/llms.txt", "/docs/ja/custom-views/index.md", "/examples/views/view.schema.json"):
            self.assertEqual(self.read("/master" + path), self.read("/main" + path))

        for base in ("", "/main", "/v1.0"):
            with self.subTest(base=base):
                prefix = base + "/docs/ja/"
                guide = prefix + "custom-views/"
                page = self.page(guide)
                self.assertEqual(page.select_one(".versions [aria-current]")["href"], guide)
                self.assertEqual(page.select_one('link[rel="canonical"]')["href"], build.ORIGIN + guide)
                self.assertEqual(page.select_one('link[type="text/markdown"]')["href"], guide + "index.md")
                self.assertEqual(page.select_one('#search')["data-index"], prefix + "search.json")
                self.assertTrue(all(s["url"].startswith(prefix) for s in json.loads(self.read(prefix + "search.json"))))
                self.assertIn(build.ORIGIN + guide + "index.md", self.read(prefix + "llms.txt"))
                self.assertIn(build.ORIGIN + base + "/docs/index.md", self.read(base + "/llms.txt"))
                self.assertIsNotNone(page.select_one(f'article a[href="{base}/examples/views/view.schema.json"]'))
                self.assertIsNotNone(page.select_one(f'article img[src^="{base}/screenshots/"]'))
                self.assertTrue(all(a["href"].startswith(base + "/docs/") for a in page.select(
                    ".sidebar a:not(.version), .pager a, .languages a, a.docs-home")))

    def test_markdown_examples_stay_verbatim(self):
        examples = "`[example](cli.md)`\n\n```text\n[example](cli.md)\n```\n"
        page = {"path": "/docs/ja/index.md", "raw": examples + '[link](cli.md#reports "CLI")'}
        result = build.export_markdown(page, {"/docs/ja/cli.md": "/docs/cli.md"})
        self.assertEqual(result, examples + '[link](../cli.md#reports "CLI")')


if __name__ == "__main__":
    unittest.main()
