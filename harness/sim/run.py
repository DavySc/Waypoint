"""One run of the simulator from a seed; run kinds; the failure report;
shrinking.

    python -m harness.sim --kind equal --seed 3
    python -m harness.sim --kind rough --seed 0 --count 500     (seeds 0-499)
    python -m harness.sim --kind equal --seed 3 --shrink

A run is decided by (kind, seed, steps): the same three give the same
steps and the same result.  A failure is a `SimFailure`: it names the
guarantee, the seed and the step, and holds the trace and the ops, so
that the run can be made again (`run(host, kind, seed, ops=failure.ops)`)
or made smaller (`shrink`).
"""

import argparse
import random
import sys
import time

from harness.sim.adapter import ReferenceHost
from harness.sim.checks import Failure
from harness.sim.world import World

STEPS = 150


class Kind:
    """What a run may contain.  The checks read it to know which
    guarantees SPEC.md claims in such a run (HARNESS.md layer 4).

    equal    every device clock shows true time (T7 is asserted)
    skew     device clocks are ahead or behind by a fixed amount
    jumps    device clocks jump (T2b, T4, T4b are not claimed)
    shared   two devices share an install id (S3 and T1-T7 are not
             claimed for those two; T6 and T7 not in the run)
    rough    faults that destroy lines (no S4 and no T6 at the end)
    faults   how often the other faults come, 0 for never
    store    store only (docs/PLAN.md H15): the user's actions are raw
             edits (Install.edit), no timers, no Move, no Undo; only the
             guarantees of section 1 (S1-S5 and the rules of 1.x, 3.10)
             are asserted, so an implementation that has only the store
             (M2) can be run
    m4       the milestone M4 runs (docs/PLAN.md H15b): the user actions
             of sections 3, 5.6 and 7.3 and local date changes (time
             zones), no timer: S1-S5, M1-M4, U1-U4 and the rules of
             sections 1, 3, 5, 7 and 9.1 are asserted, nothing of section
             6, so that a core without the timer (M4) can be run
    """

    def __init__(self, name, skew=False, jumps=False, shared=False, rough=False,
                 faults=1.0, store=False, m4=False):
        self.name = name
        self.skew = skew or jumps
        self.jumps = jumps
        self.shared = shared
        self.rough = rough
        self.faults = faults
        self.store = store
        self.m4 = m4
        self.timers = not (store or m4)     # section 6 is in the run
        self.zones = jumps or m4            # the time zone changes
        self.equal = not self.skew

    def __repr__(self):
        return "Kind(%r)" % self.name


KINDS = {kind.name: kind for kind in (
    Kind("calm", faults=0.0),
    Kind("equal"),
    Kind("skew", skew=True),
    Kind("jumps", jumps=True),
    Kind("shared", skew=True, shared=True),
    Kind("rough", skew=True, rough=True),
    Kind("chaos", jumps=True, shared=True, rough=True),
    Kind("store", skew=True, store=True),
    Kind("store-rough", skew=True, rough=True, store=True),
    Kind("store-shared", skew=True, shared=True, store=True),
    Kind("m4", skew=True, m4=True),
    Kind("m4-rough", skew=True, rough=True, m4=True),
    Kind("m4-shared", skew=True, shared=True, m4=True),
)}


class SimFailure(AssertionError):
    """A run failed an assertion of checks.py."""

    def __init__(self, failure, kind, seed, ops, trace, step):
        self.guarantee = failure.guarantee
        self.detail = failure.detail
        self.kind = kind
        self.seed = seed
        self.step = step
        self.ops = list(ops)
        self.trace = list(trace)
        super().__init__(self.report())

    def report(self):
        return ("%s: %s\n"
                "run kind %r, seed %d, failed at step %d\n"
                "again: python -m harness.sim --kind %s --seed %d\n"
                "the steps so far:\n%s"
                % (self.guarantee, self.detail, self.kind.name, self.seed, self.step,
                   self.kind.name, self.seed, "\n".join(self.trace)))


