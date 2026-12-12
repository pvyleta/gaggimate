"""Host tests for the independent Kimi review: stream parsing, schema checks and review identity.

    python -m unittest discover -s fork/scripts/ci -p "test_kimi_review.py"
"""

import json
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import claude_review as cr  # noqa: E402
import kimi_review as kr  # noqa: E402

HEAD = "a" * 40
CLAUDE_HEAD = "b" * 40


def result(**changes):
    value = {
        "summary": "A summary",
        "findings": [
            {
                "path": "src/a.cpp",
                "line": 3,
                "severity": "blocking",
                "category": "correctness",
                "title": "A concrete defect",
                "body": "This input leads to this wrong result.",
            }
        ],
        "still_open": [],
    }
    return value | changes


class StreamTest(unittest.TestCase):
    def test_reads_the_last_final_assistant_answer(self):
        events = [
            {"role": "assistant", "content": "working", "tool_calls": [{"name": "Read"}]},
            {"type": "progress", "value": "ignored"},
            {"role": "assistant", "content": json.dumps(result())},
        ]
        self.assertEqual(kr.parse_stream("\n".join(json.dumps(e) for e in events)), result())

    def test_accepts_a_single_json_fence(self):
        event = {"role": "assistant", "content": "```json\n" + json.dumps(result()) + "\n```"}
        self.assertEqual(kr.parse_stream(json.dumps(event)), result())

    def test_refuses_missing_final_answer_and_invalid_json_lines(self):
        with self.assertRaisesRegex(ValueError, "no final assistant"):
            kr.parse_stream(json.dumps({"role": "assistant", "content": "x", "tool_calls": [{}]}))
        with self.assertRaisesRegex(ValueError, "invalid stream-json"):
            kr.parse_stream("not json")

    def test_refuses_prose_around_the_answer(self):
        event = {"role": "assistant", "content": "Here is the review:\n" + json.dumps(result())}
        with self.assertRaisesRegex(ValueError, "not a valid review"):
            kr.parse_stream(json.dumps(event))


class SchemaTest(unittest.TestCase):
    def test_valid_answer_without_findings(self):
        self.assertEqual(kr.parse_answer(json.dumps(result(findings=[]))), result(findings=[]))

    def test_refuses_unknown_fields_and_values(self):
        bad = [
            result(extra=True),
            result(findings=[dict(result()["findings"][0], category="critical")]),
            result(findings=[dict(result()["findings"][0], severity="critical")]),
            result(findings=[dict(result()["findings"][0], line=True)]),
            result(findings=[dict(result()["findings"][0], extra="no")]),
            result(still_open=[{"comment_id": 1, "reason": "x", "extra": "no"}]),
            result(findings=[result()["findings"][0]] * 26),
        ]
        for value in bad:
            with self.subTest(value=value), self.assertRaises(ValueError):
                kr.check_result(value)

    def test_agent_has_no_write_shell_network_or_delegation_tools(self):
        agent = (kr.FOCUS.parent / "agent.md").read_text(encoding="utf-8")
        frontmatter = agent.split("---", 2)[1]
        self.assertIn("- Read", frontmatter)
        self.assertIn("- Grep", frontmatter)
        self.assertIn("- Glob", frontmatter)
        self.assertIn("subagents: []", frontmatter)
        for denied in ("Bash", "Write", "Edit", "FetchURL", "WebSearch"):
            self.assertNotIn(f"- {denied}", frontmatter)


class IndependentIdentityTest(unittest.TestCase):
    def test_ignores_claude_reviews_and_findings(self):
        reviews = [
            {"user": {"login": "github-actions[bot]"}, "body": cr.REVIEW_MARK.format(head=CLAUDE_HEAD)},
            {"user": {"login": "github-actions[bot]"}, "body": kr.REVIEW_MARK.format(head=HEAD)},
        ]
        self.assertEqual(cr.last_reviewed_head(reviews), CLAUDE_HEAD)
        self.assertEqual(cr.last_reviewed_head(reviews, kr.REVIEW_MARK_RE), HEAD)
        threads = [
            {
                "comments": [
                    {"id": 1, "author": "github-actions", "body": cr.FINDING_MARK.format(severity="blocking")},
                    {"id": 2, "author": "github-actions", "body": kr.FINDING_MARK.format(severity="blocking")},
                ]
            }
        ]
        self.assertEqual(cr.own_findings(threads), {1: "blocking"})
        self.assertEqual(cr.own_findings(threads, kr.FINDING_MARK_RE), {2: "blocking"})

    def test_posts_a_kimi_review_with_kimi_markers(self):
        review = cr.build_review(
            kr.check_result(result()),
            commentable={"src/a.cpp": [3]},
            head=HEAD,
            own={},
            repo="o/r",
            pr=7,
            footer="footer",
            reviewer="Kimi",
            review_mark=kr.REVIEW_MARK,
            finding_mark=kr.FINDING_MARK,
        )
        self.assertEqual(review["event"], "REQUEST_CHANGES")
        self.assertIn("## Kimi review", review["body"])
        self.assertIn(kr.REVIEW_MARK.format(head=HEAD), review["body"])
        self.assertNotIn(cr.REVIEW_MARK.format(head=HEAD), review["body"])
        self.assertIn(kr.FINDING_MARK.format(severity="blocking"), review["comments"][0]["body"])
        self.assertNotIn(cr.FINDING_MARK.format(severity="blocking"), review["comments"][0]["body"])


if __name__ == "__main__":
    unittest.main()
