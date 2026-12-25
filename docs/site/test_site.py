"""Regression tests for the static documentation builder."""
import json
import shutil
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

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

    def test_translated_site(self):
        build.build(self.output, release=None, check=True)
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
        with (source / "docs/python.md").open("a", encoding="utf-8") as guide:
            guide.write("\nA new section of the English guide.\n")
        build.write(self.output, "dists/stable/main/binary-amd64/Packages", "Package: ai-z\nVersion: 1.0\n")
        with self.assertRaises(SystemExit) as failure:
            build.build(self.output, source, check=True)
        self.assertIn("Missing translation: docs/ja/cli.md", str(failure.exception))
        self.assertIn("Review docs/ja/python.md", str(failure.exception))

        build.build(self.output, source)
        page = self.page("/docs/ja/hardware/")
        self.assertIsNotNone(page.select_one('article a[href="/docs/cli/#windows-diagnostics"]'))
        self.assertIn("(EN)", page.select_one('.sidebar a[href="/docs/cli/"]').text)
        self.assertIsNone(self.page("/docs/cli/").select_one('link[hreflang="ja"]'))
        self.assertNotIn("/docs/ja/cli/", self.read("/docs/ja/search.json"))


if __name__ == "__main__":
    unittest.main()
