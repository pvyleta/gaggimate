"""Host tests for conflict_guard.py: which conflicts Claude may resolve, what reaches the workflow's outputs and what
it may push; and which pull requests pr_conflicts.sh sends to it.

    python -m unittest discover -s fork/scripts/ci -p "test_conflict_guard.py"
"""

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import conflict_guard as cg  # noqa: E402

RULES = cg.claude_review.parse_rules(cg.claude_review.RULES.read_text(encoding="utf-8"))


def decide(files, branch="437-x"):
    return cg.decide(files, branch, RULES)


class DecideTest(unittest.TestCase):
    def test_a_conflict_on_a_strict_path_is_flagged_not_resolved(self):
        for path in (
            "fork/stm32/lib/safety/src/gm_failsafe.cpp",
            "lib/GaggiMateController/src/peripherals/Heater.cpp",
            "test/fork/test_zero_cross/test_main.cpp",
            ".github/workflows/fork-ci.yml",
            "fork/scripts/ci/conflict_guard.py",
        ):
            with self.subTest(path):
                self.assertTrue(RULES.strict_areas([path]))
                result = decide([path])
                self.assertEqual(result["verdict"], "flag")
                self.assertIn(f"`{path}`", result["reason"])
                self.assertEqual(result["branch"], "")

    def test_a_conflict_on_code_that_switches_the_machine_is_flagged(self):
        for path in (
            "platformio.ini",
            "lib/NayrodPID/src/x.cpp",
            "src/display/core/Controller.cpp",
            "src/display/core/process/BrewProcess.h",
        ):
            with self.subTest(path):
                self.assertFalse(RULES.strict_areas([path]))
                self.assertEqual(decide([path])["verdict"], "flag")

    def test_one_safety_file_among_others_is_enough_and_only_it_is_named_as_the_reason(self):
        result = decide(["fork/docs/README.md", "platformio.ini"])
        self.assertEqual(result["verdict"], "flag")
        self.assertIn("`platformio.ini`", result["reason"])
        self.assertNotIn("README.md", result["reason"])
        self.assertIn("README.md", result["files"])

    def test_other_files_are_resolved(self):
        files = ["web/src/x.js", "src/display/core/ControllerX.h", "lib/NayrodPIDs/x.h"]
        result = decide(files, "claude/project-thread-xyt6tt")
        self.assertEqual((result["verdict"], result["reason"]), ("resolve", ""))
        self.assertEqual(result["branch"], "claude/project-thread-xyt6tt")
        self.assertEqual(result["files"], "\n".join(f"- `{f}`" for f in files))

    def test_no_conflicts_give_no_verdict(self):
        self.assertEqual(set(decide([]).values()), {""})

    def test_a_branch_name_that_could_change_the_permission_rule_is_flagged(self):
        for branch in ("a),Bash(sh", 'a"b', "a'b", "a$(id)", "a`id`", "a,b", "a;b", "a&b", "a|b", "a b", "a:*", "-f", "",
                       "a\n", "é"):
            with self.subTest(branch):
                result = decide(["web/a.js"], branch)
                self.assertEqual((result["verdict"], result["branch"]), ("flag", ""))


class OutputTest(unittest.TestCase):
    def test_a_file_name_stays_in_its_code_span(self):
        self.assertEqual(cg.markdown_list(["a`@x`\n- b"]), "- `\"a'@x'\\n- b\"`")

    def test_a_long_list_is_cut(self):
        text = cg.markdown_list([f"f{i}" for i in range(cg.LIST_LIMIT + 3)])
        self.assertTrue(text.endswith("\n- and 3 more"))


