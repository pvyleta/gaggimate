"""Tests for check_doc_refs.py: which Markdown lines define an ID, read as CommonMark with tables.

    python -m unittest discover -s fork/scripts/ci -p "test_check_doc_refs.py"

The cases are the ways a line can look like a definition without being one: code blocks of every kind, HTML comments,
tables without a delimiter row, and pipe-prefixed prose. The made-up IDs are built at run time, so this file never names them and doc-refs does not flag it.
"""

import importlib.util
import os
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("check_doc_refs", os.path.join(HERE, "check_doc_refs.py"))
check = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(check)


def made_up(prefix, number):
    return "%s-%d" % (prefix, number)


A = made_up("T", 91)
B = made_up("T", 92)
C = made_up("T", 93)
L = made_up("L", 991)


def defines(markdown):
    return check.definitions(markdown)


class Definitions(unittest.TestCase):
    def test_a_heading_that_starts_with_an_id(self):
        self.assertEqual({A}, defines("### %s Title\n" % A))
        self.assertEqual({L}, defines("# %s: a fact\n" % L))

    def test_a_heading_over_two_lines(self):
        self.assertEqual({A}, defines("%s\nReset diagnostics\n---\n" % A))
        self.assertEqual({B}, defines("%s\nReset diagnostics\n===\n" % B))

    def test_an_id_later_in_a_heading_defines_nothing(self):
        self.assertEqual(set(), defines("### About %s\n" % A))

    def test_the_first_cell_of_a_table_body_row(self):
        table = "| ID | Text |\n|---|---|\n| %s | %s |\n" % (A, B)
        self.assertEqual({A}, defines(table))

    def test_the_header_row_defines_nothing(self):
        self.assertEqual(set(), defines("| %s | Text |\n|---|---|\n| x | y |\n" % A))

    def test_emphasis_and_links_in_the_first_cell(self):
        table = "| ID | Text |\n|---|---|\n| **%s** | x |\n| [%s](file.md) | y |\n" % (A, B)
        self.assertEqual({A, B}, defines(table))

    def test_rows_without_a_delimiter_row_are_not_a_table(self):
        self.assertEqual(set(), defines("| %s | x |\n| %s | y |\n" % (A, B)))

    def test_pipe_prefixed_prose(self):
        self.assertEqual(set(), defines("Some text.\n\n| %s is mentioned here\n" % A))

    def test_a_fenced_example(self):
        self.assertEqual(set(), defines("```\n### %s Example\n| %s | x |\n```\n" % (A, B)))

    def test_a_short_fence_inside_a_longer_one(self):
        text = "````\n```\n### %s Example\n```\n### %s Example\n````\n### %s Real\n" % (A, B, C)
        self.assertEqual({C}, defines(text))

    def test_a_fence_inside_a_list_item(self):
        text = "- Example:\n\n    ```markdown\n    ### %s Example\n    ```\n\n### %s Real\n" % (A, B)
        self.assertEqual({B}, defines(text))

    def test_an_indented_code_block(self):
        self.assertEqual(set(), defines("Text.\n\n    ### %s Example\n" % A))

    def test_an_unclosed_fence_runs_to_the_end(self):
        self.assertEqual(set(), defines("```\n### %s Example\n\n| ID | x |\n|---|---|\n| %s | y |\n" % (A, B)))

    def test_a_fence_line_in_indented_code_then_an_unclosed_fence(self):
        self.assertEqual(set(), defines("    ```\n```\n### %s Example\n" % A))

    def test_a_closing_fence_indented_too_far_does_not_close(self):
        self.assertEqual(set(), defines("```\n        ```\n### %s Example\n" % A))

    def test_an_html_comment(self):
        self.assertEqual(set(), defines("<!--\n### %s Hidden\n| ID | x |\n|---|---|\n| %s | y |\n-->\n" % (A, B)))


