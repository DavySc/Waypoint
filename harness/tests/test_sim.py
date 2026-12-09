"""The seeded simulator (HARNESS.md layer 4) on the reference.

A run is two or three installs on fake interfaces, 150 random steps with
the faults of HARNESS.md layer 4, the guarantees of SPEC.md asserted
after every step (harness/sim/checks.py), and at the end everything
delivered and S4 and T6 asserted where SPEC.md claims them.

The default tests take a fixed list of seeds per run kind; the larger
run is marked slow.  That the simulator catches bugs is shown in
test_sim_plants.py.
"""

import random

import pytest

from harness.fakes.interfaces import FakeClock, FakeDisk, FakePrivateStorage, FakeRandom
from harness.reference import items
from harness.reference.line import parse_line, write_line
from harness.reference.merge import fold
from harness.reference.storage import App
from harness.sim import view
from harness.sim.adapter import ReferenceHost
from harness.sim.run import KINDS, STEPS, SimError, SimFailure, first_failure, run, shrink
from harness.sim.world import World

SEEDS = range(12)
SLOW_SEEDS = range(12, 300)


# ---- the runs ----------------------------------------------------------------

@pytest.mark.parametrize("kind", sorted(KINDS))
def test_seeded_runs(kind, seeds=SEEDS):
    # covers: S1, S2, S3, S4, S5, M1, M1b, M1c, M2, M3, M4
    # covers: T1, T2, T2b, T3, T4, T4b, T5, T6, T7, U1, U2, U3, U4
    # covers: 1.1, 1.5, 1.7, 1.8, 1.9, 1.10, 1.11, 1.12, 1.13, 3.10
    # covers: 5.3, 5.4, 5.6, 6.1, 6.2, 6.3, 6.5, 7.1, 7.2, 7.3, 7.4
    if seeds is SEEDS:
        stats(kind)
    for seed in seeds if seeds is not SEEDS else ():
        run(ReferenceHost(), KINDS[kind], seed)


@pytest.mark.slow
@pytest.mark.parametrize("kind", sorted(KINDS))
def test_more_seeded_runs(kind):
    # covers: S1, S2, S3, S4, S5, M1, M1b, M1c, M2, M3, M4
    # covers: T1, T2, T2b, T3, T4, T4b, T5, T6, T7, U1, U2, U3, U4
    test_seeded_runs(kind, SLOW_SEEDS)


def test_a_run_is_decided_by_its_seed():
    # covers: S1
    one = run(ReferenceHost(), KINDS["rough"], 5)
    two = run(ReferenceHost(), KINDS["rough"], 5)
    other = run(ReferenceHost(), KINDS["rough"], 6)
    assert one.trace == two.trace and len(one.trace) > STEPS
    assert one.trace != other.trace
    for a, b in zip(one.devices, two.devices):
        assert a.own() == b.own() and a.own() != b""


# ---- the default seeds reach what the checks are for (STYLE.md TEST-2) ---------

_STATS = {}


def stats(kind):
    """The default seeds of a run kind, run once: how often each thing
    was checked, summed over the runs."""
    if kind not in _STATS:
        total = {"runs with a destroyed line": 0}
        for seed in SEEDS:
            world = run(ReferenceHost(), KINDS[kind], seed)
            for name, count in world.checks.stats.items():
                total[name] = total.get(name, 0) + count
            total["runs with a destroyed line"] += world.checks.destroyed
        _STATS[kind] = total
    return _STATS[kind]


def test_the_default_runs_reach_every_kind_of_timer_end():
    # covers: 6.1, 6.2, 6.3, 6.5, T1, T2b, T4, T4b, T6, T7
    seen = stats("calm")
    for name in ("timer: the user starts a timer", "timer: the user stops it",
                 "timer: the user ticks or deletes its task", "timer: correction",
                 "timer: rule 1 of 6.3", "timer: rule 2 of 6.3", "timer: rule 3 of 6.3",
                 "timer: segments", "6.5: the question shows", "T1: a timer runs",
                 "T6: all read all", "T6 at the end", "T7", "S4"):
        assert seen.get(name, 0) > 0, name
    assert seen["S4"] == len(SEEDS)             # every calm run ends with S4


