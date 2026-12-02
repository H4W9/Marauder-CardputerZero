"""Release metadata validation for the privileged updater."""
import importlib.machinery
import importlib.util
from pathlib import Path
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


if __name__ == "__main__":
    unittest.main()
