"""Host tests for shard_robot.py. Run: python -m unittest discover -s fork/scripts/ci -p "test_shard_robot.py" """

import contextlib
import io
import itertools
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shard_robot as shards  # noqa: E402


def run(*argv):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        status = shards.main([str(a) for a in argv])
    return status, out.getvalue().split(), err.getvalue()


class SplitTests(unittest.TestCase):
    def test_every_name_lands_in_exactly_one_shard(self):
        names = ["a", "b", "c", "d", "e", "f", "g"]
        for count in (1, 2, 3, 7):
            parts = shards.split(names, {"a": 90, "b": 5, "c": 40}, count)
            self.assertEqual(sorted(itertools.chain.from_iterable(parts)), names)

    def test_the_longest_file_starts_first_in_its_shard(self):
        parts = shards.split(["a", "b", "c"], {"a": 10, "b": 300, "c": 20}, 1)
        self.assertEqual(parts, [["b", "c", "a"]])

    def test_the_sums_stay_close(self):
        weights = {"a": 400, "b": 390, "c": 200, "d": 170, "e": 160, "f": 150}
        a, b = shards.split(list(weights), weights, 2)
        self.assertLess(abs(sum(weights[n] for n in a) - sum(weights[n] for n in b)), 60)

    def test_a_file_without_a_weight_gets_the_default_and_is_still_run(self):
        parts = shards.split(["known", "new"], {"known": 10}, 2)
        self.assertEqual(sorted(itertools.chain.from_iterable(parts)), ["known", "new"])
        self.assertEqual(parts[0], ["new"])  # the default is longer than 10 s, so it takes the first shard

    def test_the_result_does_not_depend_on_the_order_of_the_names(self):
        weights = {"a": 5, "b": 5, "c": 5, "d": 5}
        self.assertEqual(shards.split(["a", "b", "c", "d"], weights, 2), shards.split(["d", "c", "b", "a"], weights, 2))


class RepoTests(unittest.TestCase):
    """The real fork/sim-stm32/tests/ and its weights.txt."""

    def test_the_shards_together_are_every_robot_file(self):
        on_disk = sorted(f"fork/sim-stm32/tests/{p.stem}.robot" for p in shards.TESTS.glob("*.robot"))
        self.assertTrue(on_disk)
        for count in (1, 2, 3):
            printed = []
            for shard in range(1, count + 1):
                status, files, _ = run(shard, count)
                self.assertEqual(status, 0)
                printed += files
            self.assertEqual(sorted(printed), on_disk)

    def test_every_weighed_file_exists(self):
        weights = shards.read_weights(shards.WEIGHTS)
        on_disk = {p.stem for p in shards.TESTS.glob("*.robot")}
        self.assertEqual(sorted(set(weights) - on_disk), [], "weights.txt names a file that is gone")

    def test_a_shard_out_of_range_is_refused(self):
        for argv in ((0, 2), (3, 2)):
            status, files, err = run(*argv)
            self.assertEqual((status, files), (2, []))
            self.assertIn("not in 1..2", err)

    def test_more_shards_than_files_is_refused_not_run_as_everything(self):
        count = len(list(shards.TESTS.glob("*.robot"))) + 1
        status, files, err = run(count, count)
        self.assertEqual((status, files), (2, []))
        self.assertIn("no file", err)


class WeightsFileTests(unittest.TestCase):
    def test_comments_and_blank_lines_are_skipped(self):
        import tempfile
        import pathlib

        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "weights.txt"
            path.write_text("# header\n\nplant 400  # long\nboot 70\n", encoding="utf-8")
            self.assertEqual(shards.read_weights(path), {"plant": 400, "boot": 70})

    def test_a_malformed_line_is_an_error(self):
        import tempfile
        import pathlib

        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "weights.txt"
            path.write_text("plant\n", encoding="utf-8")
            with self.assertRaises(ValueError):
                shards.read_weights(path)


if __name__ == "__main__":
    unittest.main()
