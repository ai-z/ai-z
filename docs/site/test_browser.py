"""Exercise the generated documentation in a browser on a loopback server."""
import unittest
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Thread

from playwright.sync_api import expect, sync_playwright

import build


class BrowserTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        directory = TemporaryDirectory()
        cls.addClassCleanup(directory.cleanup)
        build.build(Path(directory.name), release=None)
        handler = partial(SimpleHTTPRequestHandler, directory=directory.name)
        server = ThreadingHTTPServer(("127.0.0.1", 0), handler)
        cls.addClassCleanup(server.server_close)
        Thread(target=server.serve_forever, daemon=True).start()
        cls.addClassCleanup(server.shutdown)
        cls.origin = f"http://127.0.0.1:{server.server_port}"
        playwright = sync_playwright().start()
        cls.addClassCleanup(playwright.stop)
        cls.browser = playwright.chromium.launch()
        cls.addClassCleanup(cls.browser.close)

    def setUp(self):
        self.page = self.browser.new_page(base_url=self.origin)
        self.addCleanup(self.page.close)

    def search(self, query, target):
        self.page.fill("dialog input", query)
        expect(self.page.locator(f'#results a[href="{target}"]')).to_be_visible()
        return self.page.locator("#results a").evaluate_all("links => links.map(link => link.href)")

    def test_search_spacing(self):
        for lang, compact, spaced, target in [
            ("zh-CN", "GPU使用率", "GPU 使用率", "monitoring/#choose-a-dashboard"),
            ("ja", "GPUの検出", "GPU の検出", "python-api/#gpu-discovery"),
            ("zh-CN", "请参阅从源码构建", "请参阅 从源码构建", "assistants/#without-a-clipboard"),
        ]:
            with self.subTest(query=compact):
                prefix = f"/docs/{lang}/"
                self.page.goto(prefix)
                self.page.click("#search")
                self.assertEqual(self.search(compact, prefix + target), self.search(spaced, prefix + target))

    def test_gpu_guides(self):
        self.page.goto("/docs/")
        sidebar = self.page.locator(".sidebar")
        group = sidebar.get_by_text("GPUs", exact=True)
        expect(group).to_be_visible()
        for i, vendor in enumerate(("Intel", "AMD", "NVIDIA"), start=1):
            link = group.locator(f"xpath=following-sibling::*[{i}]")
            expect(link).to_have_text(vendor + " GPUs")
            expect(link).to_have_attribute("href", f"/docs/gpus/{vendor.lower()}/")
        sidebar.get_by_text("Intel GPUs", exact=True).click()
        expect(self.page.locator("h1")).to_have_text("Intel GPUs")
        self.page.click("#search")
        target = "/docs/gpus/intel/#engines-and-execution-units"
        self.search("eustall", target)
        self.page.click(f'#results a[href="{target}"]')
        expect(self.page.locator("#engines-and-execution-units")).to_be_in_viewport()
        self.page.click(".languages summary")
        self.page.click('.languages a[lang="ja"]')
        expect(self.page).to_have_url(self.origin + "/docs/ja/gpus/intel/#engines-and-execution-units")
        expect(self.page.locator("td").get_by_text("eustall", exact=True)).to_be_visible()

    def test_switch_near_end_of_guide(self):
        self.page.set_viewport_size({"width": 390, "height": 800})
        self.page.goto("/docs/#connect-a-coding-assistant")
        self.page.click(".languages summary")
        self.page.click('.languages a[lang="ja"]')
        expect(self.page).to_have_url(self.origin + "/docs/ja/#connect-a-coding-assistant")

    def test_switch_after_scrolling(self):
        for width, fragment in [(1280, ""), (390, "#follow-one-gpu")]:
            with self.subTest(width=width):
                self.page.set_viewport_size({"width": width, "height": 800})
                self.page.goto("/docs/custom-views/" + fragment)
                self.page.locator("#llm-inference").evaluate("heading => heading.scrollIntoView()")
                self.page.click(".languages summary")
                self.page.click('.languages a[lang="ja"]')
                expect(self.page).to_have_url(self.origin + "/docs/ja/custom-views/#llm-inference")
                expect(self.page.locator("#llm-inference")).to_be_in_viewport()
                self.page.evaluate("window.scrollTo(0, 0)")
                self.page.click(".languages summary")
                self.page.click('.languages a[lang="zh-CN"]')
                expect(self.page).to_have_url(self.origin + "/docs/zh-CN/custom-views/")


if __name__ == "__main__":
    unittest.main()
