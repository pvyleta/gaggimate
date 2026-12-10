"""Tests for fork/scripts/dev/prepare_checkout.py (T-66), on a small copy of the checkout.

    python -m unittest discover -s fork/scripts/dev -p "test_prepare_checkout.py"
"""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
# Each script the run needs, by the folder it is in, relative to the checkout.
SCRIPTS_USED = (
    "fork/scripts/dev/prepare_checkout.py",
    "scripts/generate_machine_profile_schema.py",
    "scripts/embed_webui.py",
    "scripts/gen_ca_bundle.py",
    "fork/scripts/build/embed_controller_images.py",
    "fork/scripts/build/gm_slot_header.py",
)
# The suffixes PlatformIO's project checksum counts (compute_project_checksum in platformio/project/helpers.py).
CHECKSUM_SUFFIXES = (".c", ".cc", ".cpp", ".h", ".hpp", ".s", ".S")
EXPECTED = {
    "src/version.h",
    "src/display/webassets/machine_profile_schema.h",
    "src/display/webassets/web_ui_manifest.h",
    "src/display/webassets/web_ui_blob.S",
    "lib/OTA/src/ca_bundle.c",
    "src/display/controllerimages/controller_images.h",
    "src/display/controllerimages/controller_images_blob.S",
}


def source_names(root):
    """What PlatformIO's checksum sees of src/, include/ and lib/."""
    names = set()
    for top in ("src", "include", "lib"):
        for folder, _, files in os.walk(root / top):
            names.update(Path(folder, name).relative_to(root).as_posix() for name in files if name.endswith(CHECKSUM_SUFFIXES))
    return names


class PrepareCheckoutTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        for name in SCRIPTS_USED:
            (self.root / name).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy(ROOT / name, self.root / name)
        shutil.copytree(ROOT / "web" / "src" / "data", self.root / "web" / "src" / "data")
        (self.root / "lib" / "OTA" / "certs").mkdir(parents=True)
        shutil.copy(ROOT / "lib" / "OTA" / "certs" / "ca_roots.pem", self.root / "lib" / "OTA" / "certs")
        (self.root / "lib" / "OTA" / "src").mkdir()
        (self.root / "src").mkdir()

    def prepare(self, *args):
        return subprocess.run(
            [sys.executable, str(self.root / "fork" / "scripts" / "dev" / "prepare_checkout.py"), *args],
            capture_output=True,
            text=True,
            env={**os.environ, "PYTHONUTF8": "1"},
        )

    def test_a_new_checkout_gets_every_generated_file(self):
        before = source_names(self.root)
        result = self.prepare()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(source_names(self.root) - before, EXPECTED)
        self.assertIn("created", result.stdout)

    def test_a_second_run_changes_nothing(self):
        self.prepare()
        stamps = {path: path.stat().st_mtime_ns for path in self.root.rglob("*") if path.is_file()}
        result = self.prepare()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("nothing to create", result.stdout)
        self.assertEqual(stamps, {path: path.stat().st_mtime_ns for path in self.root.rglob("*") if path.is_file()})
        self.assertEqual(self.prepare("--quiet").stdout, "")

    def test_files_that_are_there_are_not_replaced(self):
        real = {
            "src/version.h": "#define BUILD_GIT_VERSION \"v1.2.3\"\n",
            "src/display/webassets/web_ui_manifest.h": "// the real bundle's manifest\n",
            "lib/OTA/src/ca_bundle.c": "// the bundle\n",
            "src/display/controllerimages/controller_images.h": "// the real images' header\n",
        }
        for name, text in real.items():
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        result = self.prepare()
        self.assertEqual(result.returncode, 0, result.stderr)
        for name, text in real.items():
            self.assertEqual((self.root / name).read_text(), text, name)
        # The other half of a pair that is there in part is left to the build, which writes both anyway.
        self.assertFalse((self.root / "src/display/controllerimages/controller_images_blob.S").exists())
        self.assertFalse((self.root / "src/display/webassets/web_ui_blob.S").exists())

    def test_a_lone_controller_image_is_a_warning_for_the_build_to_explain(self):
        images = self.root / "src" / "display" / "controllerimages"
        images.mkdir(parents=True)
        (images / "controller-a.bin").write_bytes(b"not an image")
        result = self.prepare()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("warning", result.stderr)
        self.assertFalse((images / "controller_images.h").exists())


if __name__ == "__main__":
    unittest.main()
