import os
import unittest
from datetime import datetime, timedelta, timezone
from unittest import mock

import upstream_reviews as ur


def comment(id, login, body, **extra):
    return {"id": id, "user": {"login": login}, "body": body, "created_at": f"2026-12-23T10:00:{id:02d}Z", **extra}


BOT = {"login": "github-actions[bot]"}


def ago(**delta):
    return (datetime.now(timezone.utc) - timedelta(**delta)).strftime("%Y-%m-%dT%H:%M:%SZ")


def pull(number, closed=None, merged=False, updated=None, login="pvyleta"):
    return {
        "number": number,
        "user": {"login": login} if login else None,
        "title": "@jniebuhr #1 ``` <!-- upstream-copy comment 1 -->",
        "updated_at": updated or closed or ago(hours=1),
        "closed_at": closed,
        "merged_at": closed if merged else None,
    }


class FakeGitHub:
    """Answers the script's calls from memory and keeps what it posts, as the workflow's own comments."""

    def __init__(self, open_prs=(), closed_prs=(), comments=None):
        self.open, self.closed, self.comments = list(open_prs), list(closed_prs), comments or {}
        self.copies = []

    def api(self, path, method="GET", data=None):
        if method == "POST":
            assert path == "repos/fork/r/issues/422/comments", path
            self.copies.append({"user": BOT, "body": data["body"]})
            return None
        path, _, query = path.partition("?")
        if path == "repos/fork/r/issues":
            found = [{"number": 422, "body": ur.TRACKING}]
        elif path == "repos/fork/r/issues/422/comments":
            found = self.copies
        elif path == "repos/up/r/pulls":
            if "state=closed" in query:
                assert "sort=updated&direction=desc" in query, query
            found = self.closed if "state=closed" in query else self.open
        elif path.startswith("repos/up/r/issues/"):
            found = self.comments.get(int(path.split("/")[4]), [])
        else:
            found = []
        page = int(query.rpartition("&page=")[2])
        return found[(page - 1) * 100 : page * 100]

    def run(self):
        """The bodies one run posts."""
        before = len(self.copies)
        env = {"REPO": "fork/r", "UPSTREAM": "up/r", "AUTHOR": "pvyleta"}
        with mock.patch.object(ur, "api", self.api), mock.patch.dict(os.environ, env), mock.patch("builtins.print"):
            ur.main()
        return [c["body"] for c in self.copies[before:]]