class SimError(Exception):
    """Something other than an assertion went wrong in a run: an error of
    the harness or a crash of the implementation.  Never a pass, and never
    a caught bug (STYLE.md TEST-7)."""


def run(host, kind, seed, steps=STEPS, ops=None, devices=None):
    """One run.  With `ops`, those ops are carried out instead of new
    ones being chosen; with `devices`, the world has that many devices
    instead of the number the seed gives.  Returns the world; raises
    SimFailure."""
    rng = random.Random("%s/%d" % (kind.name, seed))
    done = []
    world = None
    try:
        world = World(host, kind, rng, devices)
        if ops is None:
            for _ in range(steps):
                op = world.next_op(rng)
                done.append(op)
                world.step(op)
        else:
            for op in ops:
                done.append(op)
                world.step(op)
        world.finish()
    except Failure as failure:
        raise SimFailure(failure, kind, seed, done, world.trace if world else [],
                         world.steps if world else 0) from None
    except Exception as error:
        raise SimError("run kind %r, seed %d, step %d: %r\n%s" % (
            kind.name, seed, len(done), error,
            "\n".join(world.trace if world else []))) from error
    return world


def first_failure(host, kind, seeds, steps=STEPS):
    """The SimFailure of the first seed that fails, or None."""
    for seed in seeds:
        try:
            run(host, kind, seed, steps)
        except SimFailure as failure:
            return failure
    return None


def shrink(host, failure, max_runs=600):
    """A shorter list of ops that fails the same guarantee: ops are left
    out, in ever smaller groups, for as long as the run still fails.
    Returns the SimFailure of the shortest run found.

    The number of devices and their clock offsets come from the seed and
    are not made smaller."""
    best = failure
    runs = 0

    def still_fails(ops):
        nonlocal runs
        runs += 1
        try:
            run(host, failure.kind, failure.seed, ops=ops)
        except SimFailure as found:
            return found if found.guarantee == failure.guarantee else None
        except SimError:
            return None
        return None

    size = max(1, len(best.ops) // 2)
    while size >= 1 and runs < max_runs:
        at = 0
        while at < len(best.ops) and runs < max_runs:
            found = still_fails(best.ops[:at] + best.ops[at + size:])
            if found is not None:
                best = found
            else:
                at += size
        size //= 2
    return best


def main(argv=None):
    parser = argparse.ArgumentParser(description="The seeded simulator on the reference.")
    parser.add_argument("--kind", default="all", choices=sorted(KINDS) + ["all"])
    parser.add_argument("--seed", type=int, default=0)
    parser.add_argument("--count", type=int, default=1, help="number of seeds from --seed on")
    parser.add_argument("--steps", type=int, default=STEPS)
    parser.add_argument("--shrink", action="store_true")
    parser.add_argument("--trace", action="store_true", help="print the trace of a passing run")
    parser.add_argument("--core", metavar="LIB",
                        help="run the C core's shared library (H12) instead of the reference; "
                             "the store kinds from M2, the m4 kinds from M4")
    args = parser.parse_args(argv)
    if args.core:
        from harness.sim.core import CoreHost
        host = CoreHost(args.core)
    else:
        host = ReferenceHost()
    kinds = sorted(KINDS) if args.kind == "all" else [args.kind]
    failed = 0
    started = time.time()
    for name in kinds:
        for seed in range(args.seed, args.seed + args.count):
            try:
                world = run(host, KINDS[name], seed, args.steps)
            except SimFailure as failure:
                failed += 1
                if args.shrink:
                    failure = shrink(host, failure)
                    print("made smaller: %d ops" % len(failure.ops))
                print(failure.report())
                print()
            else:
                if args.trace:
                    print("\n".join(world.trace))
    print("%d run(s) failed of %d, %.1f s"
          % (failed, len(kinds) * args.count, time.time() - started))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
