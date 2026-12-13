"""The bounded exhaustive timer driver (HARNESS.md layer 2) on the
reference, and on references with one planted bug each (STYLE.md TEST-5).

The configs follow those of WaypointTimer in SPEC.md section 11: CONFIGS
cut down to what an enumeration in Python finishes in seconds, SLOW (only
in CI or with WAYPOINT_SLOW=1) up to the sizes of the WaypointTimer
configs themselves.
"""

import os

import pytest

from harness.reference.install import Install
from harness.reference.timer import MINUTE
from harness.replay.timer_driver import Bounds, Failed, TimerDriver

# name -> (bounds, states, steps)
CONFIGS = {
    # One install, two tasks: T3 with tick, un-tick, start again and switch.
    "local": (Bounds((0,), tasks=2, max_t=2, max_starts=2, max_done=2), 8575, 8574),
    # One install; one unit is 31 minutes and the task is 1 minute long,
    # so the question of 6.5 shows after one unit; every m is tried.
    "correct": (Bounds((0,), max_t=2, max_starts=2, max_done=1, tick=31, length=1,
                       correct="all"), 3775, 3838),
    # One install whose clock jumps: `max(now, E)` of 6.1.
    "jumps": (Bounds((0,), max_t=1, max_starts=3, max_done=1, jumps=(0,)), 11364, 28788),
    "jumps_switch": (Bounds((0,), tasks=2, max_t=0, max_starts=3, jumps=(0,)), 6225, 15792),
    # Two installs, one clock 2 units ahead.
    "skew": (Bounds((0, 2), max_t=1, max_starts=1, max_done=1), 2752, 4800),
    "skew_b": (Bounds((2, 0), max_t=1, max_starts=1, max_done=1), 2752, 4800),
    # Tick, un-tick and a start: only the winning done-value counts.
    "ticks": (Bounds((0, 2), max_t=0, max_starts=1, max_done=2), 1870, 3228),
    # Clocks agree: T7.  Lines also arrive several in one read pass.
    "noskew": (Bounds((0, 0), max_t=1, max_starts=1, max_done=1, passes=True), 3635, 7601),
    # Two tasks, so that one read pass can bring a tick of the task being
    # timed and a newer run: the order of the tests of 6.3.
    "order": (Bounds((0, 0), tasks=2, max_t=1, max_starts=1, max_done=1, passes=True,
                     limits={0: (1, 2), 1: (1, 2)}), 13312, 25373),
    # Corrections with two installs.
    "correct_two": (Bounds((0, 2), max_t=1, max_starts=1, max_done=1, tick=31, length=1,
                           correct="edges"), 7494, 13755),
    # A timer ended by rule 3 (jumps_r) or rule 1 (jumps_d) of 6.3, then
    # the clock goes back and the install starts again.
    "jumps_r": (Bounds((0, 1), max_t=0, max_starts=2, jumps=(0,), limits={1: (1, 1)}),
                6834, 23007),
    "jumps_d": (Bounds((0, 1), tasks=2, max_t=0, max_starts=2, max_done=1, jumps=(0,),
                       max_jumps=2, limits={0: (2, 3), 1: (0, 1)}), 14812, 27842),
}

SLOW = {
    "restart": (Bounds((0, 2), max_t=1, max_starts=2), 25455, 49678),
    # Three installs: one read pass can bring two newer runs.
    "three": (Bounds((0, 0, 0), max_t=1, max_starts=1, passes=True,
                     limits={1: (1, 1), 2: (1, 1)}), 74577, 321034),
    "order_full": (Bounds((0, 0), tasks=2, max_t=1, max_starts=1, max_done=1,
                          passes=True), 43260, 92089),
    "jumps_d_full": (Bounds((0, 1), tasks=2, max_t=0, max_starts=2, max_done=1,
                            jumps=(0,), limits={1: (0, 1)}), 79227, 259770),
    # The sizes of the WaypointTimer configs (HARNESS.md layer 2):
    # WaypointTimer.cfg (2 devices with skews 0 and 2, 2 tasks, MaxT 2,
    # MaxStarts 1, MaxDone 2; about 20 minutes) and _jumps1 (1 device
    # with skew 1, MaxT 3, MaxStarts 3, MaxDone 1, jumps).
    "config": (Bounds((0, 2), tasks=2, max_t=2, max_starts=1, max_done=2), 2134189, 4017582),
    "config_jumps1": (Bounds((1,), max_t=3, max_starts=3, max_done=1, jumps=(0,)),
                      108081, 289257),
}


