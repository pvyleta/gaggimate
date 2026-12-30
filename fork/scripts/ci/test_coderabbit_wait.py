"""Host tests for coderabbit_wait.py. Run: python -m unittest discover -s fork/scripts/ci -p "test_coderabbit_wait.py" """

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coderabbit_wait as w  # noqa: E402

HEAD = "abc123"
SKIP = w.SUMMARY + "\n<!-- This is an auto-generated comment: skip review by coderabbit.ai -->\nfewer than 10 stars\ncommit/abc123"
RUNNING = w.SUMMARY + "\n> Currently processing new changes in this PR.\nbetween 0ld and abc123"
LIMITED = w.SUMMARY + "\n" + w.RATE_LIMITED + "\n## Review limit reached\nbetween 0ld and abc123"
FINISHED = SKIP + '\n<!-- final_review_risk_coverage:{"sourceCommitId":"abc123","coveredCommitId":"abc123","kind":"reviewed"} -->'
OLDER = w.SUMMARY + '\n<!-- change_assessment_commit:"0ld" -->\ncommit/0ld'
OLD_RUN = w.SUMMARY + '\n> Currently processing new changes in this PR.\nbetween 0lder and 0ld'


class StateTests(unittest.TestCase):
    def test_a_review_of_the_head_is_done(self):
        self.assertEqual(w.state(RUNNING, True, HEAD), "done")

    def test_no_summary_is_unknown(self):
        self.assertEqual(w.state(None, False, HEAD), "unknown")

    def test_a_summary_about_an_earlier_push_is_unknown(self):
        self.assertEqual(w.state(OLDER, False, HEAD), "unknown")
        self.assertEqual(w.state(OLD_RUN, False, HEAD), "unknown")

    def test_a_summary_covering_the_head_is_done(self):
        self.assertEqual(w.state(FINISHED, False, HEAD), "done")

    def test_running(self):
        self.assertEqual(w.state(RUNNING, False, HEAD), "running")

    def test_the_review_limit_is_not_started(self):
        self.assertEqual(w.state(LIMITED, False, HEAD), "not_started")

    def test_the_skip_notice_decides_nothing(self):
        self.assertEqual(w.state(SKIP, False, HEAD), "unknown")



class DecideTests(unittest.TestCase):
    def test_stops_when_done_or_refused(self):
        self.assertFalse(w.decide("done", 1, None))
        self.assertFalse(w.decide("not_started", 1, None))

    def test_waits_for_a_start_only_for_the_grace(self):
        self.assertTrue(w.decide("unknown", w.START_GRACE_S - 1, None))
        self.assertFalse(w.decide("unknown", w.START_GRACE_S, None))

    def test_waits_for_a_running_review_up_to_the_limit(self):
        self.assertTrue(w.decide("running", w.START_GRACE_S * 3, 0))
        self.assertFalse(w.decide("running", w.RUN_LIMIT_S, 0))

    def test_a_review_first_seen_after_the_grace_does_not_hold(self):
        self.assertFalse(w.decide("running", w.START_GRACE_S + 20, w.START_GRACE_S + 20))
        self.assertTrue(w.decide("running", w.START_GRACE_S + 20, w.START_GRACE_S - 1))

    def test_stops_once_a_running_review_ends(self):
        self.assertFalse(w.decide("unknown", 1, 0))


if __name__ == "__main__":
    unittest.main()
