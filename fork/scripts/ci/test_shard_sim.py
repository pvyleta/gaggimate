"""Host tests for the shards of fork/scripts/sim_tests/run_suite.py. No simulator is needed.

Run: python -m unittest discover -s fork/scripts/ci -p "test_shard_sim.py" """

import collections
import os
import pathlib
import re
import subprocess
import sys
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[3]
RUN_SUITE = ROOT / "fork" / "scripts" / "sim_tests" / "run_suite.py"
WORKFLOW = ROOT / ".github" / "workflows" / "fork-ci.yml"

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shard_robot  # noqa: E402


def run_suite(env, *arguments):
    # A process of its own: the tests read GM_SIM_ENV when they are imported.
    return subprocess.run([sys.executable, str(RUN_SUITE), "--list", *arguments], capture_output=True, text=True,
                          env=dict(os.environ, GM_SIM_ENV=env), timeout=60)


def listed(env, *arguments):
    result = run_suite(env, *arguments)
    if result.returncode:
        raise AssertionError(result.stderr)
    return result.stdout.split()


def ci_shards():
    """{env: [shard, ...]} of the sim job's matrix."""
    shards = collections.defaultdict(list)
    for env, shard in re.findall(r"- \{ env: (display-sim\S*), shard: (\S+) \}", WORKFLOW.read_text(encoding="utf-8")):
        shards[env].append(shard)
    return shards


class CiShardTests(unittest.TestCase):
    def test_ci_runs_both_simulators(self):
        self.assertEqual(sorted(ci_shards()), ["display-sim", "display-sim-wide"])

    def test_every_test_is_in_exactly_one_of_cis_shards(self):
        for env, shards in ci_shards().items():
            with self.subTest(env=env):
                everything = listed(env)
                self.assertTrue(any(name.startswith("boot_") for name in everything))
                self.assertTrue(any(name.startswith("test_display_sim.") for name in everything))
                parts = [name for shard in shards for name in listed(env, "--shard", shard)]
                self.assertEqual(sorted(parts), sorted(everything))


class ShardTests(unittest.TestCase):
    def test_a_shard_out_of_range_is_refused(self):
        for shard in ("0/2", "3/2", "2", "1/0"):
            with self.subTest(shard=shard):
                self.assertEqual(run_suite("display-sim", "--shard", shard).returncode, 2)

    def test_more_shards_than_tests_is_refused(self):
        self.assertEqual(run_suite("display-sim", "--shard", "999/999").returncode, 2)

    def test_every_weighed_name_exists(self):
        names = set()
        for test in listed("display-sim-wide"):
            module, name, _test = test.split(".")
            names.add(module if module.startswith("boot_") else name)
        weights = shard_robot.read_weights(RUN_SUITE.parent / "weights.txt")
        self.assertEqual(sorted(set(weights) - names), [], "weights.txt names a test class or boot file that is gone")


if __name__ == "__main__":
    unittest.main()
