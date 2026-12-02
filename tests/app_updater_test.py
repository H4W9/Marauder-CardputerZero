"""Release metadata validation for the privileged updater."""
import importlib.machinery
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

path = Path(__file__).resolve().parents[1] / "src/platform/helpers/app-updater"
loader = importlib.machinery.SourceFileLoader("app_updater", str(path))
spec = importlib.util.spec_from_loader(loader.name, loader)
updater = importlib.util.module_from_spec(spec)
loader.exec_module(updater)


class UpdaterTest(unittest.TestCase):
    def test_version_comparison(self):
        self.assertLess(updater.version("0.6.86"), updater.version("v0.6.87"))
        with self.assertRaises(ValueError):
            updater.version("0.6.87;rm -rf /")

    def test_rejects_unverified_release(self):
        release = {
            "tag_name": "v0.6.87",
            "assets": [{"name": "Marauder_0.6.87_rev1_arm64.deb", "size": 100,
                        "digest": "", "browser_download_url": "https://example.org/file"}],
        }
        class Response:
            def __enter__(self): return self
            def __exit__(self, *_): return None
            def read(self, *_): return __import__("json").dumps(release).encode()
        with patch.object(updater.urllib.request, "urlopen", return_value=Response()):
            with self.assertRaisesRegex(ValueError, "digest"):
                updater.latest()

    def test_matching_release(self):
        release = {
            "tag_name": "v0.6.87", "body": "Improved updates",
            "assets": [{"name": "Marauder_0.6.87_rev1_arm64.deb", "size": 100,
                        "digest": "sha256:" + "a" * 64,
                        "browser_download_url": "https://github.com/justcallmekoko/Marauder-CardputerZero/releases/download/v0.6.87/Marauder_0.6.87_rev1_arm64.deb"}],
        }
        class Response:
            def __enter__(self): return self
            def __exit__(self, *_): return None
            def read(self, *_): return __import__("json").dumps(release).encode()
        with patch.object(updater.urllib.request, "urlopen", return_value=Response()):
            self.assertEqual(updater.latest()[1], "v0.6.87")

    def test_bad_download_never_reaches_package_manager(self):
        release = ((0, 6, 87), "v0.6.87",
                   {"browser_download_url": "https://github.com/justcallmekoko/Marauder-CardputerZero/releases/download/v0.6.87/Marauder_0.6.87_rev1_arm64.deb",
                    "size": 3}, "0" * 64, "notes")
        original_tempdir = tempfile.TemporaryDirectory
        with patch.object(updater.os, "geteuid", return_value=0, create=True), \
             patch.object(updater, "installed_version", return_value="0.6.86"), \
             patch.object(updater, "latest", return_value=release), \
             patch.object(updater.urllib.request, "urlopen", return_value=io.BytesIO(b"bad")), \
             patch.object(updater.tempfile, "TemporaryDirectory", side_effect=lambda **_: original_tempdir()), \
             patch.object(updater.subprocess, "run", side_effect=AssertionError("apt must not run")):
            with self.assertRaisesRegex(ValueError, "checksum"):
                updater.install()


if __name__ == "__main__":
    unittest.main()