def test_the_default_runs_reach_moves_and_undo():
    # covers: 5.6, 7.1, 7.3, M2, M3, M4, U2, U3
    seen = stats("equal")
    for name in ("move, blue", "move, outlined", "M2: tasks on offer", "undo",
                 "U3: undo on offer", "U3: no undo"):
        assert seen.get(name, 0) > 0, name


M4_KINDS = ("m4", "m4-rough", "m4-shared")


def test_the_m4_runs_reach_moves_undo_and_date_changes():
    # covers: 5.6, 7.1, 7.3, 7.4, 9.1, M2, M3, M4, U2, U3, U4
    # The runs without the timer (docs/PLAN.md H15b) reach what M4 adds.
    for kind in M4_KINDS:
        seen = stats(kind)
        for name in ("move, blue", "move, outlined", "M2: tasks on offer", "undo",
                     "U3: undo on offer", "U3: no undo", "9.1: the local date changes",
                     "7.4: a date change empties filled slots"):
            assert seen.get(name, 0) > 0, (kind, name)
        for name in seen:
            assert not name.startswith(("timer", "T1", "6.5")), (kind, name)
    assert stats("m4")["S4"] == len(SEEDS)


@pytest.mark.parametrize("kind", M4_KINDS)
def test_the_m4_runs_through_the_cores_install(kind):
    # covers: S1, S2, S3, S4, S5, M1, M1b, M1c, M2, M3, M4, U1, U2, U3, U4
    # harness/sim/core.py CoreInstall, with the reference behind the core
    # adapter's Python face (core_standin.py): the runs the core will take
    # pass, step for step as on the reference itself.
    from harness.tests.core_standin import StandInHost
    for seed in SEEDS:
        through_core = run(StandInHost(), KINDS[kind], seed)
        direct = run(ReferenceHost(), KINDS[kind], seed)
        assert [line.split("->")[0] for line in through_core.trace] == \
            [line.split("->")[0] for line in direct.trace]


def test_the_default_runs_reach_the_faults():
    # covers: 1.8, 1.9, 1.10, 1.12, 3.10
    seen = stats("equal")
    for name in ("death", "new cache", "exit: Cannot open local data", "exit: restart",
                 "call that ends in Folder unavailable", "edit after a read pass",
                 "cache rebuilt without lines"):
        assert seen.get(name, 0) > 0, name
    assert seen["S4"] == len(SEEDS) and seen["runs with a destroyed line"] == 0
    assert sum(stats(kind).get("line ended by the repair", 0) for kind in KINDS) > 0
    # S4 at the end only in the runs in which no line was destroyed.
    rough = stats("rough")
    assert rough["runs with a destroyed line"] >= len(SEEDS) - 2
    assert rough.get("S4", 0) == len(SEEDS) - rough["runs with a destroyed line"]
    assert rough.get("cache rebuilt without lines", 0) > 0


def test_the_exclusions_of_shared_ids():
    # covers: S3, T6, T7
    seen = stats("shared")
    assert seen.get("T6: all read all", 0) == 0 and seen.get("T7", 0) == 0
    assert seen.get("T6 at the end", 0) == 0
    assert seen["S4"] == len(SEEDS)
    world = run(ReferenceHost(), KINDS["shared"], 0, devices=3)
    assert [world.checks.exempt(d) for d in world.devices] == [True, True, False]
    # Both devices of the shared id wrote lines, some with the same stamp.
    stamps = [edit.stamp for edit in world.checks.archive.values()]
    assert len(set(stamps)) < len(stamps)


def test_t7_is_asserted_only_with_equal_clocks():
    # covers: T7
    assert stats("equal").get("T7", 0) > 0
    assert stats("skew").get("T7", 0) == 0 and stats("jumps").get("T7", 0) == 0


