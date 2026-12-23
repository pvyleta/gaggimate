import unittest

import upstream_reviews as ur


def comment(id, login, body, **extra):
    return {"id": id, "user": {"login": login}, "body": body, "created_at": f"2026-12-23T10:00:{id:02d}Z", **extra}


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
                comment(5, "jniebuhr", "", state="APPROVED", submitted_at="2026-12-23T11:00:00Z"),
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


if __name__ == "__main__":
    unittest.main()