@pytest.mark.parametrize("name", sorted(CONFIGS))
def test_timer_driver(name):
    # covers: 6.1, 6.2, 6.3, 6.4, 6.5, T1, T2, T2b, T3, T4, T4b, T5, T6, T7
    bounds, states, steps = CONFIGS[name]
    assert TimerDriver(Install, bounds).run() == (states, steps)


@pytest.mark.slow
@pytest.mark.parametrize("name", sorted(SLOW))
def test_timer_driver_larger(name):
    # covers: 6.1, 6.2, 6.3, T1, T2, T2b, T3, T4, T4b, T5, T6, T7
    bounds, states, steps = SLOW[name]
    assert TimerDriver(Install, bounds).run() == (states, steps)


# ---- on the core (docs/PLAN.md H12c) -------------------------------------------
#
# The same enumerations with the C core behind harness/compare/core_adapter.py
# CoreReplayInstall: the rules by wp_test_user_action, the last step of a read
# pass by wp_test_after_read_pass, the run and the measured minutes by
# wp_test_own_run and wp_test_measured_minutes, the question from the screen,
# every state a wp_test_clone.  Run when WAYPOINT_CORE_LIB names the shared
# library.  The same states and steps as on the reference: the core's logs are
# the reference's, byte for byte.

LIBRARY = os.environ.get("WAYPOINT_CORE_LIB")
needs_core = pytest.mark.skipif(not LIBRARY, reason="WAYPOINT_CORE_LIB is not set")


@needs_core
@pytest.mark.parametrize("name", sorted(CONFIGS))
def test_timer_driver_on_the_core(name):
    # covers: 6.1, 6.2, 6.3, 6.4, 6.5, T1, T2, T2b, T3, T4, T4b, T5, T6, T7
    from harness.compare.core_adapter import core_install
    bounds, states, steps = CONFIGS[name]
    assert TimerDriver(core_install(LIBRARY), bounds).run() == (states, steps)


@needs_core
@pytest.mark.slow
@pytest.mark.parametrize("name", ["restart", "three", "order_full", "jumps_d_full"])
def test_timer_driver_larger_on_the_core(name):
    # covers: 6.1, 6.2, 6.3, T1, T2, T2b, T3, T4, T4b, T5, T6, T7
    from harness.compare.core_adapter import core_install
    bounds, states, steps = SLOW[name]
    assert TimerDriver(core_install(LIBRARY), bounds).run() == (states, steps)


def test_timer_driver_through_the_core_adapter():
    # The path of the two tests above, on the reference behind the adapter's
    # Python face (harness/tests/core_standin.py): it passes, and it catches.
    # covers: 6.1, 6.2, 6.3, 6.5
    from harness.tests.core_standin import standin_install
    for name in ("ticks", "correct"):
        bounds, states, steps = CONFIGS[name]
        assert TimerDriver(standin_install(), bounds).run() == (states, steps)
    with pytest.raises(Failed):
        TimerDriver(standin_install(StopKeepsRun), CONFIGS["local"][0]).run()
    with pytest.raises(Failed):
        TimerDriver(standin_install(EndNotClampedToStart), CONFIGS["jumps"][0]).run()


# ---- planted bugs ------------------------------------------------------------

class LastEndForgetsReadPass(Install):
    """E of 6.1 ignores the segments written by 6.3."""
    _by_pass = frozenset()

    def clone(self):
        other = super().clone()
        other._by_pass = self._by_pass
        return other

    def end_after_read_pass(self, now):
        before = [(s["start"], s["end"]) for s in self.segments()]
        super().end_after_read_pass(now)
        self._by_pass |= {(s["start"], s["end"]) for s in self.segments()} - set(before)

    def last_end(self):
        return max((s["end"] for s in self.segments() if s["by"] == self.id
                    and (s["start"], s["end"]) not in self._by_pass), default=0)