# ---- fixed cases for the exclusions (STYLE.md TEST-9) -------------------------

CREATE = ("user", 0, ("create", 0, (1, 0)))


def test_a_cache_rebuilt_without_a_log_is_excluded():
    # covers: 1.7, 1.9, S1, S3
    # Device 1 reads device 0's log; the copy vanishes; the cache of
    # device 1 is deleted and rebuilt without those lines.
    ops = [CREATE, ("user", 0, ("length", 0, 2)), ("settle", 1),
           ("vanish", 1, 0, False), ("cache_delete", 1), ("pass", 1)]
    world = World(ReferenceHost(), KINDS["equal"], random.Random(1), devices=2)
    for op in ops[:3]:
        world.step(op)
    b = world.checks.books[1]
    assert len(b.read) == 2 and not b.lost_read
    for op in ops[3:]:
        world.step(op)
    assert b.lost_read and not b.read and world.checks.any_lost
    assert world.checks.exempt(world.devices[1]) and not world.checks.exempt(world.devices[0])
    assert world.devices[1].app.entries() == {}         # S1 still holds: nothing read
    world.finish()                                      # the log comes back: S4
    assert len(b.read) == 2 and world.checks.stats["S4"] == 1
    assert world.checks.stats["T6 at the end"] == 0     # not claimed in this run


def test_a_written_line_lost_before_it_was_applied_is_excluded():
    # covers: 1.12, S3
    # The flush fails after the whole line reached the file; then the own
    # log vanishes.
    ops = [CREATE, ("faulty", 0, "flush fails", 0, ("length", 0, 2))]
    world = World(ReferenceHost(), KINDS["equal"], random.Random(1), devices=2)
    for op in ops:
        world.step(op)
    d, b = world.devices[0], world.checks.books[0]
    assert d.app.unavailable() and len(b.pending) == 1 and len(b.written) == 2
    assert d.own().count(b"\n") == 2 and len(b.read) == 1
    world.step(("vanish", 0, 0, True))
    assert b.lost_own and not b.pending and world.checks.exempt(d)
    world.step(("thirty", 0))
    assert not d.app.unavailable()
    world.step(("user", 0, ("length", 0, 3)))           # goes on without the line
    world.finish()                                      # the lost line comes back
    assert view.eff(b.fold, view.task_ids(b.fold)[0], "len") in (30, 45)
    assert world.checks.stats["S4"] == 1 and world.checks.stats["T6 at the end"] == 0


def test_a_line_that_was_only_late_is_not_excluded():
    # covers: 1.8, 1.12, S3
    # The app dies after the flush; the start applies the line.
    world = World(ReferenceHost(), KINDS["equal"], random.Random(1), devices=2)
    for op in (CREATE, ("faulty", 0, "die after the flush", 0, ("length", 0, 2))):
        world.step(op)
    d, b = world.devices[0], world.checks.books[0]
    assert d.app is None and len(b.pending) == 1
    world.step(("start", 0))
    assert not b.pending and not world.checks.exempt(d) and len(b.read) == 2


def test_two_timers_on_one_task_end_as_one():
    # covers: 6.3, T6, T7
    ops = [CREATE, ("settle", 1), ("user", 0, ("timer_start", 0)),
           ("advance", 60_000), ("user", 1, ("timer_start", 0)), ("advance", 60_000)]
    world = run(ReferenceHost(), KINDS["equal"], 1, ops=ops, devices=2)
    seen = world.checks.stats
    assert seen["timer: rule 3 of 6.3"] == 1 and seen["T6 at the end"] == 1
    assert seen["timer: segments"] == 1 and seen["T7"] >= 1
    runs = [view.own_run(b.fold, d.id) for d, b in zip(world.devices, world.checks.books)]
    assert runs[0] is None and runs[1] is not None
    # Device 0 ran from the start to device 1's start: one minute.
    assert world.checks.books[0].segs == [(1_800_000_000_000, 1_800_000_060_000,
                                           runs[1]["task"])]


# ---- the failure report ---------------------------------------------------------

