#!/usr/bin/env python3
"""What the random comparison reaches and which planted bugs it finds.

    python -m harness.compare.measure [--budget N] [--reach] [--plants]
                                      [--only TEXT] [--names FILE] [--hints] [--known]
                                      [--scope m3|m4|m5]

`--reach` prints, over the first N sequences of the corpus: the count of
each step and event, of each outcome of an edit, of each view with what
is open on top of it, and of each part of `screen()` that held a value.
`--plants` runs every planted bug (plants.py) against the same sequences
(those of plants.KNOWN_MISSES only with `--known`) and prints the number of the first sequence that tells it from the
reference, or "missed".  `--hints` writes those numbers to hints.json,
which only saves time: the test starts each plant at its hinted sequence
and still goes through the others when the hint is stale.
"""

import argparse
import json
import os
import sys
import time

from harness.compare import generate
from harness.compare.adapter import reference
from harness.compare.compare import Reach, check, record

BUDGET = 1000                           # sequences of the corpus a plant may need
HERE = os.path.dirname(os.path.abspath(__file__))
HINTS = os.path.join(HERE, "hints.json")


def hints_file(scope=None):
    """The hints of the whole comparison, or of a scope (scope.py)."""
    return HINTS if scope is None else os.path.join(HERE, "hints_%s.json" % scope.name)


class Corpus:
    """The first sequences of the corpus, each run on the reference when
    it is first asked for."""

    def __init__(self, reach=None, scope=None):
        self.reach = reach
        self.scope = scope
        self._recorded = {}

    def steps(self, number):
        return generate.sequence(number, self.scope)

    def recording(self, number):
        if number not in self._recorded:
            self._recorded[number] = record(self.steps(number), reach=self.reach,
                                            scope=self.scope)
        return self._recorded[number]

    def found_at(self, new_app, budget=BUDGET, hint=None):
        """The number of the first sequence, in the order tried, on which
        the comparison tells this variant from the reference, with the
        difference; (None, None) when no sequence below `budget` does.
        The hinted sequence is tried first.  A sequence on which the
        variant only raises does not count: a planted bug is found by what
        it shows or writes, not because the plant's own code broke."""
        # A plant under a scope has the features of later milestones off too:
        # it is the reference with one bug, as the scope's reference is.
        variant = new_app if self.scope is None else self.scope.app(new_app)
        order = list(range(budget))
        if hint is not None and 0 <= hint < budget:
            order.remove(hint)
            order.insert(0, hint)
        for number in order:
            difference = check(self.recording(number), reference(variant), scope=self.scope)
            if difference is not None and not difference.raised:
                return number, difference
        return None, None


def load_hints(scope=None):
    try:
        with open(hints_file(scope), encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return {}


def main(argv):
    from harness.compare import plants

    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--budget", type=int, default=BUDGET)
    ap.add_argument("--reach", action="store_true")
    ap.add_argument("--plants", action="store_true")
    ap.add_argument("--only", default="")
    ap.add_argument("--names", help="a file of plant names, one a line")
    ap.add_argument("--hints", action="store_true")
    ap.add_argument("--scope", choices=("m3", "m4", "m5"), help="run under a scope (scope.py)")
    ap.add_argument("--known", action="store_true",
                    help="also run the plants of plants.KNOWN_MISSES")
    args = ap.parse_args(argv[1:])

    from harness.compare import scope as scopes
    scope = {"m3": scopes.M3, "m4": scopes.M4, "m5": scopes.M5}.get(args.scope)
    reach = Reach()
    corpus = Corpus(reach, scope)
    started = time.time()
    for number in range(args.budget):
        corpus.recording(number)
    print("%d sequences, %d operations, %.1f s on the reference"
          % (args.budget, sum(len(corpus.recording(n)) for n in range(args.budget)),
             time.time() - started))
    if args.reach:
        print(reach.report())
    if not (args.plants or args.hints):
        return 0
    hints, missed = {}, []
    wanted = None
    if args.names:
        with open(args.names, encoding="utf-8") as f:
            wanted = set(f.read().split())
    for name, cls in plants.everything():
        if args.only not in name or wanted is not None and name not in wanted:
            continue
        if name in (plants.KNOWN_MISSES if scope is None else scopes.misses(scope)) \
                and not args.known:
            continue
        started = time.time()
        number, difference = corpus.found_at(cls, args.budget)
        if number is None:
            missed.append(name)
            print("%-75s missed (%.1f s)" % (name, time.time() - started))
            continue
        hints[name] = number
        how = "raised" if str(difference.got).startswith("raised") else "differs"
        print("%-75s %4d  %s  %s" % (name, number, how, difference.where[:60]))
    print("%d plants, %d missed within %d sequences" % (len(hints) + len(missed),
                                                         len(missed), args.budget))
    for name in missed:
        print("  missed: " + name)
    if args.hints:
        with open(hints_file(scope), "w", encoding="utf-8") as f:
            json.dump(hints, f, indent=0, sort_keys=True)
            f.write("\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