class EndNotClampedToStart(Install):
    """6.2 with e = min(x, now)."""

    def _end_writes(self, run, now, x):
        e = min(x, now)
        writes = []
        if e != run["start"]:
            writes.append(("g" + self.rng.bytes(8).hex(), "seg",
                           {"task": run["task"], "by": self.id,
                            "start": run["start"], "end": e}))
        return writes + [("r" + self.id, "run", None)]


class EndNotClampedToNow(Install):
    """6.2 with e = max(run.start, x)."""

    def _end_writes(self, run, now, x):
        return super()._end_writes(run, max(now, x), x)


class StopKeepsRun(Install):
    """6.2: stopping writes the segment and leaves `run`."""

    def stop_timer(self):
        run = self.own_run()
        if run is not None:
            self._act(self.now(), self._end_writes(run, self.now(), self.now())[:-1])


class KeepsEmptySegments(Install):
    """6.2 writes the segment also when e = run.start."""

    def _end_writes(self, run, now, x):
        writes = super()._end_writes(run, now, x)
        if len(writes) == 1:
            writes.insert(0, ("g" + self.rng.bytes(8).hex(), "seg",
                              {"task": run["task"], "by": self.id,
                               "start": run["start"], "end": run["start"]}))
        return writes


class Rule3WithoutStamps(Install):
    """Rule 3 of 6.3 for any other run, whatever its stamp."""

    def _newer_run(self):
        runs = [(edit.stamp, write.value) for (item, field), (edit, write)
                in self.cache().items()
                if field == "run" and item != "r" + self.id and write.value is not None]
        return max(runs, key=lambda r: r[0])[1] if runs else None


class Rule1EndsAtNow(Install):
    """Rule 1 of 6.3 with x = now."""

    def end_after_read_pass(self, now):
        run = self.own_run()
        if run is not None and self._task_done(run["task"]) is not None:
            self.edit(now, self._end_writes(run, now, now))
        else:
            super().end_after_read_pass(now)


class Rule1ForAnyTick(Install):
    """Rule 1 of 6.3 for a tick that an un-tick has overruled."""

    def end_after_read_pass(self, now):
        run = self.own_run()
        ticks = [] if run is None else [
            w.value for e in self.edits for w in e.writes
            if (w.item, w.field) == (run["task"], "done") and w.value is not None]
        if ticks:
            self.edit(now, self._end_writes(run, now, max(ticks)))
        else:
            super().end_after_read_pass(now)


class Rule3BeforeRule1(Install):
    """The tests of 6.3 in the wrong order."""

    def end_after_read_pass(self, now):
        run = self.own_run()
        other = None if run is None else self._newer_run()
        if other is not None:
            self.edit(now, self._end_writes(run, now, other["start"]))
        else:
            super().end_after_read_pass(now)


class Rule3TakesSmallestStamp(Install):
    """Rule 3 of 6.3 with the newer run that has the smallest stamp."""

    def _newer_run(self):
        own = self.cache()["r" + self.id, "run"][0].stamp
        runs = [(edit.stamp, write.value) for (item, field), (edit, write)
                in self.cache().items()
                if field == "run" and write.value is not None and edit.stamp > own]
        return min(runs, key=lambda r: r[0])[1] if runs else None


class TickLeavesTimer(Install):
    """3.4 without the timer rule."""

    def _timer_rule(self, task, now):
        return []


class TickEndsAnyTimer(Install):
    """The timer rule of 3.4 for whatever task the timer is on."""

    def _timer_rule(self, task, now):
        run = self.own_run()
        return [] if run is None else self._end_writes(run, now, now)


class CorrectionAboveElapsed(Install):
    """6.5 "Save" takes any m."""

    def save_minutes(self, m):
        run = self.own_run()
        now = self.now()
        if self._question(run, now) and m is not None:
            self._act(now, self._end_writes(run, now, run["start"] + m * MINUTE))