class TicksWithoutEndingTheTimer(App):
    def tick(self, task):
        now = self.now()
        self._act(now, [(task, "done", now)])


def test_a_failure_names_the_guarantee_the_seed_and_the_steps():
    # covers: T1
    host = ReferenceHost(TicksWithoutEndingTheTimer)
    failure = first_failure(host, KINDS["calm"], range(20))
    assert failure is not None and failure.guarantee == "T1"
    text = str(failure)
    assert text.startswith("T1: ")
    assert "seed %d, failed at step %d" % (failure.seed, failure.step) in text
    assert "python -m harness.sim --kind calm --seed %d" % failure.seed in text
    assert len(failure.trace) == failure.step == len(failure.ops)
    assert failure.trace[-1].endswith("-> FAILED") and "'tick" in failure.trace[-1]
    for number, line in enumerate(failure.trace, 1):
        assert line.startswith("%4d  " % number)
    # The same seed fails in the same way again, and so do its ops.
    with pytest.raises(SimFailure) as again:
        run(host, KINDS["calm"], failure.seed)
    assert str(again.value) == text
    with pytest.raises(SimFailure) as replayed:
        run(host, KINDS["calm"], failure.seed, ops=failure.ops)
    assert replayed.value.trace == failure.trace
    # The reference passes that seed.
    run(ReferenceHost(), KINDS["calm"], failure.seed)


def test_shrinking_keeps_the_failure_and_drops_steps():
    # covers: T1
    host = ReferenceHost(TicksWithoutEndingTheTimer)
    failure = first_failure(host, KINDS["calm"], range(20))
    small = shrink(host, failure)
    assert small.guarantee == "T1" and small.seed == failure.seed
    assert len(small.ops) <= 6 < len(failure.ops)
    # What is left: a task, a timer on it, the tick.
    names = [op[2][0] for op in small.ops if op[0] == "user"]
    assert names[-1] in ("tick", "tick_timed") and "create" in names
    assert any(name in ("timer_start", "start_timed") for name in names)
    with pytest.raises(SimFailure):
        run(host, KINDS["calm"], small.seed, ops=small.ops)


def test_a_crash_of_the_implementation_is_an_error_not_a_caught_bug():
    # covers: S1
    class Crashes(App):
        def set_length(self, task, minutes):
            raise KeyError("boom")
    with pytest.raises(SimError, match="boom") as caught:
        for seed in range(5):
            run(ReferenceHost(Crashes), KINDS["calm"], seed)
    assert not isinstance(caught.value, AssertionError)


# ---- what the checks compute for themselves -----------------------------------

def test_the_checks_read_the_cache_from_the_bytes_in_the_folder():
    # covers: S1, 1.7
    # An app that drops a line it has read keeps `pos` and `head` right;
    # S1 fails, because the expected cache is not the app's own list.
    class DropsALine(App):
        def _read_log(self, name, data, counting):
            super()._read_log(name, data, counting)
            if not name.startswith(self.id) and len(self.store.lines) > 2:
                del self.store.lines[1]
                self._folded = (-1, {})
    failure = first_failure(ReferenceHost(DropsALine), KINDS["calm"], range(5))
    assert failure is not None and failure.guarantee in ("S1", "S5")