class RepoTest(unittest.TestCase):
    """The script on a real conflicted merge."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)
        self.git("init", "-q", "-b", "master", ".")

    def git(self, *args, check=True):
        identity = ["-c", "user.name=t", "-c", "user.email=t@localhost", "-c", "commit.gpgsign=false"]
        subprocess.run(["git", *identity, *args], cwd=self.dir, check=check, capture_output=True)

    def commit(self, files):
        for name, text in files.items():
            path = self.dir / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "x")

    def conflicted_merge(self, files):
        self.commit({name: "base\n" for name in files})
        self.git("switch", "-q", "-c", "side")
        self.commit({name: "side\n" for name in files})
        self.git("switch", "-q", "master")
        self.commit({name: "master\n" for name in files} | {"platformio.ini": "merges cleanly\n"})
        self.git("switch", "-q", "side")
        self.git("merge", "--no-ff", "--no-commit", "master", check=False)

    def outputs(self, files):
        self.conflicted_merge(files)
        out = self.dir / "out"
        subprocess.run([sys.executable, str(HERE / "conflict_guard.py"), "--branch", "side"], cwd=self.dir, check=True,
                       capture_output=True, env=os.environ | {"GITHUB_OUTPUT": str(out)})
        values, lines = {}, iter(out.read_text(encoding="utf-8").splitlines())
        for line in lines:
            key, end = line.split("<<")
            values[key] = "\n".join(iter(lambda end=end: next(lines), end))
        return values

    def test_only_the_conflicted_files_decide(self):
        result = self.outputs(["EOF", "a b.txt"])
        self.assertEqual(result, {"verdict": "resolve", "files": "- `EOF`\n- `a b.txt`", "reason": "", "branch": "side"})

    def test_the_pull_requests_own_rules_do_not_count(self):
        rules = ".github/claude-review/rules.md"
        self.commit({rules: "## STRICT paths\n\n### None\n\nPaths: `none`\n\n## Not reviewed\n\nPaths: `none`\n"})
        self.assertEqual(self.outputs(["lib/GaggiMateController/src/peripherals/Heater.cpp"])["verdict"], "flag")

    def with_hook(self):
        """Writes the hook that the workflow writes, and returns a function that pushes HEAD and gives git's exit code
        and error text."""
        ours, theirs = (self.rev(name) for name in ("side", "master"))
        self.git("init", "-q", "--bare", "remote.git")
        hook = self.dir / ".git/hooks/pre-push"
        hook.parent.mkdir(exist_ok=True)
        script = (HERE / "conflict_guard.py").as_posix()
        python = Path(sys.executable).as_posix()
        hook.write_text(f'#!/bin/sh\nexec "{python}" "{script}" --check-push {ours} {theirs}\n', encoding="utf-8",
                        newline="\n")
        hook.chmod(0o755)

        def run():
            result = subprocess.run(["git", "push", "./remote.git", "HEAD:refs/heads/side"], cwd=self.dir,
                                    capture_output=True, text=True, encoding="utf-8")
            return result.returncode, result.stderr

        return run

    def rev(self, name):
        return subprocess.run(["git", "rev-parse", name], cwd=self.dir, check=True, capture_output=True,
                              text=True).stdout.strip()

    def test_a_resolution_of_the_conflicted_files_may_be_pushed(self):
        self.conflicted_merge(["a b.txt", "gone.txt"])
        push = self.with_hook()
        (self.dir / "a b.txt").write_text("both\n", encoding="utf-8")
        self.git("add", "a b.txt")
        self.git("rm", "-q", "-f", "gone.txt")
        self.git("commit", "-q", "--no-edit")
        self.assertEqual(push()[0], 0)

    def test_a_change_beyond_the_conflicts_is_not_pushed(self):
        for change in ("edit", "remove"):
            with self.subTest(change):
                self.setUp()
                self.conflicted_merge(["a.txt"])
                push = self.with_hook()
                (self.dir / "a.txt").write_text("both\n", encoding="utf-8")
                self.git("add", "a.txt")
                if change == "edit":
                    (self.dir / "platformio.ini").write_text("changed\n", encoding="utf-8")
                    self.git("add", "platformio.ini")
                else:
                    self.git("rm", "-q", "-f", "platformio.ini")
                self.git("commit", "-q", "--no-edit")
                code, error = push()
                self.assertNotEqual(code, 0)
                self.assertIn("- `platformio.ini`", error)
                self.assertNotIn("a.txt", error)

    def test_only_one_merge_of_the_two_sides_is_pushed(self):
        self.conflicted_merge(["a.txt"])
        push = self.with_hook()
        (self.dir / "a.txt").write_text("both\n", encoding="utf-8")
        self.commit({})
        self.commit({"a.txt": "again\n"})
        code, error = push()
        self.assertNotEqual(code, 0)
        self.assertIn("not a single merge", error)


@unittest.skipIf(os.name == "nt", "runs a stand-in for gh from PATH")
class CheckTest(unittest.TestCase):
    """pr_conflicts.sh pr, with a stand-in for gh that answers with one conflicted pull request."""

    def check(self, labelled, owner=True, **env):
        pr = {"state": "open", "mergeable": False, "labels": [{"name": "conflict"}] if labelled else [],
              "head": {"repo": {"full_name": "o/r"}}, "base": {"ref": "master"},
              "author_association": "OWNER" if owner else "NONE"}
        with tempfile.TemporaryDirectory() as tmp:
            gh = Path(tmp) / "gh"
            gh.write_text(f"#!/bin/sh\ncat <<'END'\n{json.dumps(pr)}\nEND\n", encoding="utf-8")
            gh.chmod(0o755)
            env = {"PATH": f"{tmp}:{os.environ['PATH']}", "GITHUB_REPOSITORY": "o/r", "DRY_RUN": "1", "RESOLVE": "1"} | env
            out = subprocess.run(["bash", str(HERE / "pr_conflicts.sh"), "pr", "7"], env=env, check=True,
                                 capture_output=True, text=True).stdout
        return "to resolve: [7]" in out, "issues/7/comments" in out

    def test_a_labelled_pull_request_is_tried_again_only_on_request(self):
        self.assertEqual(self.check(labelled=False), (True, False))
        self.assertEqual(self.check(labelled=True), (False, False))
        self.assertEqual(self.check(labelled=True, RETRY="1"), (True, False))

    def test_a_strangers_pull_request_is_never_resolved(self):
        self.assertEqual(self.check(labelled=False, owner=False, RETRY="1"), (False, True))
        self.assertEqual(self.check(labelled=True, owner=False, RETRY="1"), (False, False))


if __name__ == "__main__":
    unittest.main()
