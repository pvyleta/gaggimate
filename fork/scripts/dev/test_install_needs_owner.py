"""Tests for install_needs_owner.py, on a throw-away git repository.

    python -m unittest discover -s fork/scripts/dev -p "test_install_needs_owner.py"
"""

import importlib.util
import os
import subprocess
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("install_needs_owner", os.path.join(HERE, "install_needs_owner.py"))
gate = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(gate)


class Gate(unittest.TestCase):
    def setUp(self):
        self.old = os.getcwd()
        self.tmp = tempfile.TemporaryDirectory()
        os.chdir(self.tmp.name)
        self.git("init", "-q")
        self.git("config", "user.email", "test@example.invalid")
        self.git("config", "user.name", "test")
        self.commit({"web/src/app.js": "1", "lib/GaggiMateController/src/Heater.cpp": "1",
                     "src/display/core/Controller.cpp": "1", "src/display/core/Settings.cpp": "1"}, "base")

    def tearDown(self):
        os.chdir(self.old)
        self.tmp.cleanup()

    def git(self, *args):
        subprocess.run(["git", *args], check=True, capture_output=True)

    def commit(self, files, tag):
        for name, text in files.items():
            os.makedirs(os.path.dirname(name), exist_ok=True)
            with open(name, "w", encoding="utf-8") as f:
                f.write(text)
        self.git("add", "-A")
        self.git("commit", "-q", "-m", tag)
        self.git("tag", tag)

    def test_a_web_only_change_needs_no_yes(self):
        self.commit({"web/src/app.js": "2", "src/display/core/Settings.cpp": "2"}, "new")
        self.assertEqual([], gate.gated_files("base", "new"))
        self.assertEqual(0, gate.main(["x", "base", "new"]))

    def test_the_controller_library_needs_a_yes(self):
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "2"}, "new")
        self.assertEqual(["lib/GaggiMateController/src/Heater.cpp"], gate.gated_files("base", "new"))
        self.assertEqual(1, gate.main(["x", "base", "new"]))

    def test_a_glob_path_matches(self):
        self.commit({"src/display/core/Controller.cpp": "2"}, "new")
        self.assertEqual(["src/display/core/Controller.cpp"], gate.gated_files("base", "new"))

    def test_it_reads_the_whole_checkout_from_a_subfolder(self):
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "2"}, "new")
        os.chdir("web")
        self.assertEqual(1, gate.main(["x", "base", "new"]))

    def test_an_unknown_tag_means_ask(self):
        self.assertEqual(2, gate.main(["x", "base", "no-such-tag"]))

    def test_wrong_use(self):
        self.assertEqual(2, gate.main(["x", "base"]))

    def test_an_option_is_no_tag(self):
        self.assertEqual(2, gate.main(["x", "base", "--output=x"]))


if __name__ == "__main__":
    unittest.main()
