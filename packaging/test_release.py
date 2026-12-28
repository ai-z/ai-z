"""Offline release rehearsals. Run with python3 packaging/test_release.py."""

import hashlib
import json
import os
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

import release


TAG = "v1.2.3"
SHA = "1" * 40
ZIP = f"ai-z-{TAG}-windows-x64.zip"
ALIAS = "ai-z-windows-x64.zip"


class Releases(unittest.TestCase):
    def setUp(self):
        directory = TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.dist = Path(directory.name)
        for minor in range(9, 15):
            abi = f"cp3{minor}"
            wheel = self.dist / "python-wheels" / f"ai_z-1.2.3-{abi}-{abi}-manylinux2014_x86_64.whl"
            wheel.parent.mkdir(exist_ok=True)
            wheel.touch()
        for path, _ in release.packages(self.dist, TAG, True):
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(path.name.encode())

        self.info = None
        self.files = {}
        self.starter = None
        self.failed_upload = None
        self.corrupt = None
        self.sha = SHA
        self.events = []
        for context in [patch.dict(os.environ, GITHUB_REPOSITORY="test/ai-z"), patch.object(release, "gh", self.gh)]:
            context.start()
            self.addCleanup(context.stop)

    def existing(self, draft=False, prerelease=False, body="Notes"):
        self.info = dict(id=42, tag_name=TAG, draft=draft, prerelease=prerelease, body=body)

    def view(self):
        assets = [dict(name=name, state="uploaded", size=len(data),
                       digest="sha256:" + hashlib.sha256(data).hexdigest()) for name, data in self.files.items()]
        if self.starter:
            assets.append(dict(name=self.starter, state="starter", size=0, id=17))
        return dict(self.info, assets=assets)

    def gh(self, command, arg, *args):
        if command == "api":
            path = arg.removeprefix("repos/test/ai-z/")
            if path == f"git/ref/tags/{TAG}":
                return json.dumps({"object": {"sha": "abc", "type": "tag"}})
            if path == "git/tags/abc":
                return json.dumps({"object": {"sha": self.sha, "type": "commit"}})
            if path.startswith("releases?"):
                return json.dumps([[], [self.view()] if self.info else []])
            if path == "releases":
                self.assertIn("draft=true", args)
                self.assertIsNone(self.info)
                self.events.append("create draft")
                body = next(x[5:] for x in args if x.startswith("body="))
                self.existing(draft=True, body=body + "\nNotes")
            elif path == "releases/assets/17":
                self.assertEqual(args, ("--method", "DELETE"))
                self.starter = None
                return ""
            elif path == "releases/42":
                if args:
                    self.assertTrue(self.info["draft"])
                    self.assertIn("PATCH", args)
                    self.info["body"] = next(x[5:] for x in args if x.startswith("body="))
                    if "draft=false" in args:
                        self.assertEqual(self.info["body"], "Notes")
                        self.events.append("publish")
                        self.info["draft"] = False
                    else:
                        self.events.append("update draft")
            else:
                self.fail(path)
            return json.dumps(self.view())

        self.assertEqual(command, "release")
        self.assertEqual(args[0], TAG)
        target = Path(args[-1])
        name = target.name
        if arg == "download":
            target.write_bytes(self.files[args[args.index("--pattern") + 1]])
            return ""
        self.assertEqual(arg, "upload")
        self.assertNotIn("--clobber", args)
        self.assertNotIn(name, self.files)
        self.assertNotEqual(name, self.starter)
        if name == self.failed_upload:
            raise OSError("interrupted")
        self.events.append(name)
        self.files[name] = b"bad" if name == self.corrupt else target.read_bytes()
        return ""

    def publish(self, installer=True):
        return release.publish(TAG, SHA, self.dist, installer)

    def test_publish_only_after_every_pair_and_distribution(self):
        self.assertTrue(self.publish())
        self.assertEqual(self.events[0], "create draft")
        self.assertEqual(self.events[-1], "publish")
        self.assertEqual(len(self.files), 15)
        for path, alias in release.packages(self.dist, TAG, True):
            if alias:
                self.assertEqual(self.files[alias], self.files[path.name])

    def test_manual_draft_and_prerelease_keep_their_status(self):
        for flag in ("draft", "prerelease"):
            self.existing(**{flag: True})
            self.assertFalse(self.publish())
            self.assertTrue(self.info[flag])
            self.assertNotIn("publish", self.events)

    def test_partial_pair_recovers_original_bytes_in_either_direction(self):
        for saved, missing in [(ALIAS, ZIP), (ZIP, ALIAS)]:
            self.existing()
            self.files = {saved: b"pinned", "ai_z-1.2.3.tar.gz": b"original"}
            self.starter = missing
            self.assertTrue(self.publish())
            self.assertEqual(self.files[missing], b"pinned")
            self.assertEqual(self.files["ai_z-1.2.3.tar.gz"], b"original")

    def test_unchanged_rerun_keeps_all_published_bytes(self):
        self.publish()
        for path, _ in release.packages(self.dist, TAG, True):
            path.write_bytes(b"rebuilt")
        self.events.clear()
        self.assertTrue(self.publish(installer=False))
        self.assertEqual(self.events, [])

    def test_interrupted_draft_can_resume(self):
        self.failed_upload = ALIAS
        with self.assertRaises(OSError):
            self.publish()
        self.assertTrue(self.info["draft"])
        self.failed_upload = None
        self.assertTrue(self.publish())

    def test_rebuilt_draft_preserves_verified_files_across_interruptions(self):
        self.failed_upload = ALIAS
        with self.assertRaises(OSError):
            self.publish()
        for path, _ in release.packages(self.dist, TAG, True):
            path.write_bytes(b"rebuilt")
        self.failed_upload = "ai-z-linux-amd64.deb"
        with self.assertRaises(OSError):
            self.publish()
        self.failed_upload = None
        self.assertTrue(self.publish())
        self.assertEqual(self.files[ALIAS], ZIP.encode())
        self.assertEqual(self.files["ai-z-linux-amd64.deb"], b"rebuilt")

    def test_corrupt_standalone_upload_cannot_be_accepted_on_retry(self):
        self.corrupt = "ai_z-1.2.3.tar.gz"
        with self.assertRaises(ValueError):
            self.publish()
        self.corrupt = None
        self.events.clear()
        with self.assertRaises(ValueError):
            self.publish()
        self.assertTrue(self.info["draft"])
        self.assertEqual(self.events, [])

    def test_interrupted_corrupt_pair_cannot_seed_a_new_alias(self):
        self.corrupt = ZIP
        self.failed_upload = ALIAS
        with self.assertRaises(OSError):
            self.publish()
        self.corrupt = self.failed_upload = None
        with self.assertRaises(ValueError):
            self.publish()
        self.assertTrue(self.info["draft"])
        self.assertNotIn(ALIAS, self.files)

    def test_retargeted_tag_cannot_resume_a_different_build(self):
        self.failed_upload = ALIAS
        with self.assertRaises(OSError):
            self.publish()
        self.failed_upload = None
        self.events.clear()
        self.sha = "2" * 40
        with self.assertRaises(ValueError):
            release.publish(TAG, self.sha, self.dist, True)
        self.assertTrue(self.info["draft"])
        self.assertEqual(self.events, [])

    def test_stable_repair_requires_an_installer_pair(self):
        self.existing()
        with self.assertRaises(ValueError):
            self.publish(installer=False)
        self.assertTrue(self.publish())

    def test_failed_platform_build_or_missing_wheel_cannot_create_release(self):
        for path in (self.dist / "release-windows" / ZIP, next((self.dist / "python-wheels").glob("*.whl"))):
            data = path.read_bytes()
            path.unlink()
            with self.assertRaises(ValueError):
                self.publish()
            self.assertIsNone(self.info)
            path.write_bytes(data)
        with self.assertRaises(ValueError):
            self.publish(installer=False)

    def test_invalid_or_moved_tag_stops_upload(self):
        with self.assertRaises(ValueError):
            release.tag_commit("main")
        self.sha = "2" * 40
        with self.assertRaises(ValueError):
            self.publish()
        self.assertIsNone(self.info)

    def test_digest_failure_never_publishes_or_replaces_files(self):
        self.corrupt = ZIP
        with self.assertRaises(ValueError):
            self.publish()
        self.assertTrue(self.info["draft"])
        with self.assertRaises(ValueError):
            self.publish()
        self.assertEqual(self.files[ZIP], b"bad")


if __name__ == "__main__":
    unittest.main()
