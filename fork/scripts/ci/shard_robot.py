#!/usr/bin/env python3
"""Splits the BlackPill sim's Robot files between the shards of the CI job `stm32-sim` (T-98).

    python fork/scripts/ci/shard_robot.py <shard> <shards>      shard is 1-based; prints that shard's files, one per line

Every file in fork/sim-stm32/tests/ lands in exactly one shard, so a new file is never left out: a file that
fork/sim-stm32/tests/weights.txt does not list gets DEFAULT_WEIGHT. The weights only decide how the work is balanced.
The files are split longest first into the lightest shard, and each shard prints its files longest first, which is the
order `renode-test --jobs` starts them in.

Exit status: 0 files printed, 2 the arguments are wrong or the shard would be empty (an empty list would make
`fork/scripts/sim.sh stm32 test` run every file, so it is refused).
"""

import argparse
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
TESTS = ROOT / "fork" / "sim-stm32" / "tests"
WEIGHTS = TESTS / "weights.txt"
DEFAULT_WEIGHT = 150  # seconds: about the median of the files weighed on 2026-12-09


def read_weights(path):
    """{file name without .robot: seconds} from lines of `name seconds`; # starts a comment."""
    weights = {}
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) != 2 or not parts[1].isdigit():
            raise ValueError(f"{path.name} line {number}: want `name seconds`, got {line!r}")
        weights[parts[0]] = int(parts[1])
    return weights


def split(names, weights, count):
    """The names in `count` shards, each longest first. Longest first into the lightest shard keeps the sums close."""
    weight = {name: weights.get(name, DEFAULT_WEIGHT) for name in names}
    order = sorted(names, key=lambda name: (-weight[name], name))
    shards = [[] for _ in range(count)]
    totals = [0] * count
    for name in order:
        lightest = min(range(count), key=lambda i: (totals[i], i))
        shards[lightest].append(name)
        totals[lightest] += weight[name]
    return shards


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("shard", type=int, help="which shard to print, from 1")
    parser.add_argument("shards", type=int, help="how many shards there are")
    args = parser.parse_args(argv)
    if not 1 <= args.shard <= args.shards:
        print(f"shard_robot: shard {args.shard} is not in 1..{args.shards}", file=sys.stderr)
        return 2
    names = sorted(path.stem for path in TESTS.glob("*.robot"))
    weights = read_weights(WEIGHTS)
    for gone in sorted(set(weights) - set(names)):
        print(f"shard_robot: weights.txt names {gone}, which is not in fork/sim-stm32/tests/", file=sys.stderr)
    mine = split(names, weights, args.shards)[args.shard - 1]
    if not mine:
        print(f"shard_robot: shard {args.shard} of {args.shards} has no file: use fewer shards", file=sys.stderr)
        return 2
    for name in mine:
        print((TESTS / f"{name}.robot").relative_to(ROOT).as_posix())
    return 0


if __name__ == "__main__":
    sys.exit(main())
