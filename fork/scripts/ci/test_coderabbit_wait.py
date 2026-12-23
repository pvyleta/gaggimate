"""Host tests for coderabbit_wait.py. Run: python -m unittest discover -s fork/scripts/ci -p "test_coderabbit_wait.py" """

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coderabbit_wait as w  # noqa: E402

START = 1000.0
SKIP = w.SUMMARY + "\n<!-- This is an auto-generated comment: skip review by coderabbit.ai -->\nfewer than 10 stars"
RUNNING = w.SUMMARY + "\n> Currently processing new changes in this PR."
LIMITED = w.SUMMARY + "\n" + w.RATE_LIMITED + "\n## Review limit reached"
HEAD = "abc123"
FINISHED = SKIP + '\n<!-- final_review_risk_coverage:{"sourceCommitId":"abc123","coveredCommitId":"abc123","kind":"reviewed"} -->'
OLDER = SKIP + '\n<!-- change_assessment_commit:"0ld" -->'


class StateTests(unittest.TestCase):
    def test_a_review_of_the_head_is_done(self):
        self.assertEqual(w.state((RUNNING, START + 9), True, HEAD, START), "done")

    def test_no_summary_is_unknown(self):
        self.assertEqual(w.state(None, False, HEAD, START), "unknown")

    def test_a_summary_from_before_the_push_is_unknown(self):
        self.assertEqual(w.state((OLDER, START - 60), False, HEAD, START), "unknown")

    def test_a_summary_covering_the_head_is_done(self):
        self.assertEqual(w.state((FINISHED, START - 60), False, HEAD, START), "done")

    def test_a_summary_covering_an_older_commit_is_unknown(self):
        self.assertEqual(w.state((OLDER, START + 9), False, HEAD, START), "unknown")

    def test_running(self):
        self.assertEqual(w.state((RUNNING, START + 9), False, HEAD, START), "running")

    def test_the_review_limit_is_not_started(self):
        self.assertEqual(w.state((LIMITED, START + 9), False, HEAD, START), "not_started")

    def test_the_skip_notice_decides_nothing(self):
        self.assertEqual(w.state((SKIP, START + 9), False, HEAD, START), "unknown")



class DecideTests(unittest.TestCase):
    def test_stops_when_done_or_refused(self):
        self.assertFalse(w.decide("done", 1, False))
        self.assertFalse(w.decide("not_started", 1, False))

    def test_waits_for_a_start_only_for_the_grace(self):
        self.assertTrue(w.decide("unknown", w.START_GRACE_S - 1, False))
        self.assertFalse(w.decide("unknown", w.START_GRACE_S, False))

    def test_waits_for_a_running_review_up_to_the_limit(self):
        self.assertTrue(w.decide("running", w.START_GRACE_S * 3, True))
        self.assertFalse(w.decide("running", w.RUN_LIMIT_S, True))

    def test_stops_once_a_running_review_ends(self):
        self.assertFalse(w.decide("unknown", 1, True))


if __name__ == "__main__":
    unittest.main()