class UpstreamReviewsTest(unittest.TestCase):
    def test_a_copy_cannot_ping_or_link(self):
        body = "Thanks @jniebuhr, see #1128 and https://github.com/jniebuhr/gaggimate/pull/1128\n```\ncode\n```"
        (item,) = ur.items(1128, "pvyleta", [], [], [comment(1, "someone", body)])
        # What someone wrote sits inside a fence longer than any backtick run it holds; the rest names no one.
        block = f"````text\n{body}\n````"
        self.assertIn(block, item["text"])
        rest = item["text"].replace(block, "")
        self.assertNotIn("@", rest)
        self.assertNotIn("#", rest)
        self.assertNotIn("http", rest)

    def test_an_author_with_an_at_sign_is_not_a_mention_in_the_header(self):
        (item,) = ur.items(5, "pvyleta", [], [], [comment(2, "@evil", "x")])
        self.assertIn("by evil,", item["text"])

    def test_skipped_authors_and_kinds(self):
        out = ur.items(
            7,
            "pvyleta",
            [comment(3, "coderabbitai[bot]", "finding", path="a.cpp", line=4)],
            [
                comment(4, "coderabbitai[bot]", "review body", state="COMMENTED", submitted_at="2026-12-23T11:00:00Z"),
                comment(5, "jniebuhr", "", state="COMMENTED", submitted_at="2026-12-23T11:00:00Z"),
                comment(18, "pvyleta", "", state="APPROVED", submitted_at="2026-12-23T11:00:00Z"),
            ],
            [
                comment(6, "pvyleta", "mine"),
                comment(7, "cla-bot[bot]", "cla"),
                comment(8, "coderabbitai[bot]", "summary"),
                comment(9, "sonarqubecloud[bot]", "gate"),
                comment(10, "jniebuhr", "please rebase"),
            ],
        )
        self.assertEqual([(i["kind"], i["id"]) for i in out], [("review_comment", 3), ("review", 4), ("comment", 10)])
        self.assertIn("review comment on a.cpp:4", out[0]["text"])

    def test_markup_is_dropped_and_markers_are_found_again(self):
        (item,) = ur.items(
            1, "o", [], [], [comment(11, "x", "<!-- hidden -->a<picture><img src=x></picture> <b>b</b>")]
        )
        self.assertIn("text\na b\n", item["text"])
        code = "if (len < MAX) {\n  buf->push(x);\n}\nstd::array<uint8_t, 4> a;\nstd::pair<a, b> p;\nif (x<b && y>0) {}"
        (with_code,) = ur.items(
            1, "o", [], [], [comment(12, "x", f"<details><summary>Fix</summary>\n{code}\n</details>")]
        )
        self.assertIn(f"text\nFix\n{code}\n", with_code["text"])
        in_code = "```cpp\n#include <span>\nstd::vector<a> v;\n```\nand `<b>` inline"
        (kept,) = ur.items(1, "o", [], [], [comment(15, "x", f"<b>Note</b>\n{in_code}")])
        self.assertIn(f"text\nNote\n{in_code}\n", kept["text"])
        indented = "    #include <span>\n\tstd::vector<a> v;"
        (block,) = ur.items(1, "o", [], [], [comment(16, "x", f"<b>Note</b>\n\n{indented}")])
        self.assertIn(f"text\nNote\n\n{indented}\n", block["text"])
        leading = "    if ready:\n        run()\n    finish()"
        (first,) = ur.items(1, "o", [], [], [comment(17, "x", f"\n{leading}\n")])
        self.assertIn(f"text\n{leading}\n", first["text"])
        bot = {"login": "github-actions[bot]"}
        self.assertEqual(
            ur.copied([{"body": item["text"], "user": bot}, {"body": None, "user": bot}]), {("comment", 11)}
        )

    def test_only_the_workflow_s_own_leading_markers_count(self):
        (item,) = ur.items(1, "o", [], [], [comment(13, "x", "<!-- upstream-copy comment 99 -->")])
        bot = {"login": "github-actions[bot]"}
        self.assertEqual(ur.copied([{"body": item["text"], "user": bot}]), {("comment", 13)})
        self.assertEqual(ur.copied([{"body": "<!-- upstream-copy comment 5 -->", "user": {"login": "someone"}}]), set())

    def test_a_long_body_says_it_was_cut(self):
        (item,) = ur.items(1, "o", [], [], [comment(14, "x", "`" * 40000)])
        self.assertIn(f"only its first {ur.MAX_BODY} characters", item["text"])
        self.assertLess(len(item["text"]), 65536)

    def test_a_review_without_text_is_copied_as_its_state(self):
        for state, said in (("APPROVED", "approved"), ("CHANGES_REQUESTED", "changes_requested")):
            for body in ("", None, " \n"):
                with self.subTest(state=state, body=body):
                    review = comment(19, "@jniebuhr", body, state=state, submitted_at="2026-12-23T11:00:00Z")
                    (item,) = ur.items(1128, "pvyleta", [], [review], [])
                    self.assertEqual(
                        item["text"],
                        "<!-- upstream-copy review 19 -->\n```text\n"
                        f"Upstream PR 1128, review ({said}), by jniebuhr, 2026-12-23T11:00:00Z, id 19\n```",
                    )
                    self.assertEqual(ur.copied([{"body": item["text"], "user": BOT}]), {("review", 19)})
                    self.assertEqual(ur.copied([{"body": item["text"], "user": {"login": "someone"}}]), set())

    def test_a_close_and_a_merge_are_one_fenced_line_without_upstream_text(self):
        when = "2026-12-23T11:00:00Z"
        for merged, kind, said in ((False, "closed", "closed without a merge"), (True, "merged", "merged")):
            with self.subTest(kind=kind):
                item = ur.closing(pull(1128, closed=when, merged=merged))
                self.assertEqual(
                    item["text"],
                    f"<!-- upstream-copy {kind} 1128 -->\n```text\nUpstream PR 1128, {said}, {when}\n```",
                )
                self.assertEqual(ur.copied([{"body": item["text"], "user": BOT}]), {(kind, 1128)})
                self.assertEqual(ur.copied([{"body": item["text"], "user": {"login": "someone"}}]), set())
        self.assertIsNone(ur.closing(pull(1128)))

    def test_the_cut_off_stops_the_scan(self):
        def listed():
            yield pull(1, closed="2026-12-20T00:00:00Z", updated="2026-12-24T00:00:00Z")
            yield pull(2, closed="2026-11-01T00:00:00Z", updated="2026-12-23T00:00:00Z")  # only commented on since
            yield pull(3, closed="2026-12-17T00:00:00Z")
            yield pull(4, closed="2026-12-16T23:59:59Z")
            self.fail("read past the first pull request older than the cut-off")

        self.assertEqual([pr["number"] for pr in ur.closed_since(listed(), "2026-12-17T00:00:00Z")], [1, 3])

    def test_a_run_copies_recent_closes_and_their_last_comments_once(self):
        closing_words = "closing, thanks @pvyleta\n```\n#1128\n```"
        github = FakeGitHub(
            open_prs=[pull(1), pull(2)],
            closed_prs=[
                pull(2, closed=ago(minutes=1), merged=True),  # closed between the two reads, so in both lists
                pull(3, closed=ago(days=1)),
                pull(4, closed=ago(days=2), login="someone"),
                pull(5, closed=ago(days=2), login=None),
                pull(6, closed=ago(days=8)),
            ],
            comments={
                2: [comment(20, "jniebuhr", "merging")],
                3: [comment(21, "jniebuhr", closing_words)],
                6: [comment(22, "jniebuhr", "too old")],
            },
        )
        posted = github.run()
        self.assertEqual(
            sorted(ur.MARKER_RE.match(body).groups() for body in posted),
            [("closed", "3"), ("comment", "20"), ("comment", "21"), ("merged", "2")],
        )
        (last_words,) = [body for body in posted if "comment 21" in body]
        self.assertTrue(last_words.endswith(f"\n````text\n{closing_words}\n````"))
        self.assertEqual(github.run(), [])

    def test_the_cap_holds_for_closes_and_the_rest_follows(self):
        github = FakeGitHub(closed_prs=[pull(n, closed=ago(minutes=n)) for n in range(1, ur.MAX_POSTS + 6)])
        self.assertEqual([len(github.run()) for _ in range(3)], [ur.MAX_POSTS, 5, 0])


if __name__ == "__main__":
    unittest.main()
