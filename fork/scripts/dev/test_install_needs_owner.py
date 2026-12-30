"""Tests for install_needs_owner.py, on a throw-away git repository.

    python -m unittest discover -s fork/scripts/dev -p "test_install_needs_owner.py"
"""

import contextlib
import importlib.util
import io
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
        self.assertEqual(0, gate.main(["x", "base", "base", "new"]))

    def test_the_controller_library_needs_a_yes(self):
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "2"}, "new")
        self.assertEqual(["lib/GaggiMateController/src/Heater.cpp"], gate.gated_files("base", "new"))
        self.assertEqual(1, gate.main(["x", "base", "base", "new"]))

    def test_a_glob_path_matches(self):
        self.commit({"src/display/core/Controller.cpp": "2"}, "new")
        self.assertEqual(["src/display/core/Controller.cpp"], gate.gated_files("base", "new"))

    def test_it_reads_the_whole_checkout_from_a_subfolder(self):
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "2"}, "new")
        os.chdir("web")
        self.assertEqual(1, gate.main(["x", "base", "base", "new"]))

    def test_an_unknown_tag_means_ask(self):
        self.assertEqual(2, gate.main(["x", "base", "base", "no-such-tag"]))

    def test_wrong_use(self):
        self.assertEqual(2, gate.main(["x", "base"]))
        self.assertEqual(2, gate.main(["x", "base", "base", "base", "base"]))

    def test_the_old_form_with_one_running_tag_is_refused(self):
        self.commit({"web/src/app.js": "2"}, "new")
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            self.assertEqual(2, gate.main(["x", "base", "new"]))
        self.assertIn("install_needs_owner.py <module> <controller> <new tag>", err.getvalue())

    def test_an_option_is_no_tag(self):
        self.assertEqual(2, gate.main(["x", "base", "base", "--output=x"]))
        self.assertEqual(2, gate.main(["x", "--output=x", "base", "base"]))
        self.assertEqual(2, gate.main(["x", "base", "--output=x", "base"]))

    def test_build_inputs_of_the_controller_image_need_a_yes(self):
        for name in ("fork/scripts/build/build_controller_images.sh", "fork/scripts/build/embed_controller_images.py",
                     "lib/overrides/src/MCP4725.h", "scripts/auto_firmware_version.py"):
            with self.subTest(name=name):
                tag = "new-" + os.path.basename(name)
                self.commit({name: tag}, tag)
                self.assertEqual([name], gate.gated_files("base", tag))
                self.git("reset", "-q", "--hard", "base")

    def test_display_code_that_heats_or_starts_needs_a_yes(self):
        for name in ("fork/display/ScaledTempOffset.h", "fork/display/ProfileBoilerStep.h",
                     "fork/display/AFileAddedLater.h", "fork/wide/WideDriver.cpp", "fork/ui-wide/actions_wide.cpp",
                     "fork/ui-wide/eez/screens.c", "src/display/plugins/AutoWakeupPlugin.cpp",
                     "src/display/plugins/AutoWakeupPlugin.h", "src/display/ui/default/DefaultUI.cpp",
                     "src/display/ui/default/DefaultUI.h", "src/display/ui/default/eez/actions.cpp"):
            with self.subTest(name=name):
                tag = "new-" + os.path.basename(name)
                self.commit({name: tag}, tag)
                self.assertEqual([name], gate.gated_files("base", tag))
                self.assertEqual(1, gate.main(["x", "base", "base", tag]))
                self.git("reset", "-q", "--hard", "base")

    def test_an_untagged_controller_means_ask(self):
        self.commit({"web/src/app.js": "2"}, "new")
        self.assertEqual(2, gate.main(["x", "base", "v0.0.0-g1a2b3c4", "new"]))
        self.assertEqual(2, gate.main(["x", "base", "v0.0.0-g1a2b3c4-dirty", "new"]))

    def test_a_controller_left_on_an_older_build_needs_a_yes(self):
        # The controller kept "old" while the module moved on to "base"; "new" changes only the web UI over "base",
        # but it carries base's controller, which the BlackPill does not run yet.
        self.git("checkout", "-q", "--detach", "base")
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "0"}, "old")
        self.git("checkout", "-q", "base")
        self.commit({"web/src/app.js": "2"}, "new")
        self.assertEqual(0, gate.main(["x", "base", "base", "new"]))
        self.assertEqual(1, gate.main(["x", "base", "old", "new"]))

    def test_differing_builds_that_both_match_the_new_one_need_no_yes(self):
        self.commit({"web/src/app.js": "2"}, "module")
        self.commit({"web/src/app.js": "3"}, "new")
        self.assertEqual(0, gate.main(["x", "module", "base", "new"]))

    def test_the_union_of_both_diffs_is_listed(self):
        self.commit({"src/display/core/Controller.cpp": "2"}, "module")
        self.commit({"lib/GaggiMateController/src/Heater.cpp": "2"}, "new")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(1, gate.main(["x", "module", "base", "new"]))
        listed = [line.strip() for line in out.getvalue().splitlines()[1:]]
        self.assertEqual(["lib/GaggiMateController/src/Heater.cpp", "src/display/core/Controller.cpp"], listed)

    def test_a_git_failure_on_the_controller_tag_means_ask(self):
        self.commit({"web/src/app.js": "2"}, "new")
        self.git("tag", "dangling", "new")
        real = gate.gated_files
        gate.gated_files = lambda running, new: None if running == "dangling" else real(running, new)
        try:
            self.assertEqual(2, gate.main(["x", "base", "dangling", "new"]))
            self.assertEqual(0, gate.main(["x", "base", "base", "new"]))
        finally:
            gate.gated_files = real


if __name__ == "__main__":
    unittest.main()