class CorrectionEndsAtNow(Install):
    """6.5 "Save" ends the timer at now."""

    def save_minutes(self, m):
        run = self.own_run()
        now = self.now()
        if self._question(run, now) and m is not None and m <= self._elapsed(run, now):
            self._act(now, self._end_writes(run, now, now))


class QuestionNeverShown(Install):
    """6.5 without the question."""

    def _question(self, run, now):
        return False


class SwitchInTwoEdits(Install):
    """6.1: a switch that stops, then starts: two `run` writes."""

    def start_timer(self, task):
        run = self.own_run()
        if (run is not None and run["task"] != task and self._task_visible(task)
                and self._task_done(task) is None):
            self.stop_timer()
        super().start_timer(task)


class SwitchRunBeforeSegment(Install):
    """1.12 step 4: a switch that writes `run`, then the segment."""

    def _act(self, now, writes, creating=False):
        if len(writes) == 2 and writes[0][1] == "seg" and writes[1][2] is not None:
            writes = writes[::-1]
        return super()._act(now, writes, creating)


class NewRunStartsAtNow(Install):
    """6.1 with `start: now`."""

    def last_end(self):
        return 0


class StartsOnDoneTask(Install):
    """6.1 without "its `done` is null"."""

    def _task_done(self, task):
        return None


class MeasuredAddsOverlaps(Install):
    """6.4 as a sum of lengths."""

    def measured_minutes(self, task):
        return sum(s["end"] - s["start"] for s in self.segments()
                   if s["task"] == task) // MINUTE


@pytest.mark.parametrize("planted, config, caught_by", [
    (LastEndForgetsReadPass, "jumps_r", "T3 NoOverlap"),
    (LastEndForgetsReadPass, "jumps_d", "T3 NoOverlap"),
    (EndNotClampedToStart, "skew", "EndsAsRuled|LearnEndsAtWinner"),
    (EndNotClampedToNow, "skew_b", "EndsAsRuled|LearnEndsAtWinner"),
    (StopKeepsRun, "local", "6.2 stop"),
    (KeepsEmptySegments, "local", "EndsAsRuled"),
    (Rule3WithoutStamps, "skew", "no test of 6.3 holds"),
    (Rule1EndsAtNow, "skew", "LearnEndsAtWinner"),
    (Rule1ForAnyTick, "ticks", "LearnEndsOnlyIfDone"),
    (Rule3BeforeRule1, "order", "LearnEndsAtWinner"),
    (TickLeavesTimer, "local", "TickEndsOnlyOwn, timer rule of 3.4"),
    (TickEndsAnyTimer, "local", "TickEndsOnlyOwn"),
    (CorrectionAboveElapsed, "correct", "6.5 Save with m = "),
    (CorrectionEndsAtNow, "correct", "CorrectEndsAtM"),
    (QuestionNeverShown, "correct", "6.5: install 0 shows the question: False"),
    (SwitchInTwoEdits, "local", "6.1 switch"),
    (SwitchRunBeforeSegment, "local", "6.1 switch"),
    (NewRunStartsAtNow, "jumps", "T3 NoOverlap"),
    (NewRunStartsAtNow, "jumps_switch", "T3 NoOverlap"),
    (StartsOnDoneTask, "local", "start on a done task"),
    (MeasuredAddsOverlaps, "noskew", "6.4"),
])
def test_timer_driver_catches_planted_bugs(planted, config, caught_by):
    # covers: 6.1, 6.2, 6.3, 6.4, 6.5, T1, T2, T2b, T3
    with pytest.raises(Failed, match=caught_by):
        TimerDriver(planted, CONFIGS[config][0]).run()


@pytest.mark.slow
def test_timer_driver_catches_the_wrong_newer_run():
    # covers: 6.3
    # Not caught within the default bounds: it needs three installs, and
    # two newer runs arriving in one read pass.  The default run has this
    # rule in test_timer.py (test_rule_3_takes_the_run_with_the_greatest_stamp).
    with pytest.raises(Failed, match="rule 3 of 6.3"):
        TimerDriver(Rule3TakesSmallestStamp, SLOW["three"][0]).run()


