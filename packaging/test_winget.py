"""Offline checks for WinGet packaging and submission lookups."""

import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import winget

TAG = "v0.5.1"
NAME = f"ai-z-{TAG}-windows-x64-setup.exe"
DATA = b"versioned installer"
SHA = hashlib.sha256(DATA).hexdigest()


class Manifests(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.output = Path(tmp.name) / "manifests"
        self.asset = dict(name=NAME, state="uploaded", size=len(DATA), digest="sha256:" + SHA)
        self.release = dict(tag_name=TAG, draft=False, prerelease=False, assets=[self.asset])
        mock = patch.object(winget, "gh", side_effect=self.gh)
        self.client = mock.start()
        self.addCleanup(mock.stop)

    def gh(self, *args):
        if args[0] == "api":
            return json.dumps(self.release)
        self.assertEqual(args[:-1], ("release", "download", TAG, "--repo", "ai-z/ai-z",
                                     "--pattern", NAME, "--output"))
        Path(args[-1]).write_bytes(DATA)

    def test_latest_and_tag_pin_the_versioned_installer(self):
        self.release["assets"].append(dict(self.asset, name="ai-z-windows-x64-setup.exe"))
        for tag, endpoint in [("", "latest"), (TAG, f"tags/{TAG}")]:
            self.assertEqual(winget.build(tag, self.output), "0.5.1")
            self.client.assert_any_call("api", f"repos/ai-z/ai-z/releases/{endpoint}")
            files = {p.name: p.read_text() for p in self.output.iterdir()}
            self.assertEqual(len(files), 3)
            for text in files.values():
                self.assertIn("PackageIdentifier: AI-Z.AI-Z\nPackageVersion: 0.5.1\n", text)
                self.assertNotIn("@", text)
            installer = files["AI-Z.AI-Z.installer.yaml"]
            self.assertIn(f"InstallerUrl: https://github.com/ai-z/ai-z/releases/download/{TAG}/{NAME}\n", installer)
            self.assertIn("InstallerSha256: " + SHA.upper(), installer)
            self.assertIn("MinimumOSVersion: 10.0.22000.0", installer)
            self.assertIn("Scope: user", installer)
            self.assertIn("Architecture: x64", installer)
            self.assertIn(f"releases/tag/{TAG}", files["AI-Z.AI-Z.locale.en-US.yaml"])

    def test_invalid_input_never_downloads(self):
        for tag in ("main", "v0.5.1-rc1", "v0.5.0", "../v0.5.1"):
            with self.assertRaises(ValueError):
                winget.build(tag, self.output)
        self.client.assert_not_called()

    def test_reject_unpublished_mismatched_or_missing_installer(self):
        for changes in (dict(draft=True), dict(prerelease=True), dict(tag_name="v0.6.0"),
                        dict(assets=[]), dict(assets=[dict(self.asset, state="starter")]),
                        dict(assets=[dict(self.asset, name="ai-z-windows-x64-setup.exe")]),
                        dict(assets=[dict(self.asset, digest="sha256:" + "0" * 64)])):
            with self.subTest(changes=changes), patch.dict(self.release, changes), self.assertRaises(ValueError):
                winget.build(TAG, self.output)
            self.assertFalse(self.output.exists())


class Submissions(unittest.TestCase):
    @patch.object(winget, "gh")
    def test_already_merged(self, gh):
        gh.return_value = '[{"name":"0.5.1"}]'
        self.assertTrue(winget.submitted("0.5.1"))
        gh.assert_called_once()

    @patch.object(winget, "gh")
    def test_pending_version_is_exact(self, gh):
        for version in ("0.5.1", "0.5.10"):
            gh.side_effect = ['[{"name":"0.1.0"}]',
                              '{"total_count":1,"incomplete_results":false,"items":[{"number":42}]}',
                              json.dumps([{"filename": f"manifests/a/AI-Z/AI-Z/{version}/AI-Z.AI-Z.yaml"}])]
            self.assertEqual(winget.submitted("0.5.1"), version == "0.5.1")

    @patch.object(winget, "gh")
    def test_incomplete_search_stops_submission(self, gh):
        gh.side_effect = ["[]", '{"incomplete_results":true}']
        with self.assertRaises(ValueError):
            winget.submitted("0.5.1")


if __name__ == "__main__":
    unittest.main()
