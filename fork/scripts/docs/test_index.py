"""Tests for index.py: reading entry files, the order of IDs, the listings and the field check.

    python -m unittest discover -s fork/scripts/docs -p "test_*.py"

The made-up IDs are built at run time, so this file never names them and doc-refs does not flag it.
"""

import importlib.util
import os
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
_spec = importlib.util.spec_from_file_location("docs_index", os.path.join(HERE, "index.py"))
index = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(index)


def made_up(prefix, number):
    return "%s-%02d" % (prefix, number)


def card_scoped(prefix, card, number):
    return "%s-T%d-%d" % (prefix, card, number)


CARD = made_up("T", 91)
LATER_CARD = made_up("T", 92)
FACT = made_up("L", 991)
SCOPED_FACT = card_scoped("L", 91, 1)
SCOPED_FACT_2 = card_scoped("L", 91, 2)
RISK = made_up("R", 97)
DECISION = card_scoped("D", 91, 1)
QUESTION = made_up("Q", 98)

CARD_FILE = """# %s A title

- **Status:** open (waits for the owner)
- **Who:** agent
- **Depends on:** none

- **Read:** a file.
- **Status:** a second status is ignored
""" % CARD

FACT_FILE = """# %s

- **Section:** 6. The STM32 port
- **Status:** VERIFIED

**A fact.** More of it.

**Source:** a file.
""" % FACT


def entry(path, text):
    return index.parse(path, text)


def file_of(ident, folder="ledger"):
    return "fork/docs/%s/%s.md" % (folder, ident)


class Parse(unittest.TestCase):
    def test_a_card(self):
        e = entry("tasks/%s.md" % CARD, CARD_FILE)
        self.assertEqual((CARD, "A title", "T"), (e.ident, e.title, e.kind))
        self.assertEqual("open (waits for the owner)", e.fields["Status"])
        self.assertEqual("none", e.fields["Depends on"])

    def test_a_fact_and_its_first_paragraph(self):
        e = entry("ledger/%s.md" % FACT, FACT_FILE)
        self.assertEqual(FACT, e.ident)
        self.assertEqual("6. The STM32 port", e.fields["Section"])
        self.assertEqual("**A fact.** More of it.", e.text)

    def test_a_file_without_a_heading_is_named_by_its_file(self):
        self.assertEqual(QUESTION, entry("ledger/%s.md" % QUESTION, "Text.\n").ident)

    def test_the_file_names_the_id_and_emphasis_on_the_heading_id_is_dropped(self):
        e = entry(file_of(CARD, "tasks"), "# **%s** A title\n\n- **Status:** open\n" % CARD)
        self.assertEqual((CARD, "A title", "open"), (e.ident, e.title, e.fields["Status"]))

    def test_the_first_paragraph_is_read_to_its_end(self):
        e = entry(file_of(FACT), "# %s\n\n- **Status:** VERIFIED\n\nOne line,\nand the next.\n\nAnother.\n" % FACT)
        self.assertEqual("One line, and the next.", e.text)


class Order(unittest.TestCase):
    def test_numbered_ids_first_then_by_card_and_number(self):
        ids = [SCOPED_FACT_2, made_up("L", 999), SCOPED_FACT, FACT, card_scoped("L", 9, 3)]
        self.assertEqual([FACT, made_up("L", 999), card_scoped("L", 9, 3), SCOPED_FACT, SCOPED_FACT_2],
                         sorted(ids, key=index.sort_key))

    def test_the_next_card_skips_nothing_and_ignores_other_ids(self):
        cards = [entry(file_of(CARD, "tasks"), "# %s X\n" % CARD),
                 entry(file_of(LATER_CARD, "tasks"), "# %s Y\n" % LATER_CARD)]
        self.assertEqual(made_up("T", 93), index.next_card(cards))
        self.assertEqual("T-01", index.next_card([]))


class Listings(unittest.TestCase):
    def test_a_section_includes_its_subsections_only(self):
        def fact(section):
            return entry(file_of(FACT), "# %s\n\n- **Section:** %s\n" % (FACT, section))

        self.assertTrue(index.in_section(fact("2.1 Identity"), "2"))
        self.assertTrue(index.in_section(fact("2. Hardware"), "2"))
        self.assertFalse(index.in_section(fact("12. Dead ends"), "2"))
        self.assertFalse(index.in_section(fact("2.1 Identity"), "2.2"))

    def test_tasks_filtered_by_the_start_of_their_status(self):
        done = entry(file_of(LATER_CARD, "tasks"),
                     CARD_FILE.replace(CARD, LATER_CARD).replace("open (waits", "done (waited"))
        listing = index.list_tasks([entry(file_of(CARD, "tasks"), CARD_FILE), done], status="open")
        self.assertIn(CARD, listing)
        self.assertNotIn(LATER_CARD, listing)

    def test_a_pipe_in_a_cell_is_escaped_and_long_text_shortened(self):
        long_fact = FACT_FILE.replace("**A fact.** More of it.", "a | b " + "x" * 200)
        listing = index.list_ledger([entry(file_of(FACT), long_fact)])
        self.assertIn("a \\| b", listing)
        self.assertIn("...", listing)
        self.assertNotIn("...", index.list_ledger([entry(file_of(FACT), long_fact)], full=True))

    def test_a_struck_question_reads_closed(self):
        closed = entry(file_of(QUESTION), "# %s\n\n~~Asked?~~ Answered.\n" % QUESTION)
        self.assertIn("| closed |", index.list_ledger([closed]))


class Check(unittest.TestCase):
    def test_complete_entries_pass(self):
        self.assertEqual([], list(index.problems([entry(file_of(CARD, "tasks"), CARD_FILE)],
                                                 [entry(file_of(FACT), FACT_FILE)], {"6"})))

    def test_a_missing_field_and_an_unknown_section(self):
        risk = entry(file_of(RISK), "# %s\n\n- **Severity:** High\n\nA risk.\n" % RISK)
        decision = entry(file_of(DECISION), "# %s\n\n- **Date:** 2026-12-09\n- **By:** Owner\n\nA decision.\n" % DECISION)
        fact = entry(file_of(FACT), FACT_FILE.replace("6. The STM32 port", "13. Nowhere"))
        found = list(index.problems([], [risk, decision, fact], {"6"}))
        self.assertEqual(3, len(found))
        self.assertIn("Status", found[0][1])
        self.assertIn("State", found[1][1])
        self.assertIn("13. Nowhere", found[2][1])

    def test_a_card_status_must_start_with_a_known_word(self):
        built = entry(file_of(CARD, "tasks"), CARD_FILE.replace("open (waits for the owner)", "built and tested"))
        found = list(index.problems([built], [], set()))
        self.assertEqual(1, len(found))
        self.assertIn("start Status with", found[0][1])


if __name__ == "__main__":
    unittest.main()