# The plants above are caught where an action writes something other than
# the 6.2 table gives, before an invariant is looked at.  So that each
# invariant is seen to fail too, the states below are made by hand.

def by_hand(skews=(0,)):
    driver = TimerDriver(Install, Bounds(skews))
    world = driver._initial()
    return driver, world, driver.tasks[0]


def segment(driver, world, d, task, start, end):
    """Install d writes a segment, relative to its now, behind the driver's back."""
    impl = world.impls[d]
    now = impl.now()
    impl.edit(now, [("g%016x" % (len(impl.log) + d), "seg",
                     {"task": task, "by": impl.id, "start": now + start, "end": now + end})])
    driver._take(world, d)


def read_everything(driver, world):
    """Every install applies every line, with no read pass ending."""
    for d in range(driver.n):
        for e in range(driver.n):
            if d != e:
                for raw, _ in world.lines[e][world.pos[d][e]:]:
                    world.impls[d].apply_line(raw)
                world.pos[d][e] = len(world.lines[e])


def fails(driver, world, message):
    with pytest.raises(Failed, match=message):
        driver._check(world)


def test_each_invariant_can_fail():
    # covers: T1, T2, T2b, T3, T4, T4b, T5, T6, T7
    driver, world, task = by_hand()
    driver._check(world)

    driver, world, task = by_hand((0, 0))                   # T1
    driver._start(world, 0, task)
    driver._set_done(world, 1, task, True)
    read_everything(driver, world)
    fails(driver, world, "T1 RunningNotDone: install 0")

    driver, world, task = by_hand()                         # T2
    segment(driver, world, 0, task, -5, -5)
    fails(driver, world, "T2 SegsPositive")

    driver, world, task = by_hand()                         # T2b
    segment(driver, world, 0, task, -5, 1)
    fails(driver, world, "T2b SegsInPast")

    driver, world, task = by_hand()                         # T3
    segment(driver, world, 0, task, -10, -5)
    segment(driver, world, 0, task, -6, -2)
    fails(driver, world, "T3 NoOverlap: install 0 has segments")

    driver, world, task = by_hand()                         # T3, the running timer
    driver._start(world, 0, task)
    driver._tick(world)
    segment(driver, world, 0, task, -10, -5)
    fails(driver, world, "T3 NoOverlap: install 0 runs from")

    driver, world, task = by_hand()                         # T4b
    segment(driver, world, 0, task, -10, -5)
    fails(driver, world, "T4b PlainExact")
    world.plain[0, task] = False                            # T4
    fails(driver, world, "T4 Exact")
    world.lost[0, task] = 1
    world.truth[0, task] = 6
    world.real[task] = 6
    driver._check(world)

    driver, world, task = by_hand()                         # T5
    driver._start(world, 0, task)
    world.impls[0].stop_timer()
    driver._take(world, 0)
    fails(driver, world, "T5 RunPublished")

    driver, world, task = by_hand((0, 0))                   # T6
    driver._start(world, 0, task)
    driver._start(world, 1, task)
    driver._check(world)                                    # not yet read: allowed
    read_everything(driver, world)
    fails(driver, world, "T6 OneTimer")

    driver, world, task = by_hand((0, 0))                   # T7
    segment(driver, world, 0, task, -10, -5)
    segment(driver, world, 1, task, -8, -3)
    world.truth[0, task] = world.truth[1, task] = 5
    world.real[task] = 6
    fails(driver, world, "T7 NoDoubleCount: 7 measured, a timer ran 6")
    world.real[task] = 7
    driver._check(world)

    driver, world, task = by_hand()                         # a write outside an action
    world.impls[0].set_length(task, 5)
    fails(driver, world, "never writes outside its action")


def test_a_failure_names_the_actions_taken():
    # covers: T1
    with pytest.raises(Failed, match=r"after .*Start\(0,t\d\).* SetDone\(0,t\d,True\): "):
        TimerDriver(TickLeavesTimer, CONFIGS["local"][0]).run()
