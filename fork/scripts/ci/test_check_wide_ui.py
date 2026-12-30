"""Host tests for check_wide_ui.py. Run: python -m unittest discover -s fork/scripts/ci -p "test_check_wide_ui.py" """

import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_wide_ui  # noqa: E402

SCREENS = "enum ScreensEnum {\n    SCREEN_ID_A = 1,\n    SCREEN_ID_B = 2,\n};\ntypedef struct _objects_t {\n%s\n} objects_t;\n"


def write_set(folder, screens_enum_extra="", objects="    lv_obj_t *a;", vars_h="int x;"):
    os.makedirs(folder)
    files = {"actions.h": "void action_a(lv_event_t *e);", "vars.h": vars_h, "structs.h": "struct S {};",
             "screens.h": SCREENS.replace("    SCREEN_ID_B = 2,", "    SCREEN_ID_B = 2," + screens_enum_extra) % objects}
    for name, text in files.items():
        with open(os.path.join(folder, name), "w", encoding="utf-8") as f:
            f.write(text)


def check(**wide):
    with tempfile.TemporaryDirectory() as tmp:
        write_set(os.path.join(tmp, "round"))
        write_set(os.path.join(tmp, "wide"), **wide)
        with contextlib.redirect_stdout(io.StringIO()):
            return check_wide_ui.main(os.path.join(tmp, "round"), os.path.join(tmp, "wide"))


class CheckWideUiTests(unittest.TestCase):
    def test_the_same_declarations_pass(self):
        self.assertEqual(check(), 0)

    def test_other_widgets_pass(self):
        self.assertEqual(check(objects="    lv_obj_t *a;\n    lv_obj_t *wide_only;"), 0)

    def test_another_screen_fails(self):
        self.assertEqual(check(screens_enum_extra="\n    SCREEN_ID_C = 3,"), 1)

    def test_another_variable_fails(self):
        self.assertEqual(check(vars_h="int x;\nint y;"), 1)

    def test_the_real_sets_match(self):
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(check_wide_ui.main(), 0)


if __name__ == "__main__":
    unittest.main()