class Files(unittest.TestCase):
    def test_a_side_quest_counts_by_its_file_name_only_when_readable(self):
        folder = tempfile.mkdtemp().replace("\\", "/")
        readable = folder + "/%s-there.md" % made_up("SQ", 98)
        with open(readable, "w", encoding="utf-8") as f:
            f.write("Text.\n")
        missing = folder + "/%s-missing.md" % made_up("SQ", 99)
        self.assertEqual({made_up("SQ", 98)}, check.defined_ids([readable, missing]))

    def test_findings_flag_unknown_ids_and_honour_the_marker(self):
        folder = tempfile.mkdtemp()
        source = os.path.join(folder, "x.cpp")
        with open(source, "w", encoding="utf-8") as f:
            f.write("// %s: defined\n// %s: not defined\nconst char *part = \"%s\"; // %s\n" % (
                A, B, C, check.IGNORE_MARKER))
        self.assertEqual([(2, [B])], list(check.findings(source, {A})))


def card_scoped(prefix, card, number):
    return "%s-T%d-%d" % (prefix, card, number)


S = card_scoped("L", 91, 1)
SD = card_scoped("D", 91, 12)


class CardScopedIds(unittest.TestCase):
    def test_a_line_names_the_whole_id_and_not_its_card(self):
        self.assertEqual([S, SD, A], check.ID.findall("see %s, %s and %s." % (S, SD, A)))

    def test_a_heading_defines_it(self):
        self.assertEqual({S}, defines("# %s\n" % S))


LEDGER_DIR = next(f for f, kinds in check.ENTRY_FOLDERS.items() if "L" in kinds)
TASKS_DIR = next(f for f, kinds in check.ENTRY_FOLDERS.items() if "T" in kinds)


class EntryFiles(unittest.TestCase):
    """Entry files are read relative to the repository root, so each test works in a folder of its own."""

    def setUp(self):
        self.old = os.getcwd()
        self.root = tempfile.mkdtemp()
        os.chdir(self.root)
        os.makedirs(LEDGER_DIR)
        os.makedirs(TASKS_DIR)

    def tearDown(self):
        os.chdir(self.old)

    def write(self, path, text):
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def test_the_file_name_names_the_id(self):
        self.assertEqual(S, check.entry_id(LEDGER_DIR + "%s.md" % S))
        self.assertEqual(L, check.entry_id(LEDGER_DIR + "%s.md" % L))
        self.assertEqual(A, check.entry_id(TASKS_DIR + "%s.md" % A))

    def test_a_kind_in_the_wrong_folder_or_a_name_that_is_no_id(self):
        self.assertIsNone(check.entry_id(LEDGER_DIR + "%s.md" % A))
        self.assertIsNone(check.entry_id(TASKS_DIR + "%s.md" % L))
        self.assertIsNone(check.entry_id(LEDGER_DIR + "%s-notes.md" % L))
        self.assertIsNone(check.entry_id(LEDGER_DIR + "sub/%s.md" % L))

    def test_a_well_filed_entry_defines_its_id_and_passes(self):
        paths = [self.write(LEDGER_DIR + "%s.md" % S, "# %s\n\nA fact.\n" % S),
                 self.write(TASKS_DIR + "%s.md" % A, "# %s Title\n\n- **Status:** open\n" % A)]
        self.assertEqual({S, A}, check.defined_ids(paths))
        self.assertEqual([], list(check.layout_findings(paths)))

    def test_a_misnamed_file_and_a_heading_with_another_id(self):
        misnamed = self.write(LEDGER_DIR + "%s-notes.md" % L, "# %s\n" % L)
        wrong_heading = self.write(TASKS_DIR + "%s.md" % A, "# %s Title\n" % B)
        no_heading = self.write(LEDGER_DIR + "%s.md" % SD, "Text only.\n")
        found = dict(check.layout_findings([misnamed, wrong_heading, no_heading]))
        self.assertEqual({misnamed, wrong_heading, no_heading}, set(found))
        self.assertIn(A, found[wrong_heading])

    def test_a_file_in_a_subfolder_is_reported(self):
        os.makedirs(TASKS_DIR + "archive")
        nested = self.write(TASKS_DIR + "archive/%s.md" % A, "# %s Title\n" % A)
        found = dict(check.layout_findings([nested]))
        self.assertEqual([nested], list(found))
        self.assertIn("subfolder", found[nested])

    def test_a_readme_and_files_elsewhere_are_not_entries(self):
        paths = [self.write(LEDGER_DIR + "README.md", "# Ledger\n"), self.write("notes.md", "# Notes\n")]
        self.assertEqual([], list(check.layout_findings(paths)))

    def test_an_entry_defined_again_in_its_old_home(self):
        ledger_home, tasks_home = check.OLD_HOMES
        old = self.write(ledger_home, "## Facts\n\n| ID | Fact |\n|---|---|\n| %s | x |\n\n### %s Card\n" % (L, A))
        sq = made_up("SQ", 97)
        tasks = self.write(tasks_home, "### %s Side quest\n" % sq)
        found = dict(check.layout_findings([old, tasks]))
        self.assertEqual([old], list(found))
        self.assertIn(L, found[old])
        self.assertIn(A, found[old])


