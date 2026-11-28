#!/usr/bin/env python3
"""Contract tests for independent release uploads; no GitHub requests are made."""
import contextlib
import hashlib
import importlib.util
import io
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("publisher", Path(__file__).with_name("publish-package.py"))
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)
COMMIT = "0123456789abcdef0123456789abcdef01234567"
TAG = "v2.6.0-dev-nonplanar.1"


class Release:
    def __init__(self, race=False, unavailable=False):
        self.exists = False
        self.race = race
        self.unavailable = unavailable
        self.assets = {"other-platform.dmg": b"keep"}
        self.created_draft = False
        self.calls = []

    def run(self, *args):
        self.calls.append(args)
        if args[:2] == ("git", "rev-parse"):
            return COMMIT + "\n"
        command = args[2]
        if command == "view":
            if self.unavailable or not self.exists:
                raise subprocess.CalledProcessError(1, args)
            return '{"tagName":"' + TAG + '"}'
        if command == "create":
            if self.unavailable:
                raise subprocess.CalledProcessError(1, args)
            self.exists = True
            self.created_draft = "--draft" in args and "--prerelease" in args and "--verify-tag" in args
            if self.race:
                raise subprocess.CalledProcessError(1, args)
            return ""
        if command == "upload":
            for name in args[4:args.index("--repo")]:
                path = Path(name)
                self.assets[path.name] = path.read_bytes()
            return ""
        raise AssertionError(args)


class PublisherTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.name = "OrcaSlicer-Nonplanar-2.6.0-dev-01234567-Windows-x64-portable.zip"
        (self.folder / self.name).write_bytes(b"a built package")
        self.env = patch.dict(os.environ, GITHUB_REPOSITORY="example/fork", GITHUB_REF_NAME=TAG,
                              GITHUB_SHA=COMMIT, GH_TOKEN="test")
        self.env.start()
        self.addCleanup(self.env.stop)

    def publish(self, release, label="windows-x64"):
        with patch.object(publisher, "run", release.run), contextlib.redirect_stdout(io.StringIO()):
            publisher.publish(self.folder, label)

    def test_one_platform_uploads_without_waiting_for_or_modifying_other_assets(self):
        release = Release()
        self.publish(release)
        self.assertTrue(release.created_draft)
        self.assertEqual(release.assets["other-platform.dmg"], b"keep")
        self.assertEqual(release.assets[self.name], b"a built package")
        sums = release.assets["SHA256SUMS-windows-x64.txt"].decode()
        self.assertEqual(sums, hashlib.sha256(b"a built package").hexdigest() + "  " + self.name + "\n")

    def test_another_platform_can_win_the_draft_creation_race(self):
        release = Release(race=True)
        self.publish(release)
        self.assertIn(self.name, release.assets)

    def test_rerunning_one_platform_does_not_replace_another_platforms_checksums(self):
        release = Release()
        release.assets["SHA256SUMS-linux-aarch64.txt"] = b"other checksums"
        self.publish(release)
        self.publish(release)
        self.assertEqual(release.assets["SHA256SUMS-linux-aarch64.txt"], b"other checksums")
        self.assertEqual(sum(call[2] == "create" for call in release.calls if call[0] == "gh"), 1)

    def test_actual_release_errors_are_not_mistaken_for_a_creation_race(self):
        release = Release(unavailable=True)
        with self.assertRaises(subprocess.CalledProcessError):
            self.publish(release)
        self.assertNotIn(self.name, release.assets)

    def test_a_package_from_another_platform_is_rejected_before_release_changes(self):
        release = Release()
        with self.assertRaises(ValueError):
            self.publish(release, "linux-aarch64")
        self.assertFalse(any(call[0] == "gh" for call in release.calls))

    def test_source_upload_has_its_own_manifest(self):
        (self.folder / self.name).unlink()
        (self.folder / "OrcaSlicer-Nonplanar-source.tar.gz").write_bytes(b"matching source")
        release = Release()
        self.publish(release, "source")
        self.assertIn("SHA256SUMS-source.txt", release.assets)
        self.assertNotIn("SHA256SUMS-windows-x64.txt", release.assets)

    def test_branch_names_cannot_create_releases(self):
        release = Release()
        with patch.dict(os.environ, GITHUB_REF_NAME="feature/nonplanar-current"), self.assertRaises(ValueError):
            self.publish(release)
        self.assertFalse(release.calls)

    def test_a_missing_ci_token_never_uses_stored_cli_credentials(self):
        release = Release()
        with patch.dict(os.environ, GH_TOKEN=""), self.assertRaises(ValueError):
            self.publish(release)
        self.assertFalse(release.calls)

    def test_checkout_mismatch_is_rejected_before_release_changes(self):
        release = Release()
        def wrong_checkout(*args):
            if args == ("git", "rev-parse", "HEAD"):
                return "f" * 40
            return release.run(*args)
        with patch.object(publisher, "run", wrong_checkout), self.assertRaises(ValueError):
            publisher.publish(self.folder, "windows-x64")
        self.assertFalse(any(call[0] == "gh" for call in release.calls))


if __name__ == "__main__":
    unittest.main()