def test_view_agrees_with_the_reference_on_a_small_day():
    # covers: 5.1, 5.2, 5.3, 5.4, 6.4
    clock, private, disk = FakeClock(), FakePrivateStorage(), FakeDisk()
    rng = FakeRandom(3)
    app = App(clock, rng, private, disk)
    today = app.today()
    index = items.to_date(today).weekday()
    tasks = [app.create_task("t%d" % n, today, 0) for n in range(3)]
    for task, minutes in zip(tasks, (30, 60, 45)):
        app.set_length(task, minutes)
    app.change_budget(index, 90)
    app.tick(tasks[2])
    app.set_start(tasks[1], 600)
    data = disk.folder(private.default_folder).files[app.own]
    lines = [parse_line(raw + b"\n") for raw in bytes(data).split(b"\n")[:-1]]
    cache = fold(lines)
    assert view.shown(cache) == {key: (edit.stamp, write.value_bytes)
                                 for key, (edit, write) in app.cache().items()}
    assert view.free(cache, today) == app.free(today) == -45
    assert view.day_line(cache, today) == app.day_line(today) == ("45 min over", True)
    assert view.free_of_line(app.day_line(today)) == -45
    assert view.offers(cache, today, today, app.id) == {tasks[0]: False}
    assert [o["task"] for o in app.offers(today)] == [tasks[0]]
    assert view.offers(cache, today, items.day_after(today), app.id) == {}
    built = {}
    for edit in reversed(lines):
        view.add_line(built, edit)
    assert view.shown(built) == view.shown(cache)


def test_minutes_text_is_read_back():
    # covers: 0.4, 5.2
    for n in (0, 1, 59, 60, 61, 120, 125, 1440):
        assert view.minutes_of(items.minutes_text(n)) == n
    assert view.free_of_line(("Fits exactly", False)) == 0
    assert view.free_of_line(("2 h 5 free", False)) == 125
    assert view.free_of_line(("1 h over", True)) == -60
    with pytest.raises(ValueError):
        view.free_of_line(("nothing", False))


def test_union_of_intervals():
    # covers: 6.4
    assert view.union_ms([]) == 0
    assert view.union_ms([(0, 10), (5, 20), (30, 40)]) == 30
    assert view.union_ms([(5, 6), (0, 10)]) == 10


def test_a_line_helper_for_the_checks():
    # covers: 1.5
    one = parse_line(write_line(5, 0, "00000000000000a1", [("t" + "0" * 16, "len", 10)]))
    two = parse_line(write_line(5, 0, "00000000000000a1", [("t" + "0" * 16, "len", 9)]))
    for order in ((one, two), (two, one)):
        cache = {}
        for edit in order:
            view.add_line(cache, edit)
        assert view.eff(cache, "t" + "0" * 16, "len") == 9      # b"9" > b"10"


def test_a_timer_ended_in_the_call_that_lost_the_cache():
    # covers: 1.9, 6.3
    # Found by the larger hunt (skew seed 1050, made smaller).  Device 0
    # reads the newer run of device 1, ends its own timer by rule 3, and
    # then two cache transactions fail: the cache is deleted and the app
    # exits (1.9).  The cache no longer says what the app had read, so
    # the checks take the complete read pass that precedes any write.
    ops = [("user", 1, ("create", 1, (2, 0))), ("user", 1, ("day", 442, 2, 1)),
           ("user", 0, ("create", 1, (2, 0))), ("user", 0, ("timer_start", 438)),
           ("settle", 1), ("user", 1, ("budget", 2, 3)), ("cache_fail", 0, 2, 5),
           ("advance", 600000), ("user", 1, ("start_timed", 313)),
           ("user", 0, ("start_time", 89, 720)), ("settle", 0)]
    world = run(ReferenceHost(), KINDS["skew"], 1050, ops=ops)
    assert world.checks.stats["edit in a call that lost the cache"] == 1
    assert world.checks.stats["timer: rule 3 of 6.3"] >= 1
    assert any(key.startswith("exit: ") for key in world.checks.stats)


def test_the_store_runs_reach_the_faults():
    # covers: 1.8, 1.9, 1.10, 1.12, 3.10, S4
    # docs/PLAN.md H15: the store-only runs meet the faults of section 1.
    seen = {}
    for kind in ("store", "store-rough", "store-shared"):
        for name, count in stats(kind).items():
            seen[name] = seen.get(name, 0) + count
    for name in ("death", "new cache", "exit: Cannot open local data", "exit: restart",
                 "call that ends in Folder unavailable", "edit by a user action",
                 "line ended by the repair", "S4"):
        assert seen.get(name, 0) > 0, name
    assert not any(count and name.startswith(("timer:", "move", "undo", "U3", "M2"))
               for name, count in seen.items())