class BrokenLinks(unittest.TestCase):
    """Links are followed relative to the file that holds them, and the files are read from the repository's root, so each
    test works in a folder of its own."""

    def setUp(self):
        self.old = os.getcwd()
        self.root = tempfile.mkdtemp()
        os.chdir(self.root)
        self.write("fork/docs/HANDOVER.md", "# Handover\n")
        self.write("fork/docs/side-quests/notes.md", "# Side quest\n")
        self.write("AGENTS.md", "# Agents\n")
        self.paths = ["fork/docs/HANDOVER.md", "fork/docs/side-quests/notes.md", "AGENTS.md"]

    def tearDown(self):
        os.chdir(self.old)

    def write(self, path, text):
        os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(text)
        return path

    def broken(self, path, text):
        self.write(path, text)
        return [target for found, target in check.broken_links(self.paths + [path]) if found == path]

    def test_a_link_to_a_file_or_a_folder_that_exists(self):
        text = "[a](HANDOVER.md) [b](side-quests/notes.md) [c](../../AGENTS.md) [d](side-quests/) [e](./HANDOVER.md)\n"
        self.assertEqual([], self.broken("fork/docs/README.md", text))

    def test_a_link_to_the_old_place_of_a_moved_file(self):
        found = self.broken("fork/docs/README.md", "[a](../../HANDOVER.md) [b](side-quests/gone.md) [c](/HANDOVER.md)\n")
        self.assertEqual(["../../HANDOVER.md", "side-quests/gone.md", "/HANDOVER.md"], found)

    def test_a_slash_at_the_start_reads_from_the_repository_root(self):
        self.assertEqual([], self.broken("fork/docs/README.md", "[a](/fork/docs/HANDOVER.md)\n"))

    def test_the_part_after_a_hash_or_a_question_mark_does_not_count(self):
        text = "[a](HANDOVER.md#gotchas) [b](HANDOVER.md?plain=1) [c](#top) [d](https://example.com/x.md) [e](mailto:a@b.c)\n"
        self.assertEqual([], self.broken("fork/docs/README.md", text))

    def test_a_link_in_a_code_block_or_a_code_span_is_not_a_link(self):
        text = "```\n[a](gone.md)\n```\n\nText `[b](gone.md)` and a reference [c][ref].\n\n[ref]: HANDOVER.md\n"
        self.assertEqual([], self.broken("fork/docs/README.md", text))

    def test_a_reference_definition_and_an_image_are_followed(self):
        found = self.broken("fork/docs/README.md", "[c][ref] ![i](gone.png)\n\n[ref]: gone.md\n")
        self.assertEqual(["gone.md", "gone.png"], sorted(found))

    def test_a_link_that_leaves_the_repository(self):
        self.assertEqual(["../../../x.md"], self.broken("fork/docs/README.md", "[a](../../../x.md)\n"))

    def test_only_the_fork_s_own_files_are_followed(self):
        self.assertEqual([], self.broken("README.md", "[a](gone.md)\n"))
        self.assertEqual([], self.broken("scripts/README.md", "[a](gone.md)\n"))
        self.assertEqual(["gone.md"], self.broken("fork/scripts/bench/README.md", "[a](gone.md)\n"))
        self.assertEqual(["gone.md"], self.broken("fork/sim-stm32/README.md", "[a](gone.md)\n"))


if __name__ == "__main__":
    unittest.main()
