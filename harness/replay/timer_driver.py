"""Bounded exhaustive driver for the timer (HARNESS.md layer 2, SPEC.md
section 6).

WaypointTimer.tla is not replayed: its stamps are a logical counter and it
delivers single values.  Instead this driver takes every sequence of an
implementation's own actions up to the given bounds and asserts after
every step, as code, what the model checks: the invariants T1-T7 and the
step properties LearnEndsOnlyIfDone, LearnEndsAtWinner, TickEndsOnlyOwn
and CorrectEndsAtM.

The implementation is made by `new_install(install_id, clock, rng)` with a
FakeClock and a FakeRandom.  The driver calls exactly these on it:

    clone()                     an independent copy
    clock                       the FakeClock it was given (the copy's own
                                after clone()); the driver calls jump_to()
    log                         the bytes of its own log
    create_task(text) -> id     set-up only
    set_length(task, minutes)   set-up only
    apply_line(line)            apply one line of another install's log
    after_read_pass(now)        the last step of a read pass (6.3)
    start_timer(task)           6.1 (start and switch)
    stop_timer()                6.2
    tick(task), untick(task)    3.4
    save_minutes(m)             6.5 "Save"; m is an integer or None
    question_shown() -> bool    6.5
    own_run()                   this install's run (2.4): None or
                                {"task": id, "start": time}
    value(task, "done")         the effective `done` of a task
    measured_minutes(task)      6.4

The actions, named as in the model: Tick (true time goes on by one unit;
every clock with it), Jump (one clock is set ahead by 0, 1 or 2 units),
Start, Switch, Stop, SetDone (tick and un-tick), Correct (with each
allowed m, and one that must be refused), Deliver (the next line of one
install's log reaches another install, followed by that install's
`after_read_pass`) and Pass (every waiting line reaches an install in one
read pass; this is the only way two of the tests of 6.3 can hold at
once).  One unit is `tick` minutes, one minute unless the bounds say
otherwise, so every segment is a whole number of minutes long.  A
correction goes through "Save", which exists only while the question of
6.5 shows; that needs at least 31 elapsed minutes, so the bounds that try
corrections make one unit 31 minutes and the tasks 1 minute long.

What the driver knows it keeps itself, from the actions it performed: for
each install the timer that really runs (task and the time it started),
how long each timer ran in true time (`truth`), what each end took off
(`lost`), whether a timer was only ever ended by stopping or ticking
(`plain`), and the true time some timer ran on each task (`real`).  Every
end is checked the moment it happens against the reason the driver has
for it and the wanted end `x` of the 6.2 table.  Stamps and values written
by other installs are read from the lines of the logs, with the reference
parser and merge, never from the implementation's own answers.

With clocks that jump the start of a new run is `max(now, E)` (6.1), not
"now", and the model claims no amounts of time; there the driver takes
the start the implementation wrote and holds it to T3.

Two states are the same when the installs hold the same logs, have read
equally far into each other's logs, show the same clocks, and the
driver's books agree.  (Everything else an implementation keeps, such as
the position of its random generator, follows from its own log.)
"""
# covers: 1.12, 3.4, 6.1, 6.2, 6.3, 6.4, 6.5, T1, T2, T2b, T3, T4, T4b, T5, T6, T7

import hashlib

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference import items
from harness.reference.line import equal, parse_line
from harness.reference.merge import fold

MINUTE = 60_000
BASE = 1_800_000_000_000        # true time 0, in milliseconds
ANY = object()                  # in a wanted write: the id of a new segment


def install_id(d):
    return "%016x" % (0xa1 + d)


class Failed(AssertionError):
    """A property does not hold.  The message names it and the actions taken."""


class Bounds:
    """The size of one enumeration, as the constants of a model config.

    skews       one entry per install: how many units its clock is ahead
    tasks       number of tasks
    max_t       true time runs from 0 to max_t units
    max_starts  starts and switches per install
    max_done    ticks and un-ticks in all
    jumps       the installs whose clocks may jump
    max_jumps   jumps in all (None: any number)
    tick        minutes in one unit
    length      `len` of every task, which decides the threshold of 6.5
    correct     None: no corrections; "all": every m from 0 to the elapsed
                minutes; "edges": 0, 1, whole units, and the last two
    passes      also take whole read passes
    limits      {install: (starts, lines)}: this install makes at most so
                many starts and its log gets at most so many lines after
                set-up (as BoundR and BoundD of the model)
    """

    def __init__(self, skews, tasks=1, max_t=1, max_starts=1, max_done=0,
                 jumps=(), max_jumps=None, tick=1, length=0, correct=None,
                 passes=False, limits=None):
        self.skews = tuple(skews)
        self.tasks = tasks
        self.max_t = max_t
        self.max_starts = max_starts
        self.max_done = max_done
        self.jumps = tuple(jumps)
        self.max_jumps = max_jumps
        self.tick = tick
        self.length = length
        self.correct = correct
        self.passes = passes
        self.limits = limits or {}


class World:
    """One state: the installs and the driver's own books."""

    def copy(self):
        other = World()
        other.impls = [impl.clone() for impl in self.impls]
        other.now = self.now
        other.skew = list(self.skew)
        other.lines = [list(one) for one in self.lines]
        other.size = list(self.size)
        other.pos = [list(row) for row in self.pos]
        other.timer = list(self.timer)
        other.truth = dict(self.truth)
        other.lost = dict(self.lost)
        other.plain = dict(self.plain)
        other.real = dict(self.real)
        other.starts = list(self.starts)
        other.dones = self.dones
        other.jumped = self.jumped
        other.path = self.path
        return other


def _union(intervals):
    """The total length of the union of [start, end) intervals."""
    total, reached = 0, None
    for start, end in sorted(intervals):
        if reached is None or start >= reached:
            total += end - start
            reached = end
        elif end > reached:
            total += end - reached
            reached = end
    return total


class TimerDriver:
    def __init__(self, new_install, bounds):
        self.new_install = new_install
        self.bounds = bounds
        self.unit = bounds.tick * MINUTE
        self.n = len(bounds.skews)
        self.ids = [install_id(d) for d in range(self.n)]
        self.equal_clocks = not bounds.jumps and len(set(bounds.skews)) == 1
        length = bounds.length
        self.threshold = max(2 * length, length + 30) if length > 0 else 120

    # ---- the driver's view of a state ------------------------------------

    def _wall(self, world, d):
        return BASE + (world.now + world.skew[d]) * self.unit

    def _set_clocks(self, world):
        for d in range(self.n):
            world.impls[d].clock.jump_to(self._wall(world, d))

    def _take(self, world, d):
        """The lines install d has added to its log since last asked."""
        log = bytes(world.impls[d].log)
        if len(log) < world.size[d]:
            raise Failed("1.12: install %d changed bytes already in its log" % d)
        fresh = log[world.size[d]:]
        if fresh and not fresh.endswith(b"\n"):
            raise Failed("1.12: install %d left half a line in its log" % d)
        out = []
        for raw in fresh.splitlines(keepends=True):
            out.append((raw, parse_line(raw)))
        world.lines[d] += out
        world.size[d] = len(log)
        return [edit for _, edit in out]

    def _known(self, world, d):
        """The cache the lines install d has applied give (1.5)."""
        edits = [edit for _, edit in world.lines[d]]
        for e in range(self.n):
            if e != d:
                edits += [edit for _, edit in world.lines[e][:world.pos[d][e]]]
        return fold(edits)

    @staticmethod
    def _done(cache, task):
        found = cache.get((task, "done"))
        return None if found is None else found[1].value

    def _segments(self, world, d):
        """The `seg` values install d has written."""
        out = []
        for _, edit in world.lines[d]:
            for w in edit.writes:
                if items.kind_of(w.item) == "g" and w.field == "seg":
                    out.append(w.value)
        return out

    def _synced(self, world):
        return all(world.pos[d][e] == len(world.lines[e])
                   for d in range(self.n) for e in range(self.n) if d != e)

    def _elapsed(self, world, d):
        return max(0, (self._wall(world, d) - world.timer[d][1]) // MINUTE)

    def _question(self, world, d):
        return world.timer[d] is not None and self._elapsed(world, d) >= self.threshold

    def _key(self, world):
        books = (world.now, world.skew, [bytes(i.log) for i in world.impls],
                 world.pos, world.timer, sorted(world.truth.items()),
                 sorted(world.lost.items()), sorted(world.plain.items()),
                 sorted(world.real.items()), world.starts, world.dones,
                 world.jumped)
        return hashlib.blake2b(repr(books).encode("utf-8"), digest_size=16).digest()

    # ---- what one action must write --------------------------------------

    def _wrote(self, world, d, want, rule):
        """Install d's action must have added exactly the writes `want` as
        one edit, in this order (1.12), or nothing when `want` is empty."""
        edits = self._take(world, d)
        if not want:
            if edits:
                raise Failed("%s: install %d wrote %r, it should write nothing"
                             % (rule, d, [(w.item, w.field, w.value)
                                          for e in edits for w in e.writes]))
            return
        got = [(w.item, w.field, w.value) for e in edits for w in e.writes]
        same = len(edits) == 1 and len(got) == len(want)
        for have, wanted in zip(got, want):
            item_ok = (items.kind_of(have[0]) == "g" if wanted[0] is ANY
                       else have[0] == wanted[0])
            same = same and item_ok and have[1] == wanted[1] and equal(have[2], wanted[2])
        if not same:
            raise Failed("%s: install %d wrote %d edit(s) %r, it should write one edit %r"
                         % (rule, d, len(edits), got,
                            [("<new segment>" if w[0] is ANY else w[0], w[1], w[2])
                             for w in want]))

    def _end(self, world, d, why, x):
        """Install d's timer ends now for the reason `why` with wanted end
        `x`.  Returns the writes 6.2 gives it and keeps the books.

        This is EndsAsRuled (T2b): the end is `x` brought into
        [start, now on d's clock]; a segment is written only when it has a
        positive length (T2)."""
        task, s = world.timer[d]
        cap = self._wall(world, d)
        e = max(s, min(x, cap))
        writes = []
        if e > s:
            writes.append((ANY, "seg", {"task": task, "by": self.ids[d],
                                        "start": s, "end": e}))
        writes.append(("r" + self.ids[d], "run", None))
        world.lost[d, task] += max(0, cap - e)
        world.plain[d, task] = world.plain[d, task] and why in ("stop", "switch")
        world.timer[d] = None
        return writes

    def _begin(self, world, d, task):
        """Install d started a timer on `task`: note when it really started."""
        run = world.impls[d].own_run()
        if not self.bounds.jumps:
            start = self._wall(world, d)
        elif isinstance(run, dict) and isinstance(run.get("start"), int):
            start = run["start"]        # held to T3 by _check
        else:
            raise Failed("T5 RunPublished: install %d started a timer and its run is %r"
                         % (d, run))
        world.timer[d] = (task, start)
        world.starts[d] += 1
        return ("r" + self.ids[d], "run", {"task": task, "start": start})

    # ---- the actions ------------------------------------------------------

    def _tick(self, world):
        world.now += 1
        for d in range(self.n):
            if world.timer[d] is not None:
                world.truth[d, world.timer[d][0]] += self.unit
        for task in self.tasks:
            if any(t is not None and t[0] == task for t in world.timer):
                world.real[task] += self.unit
        self._set_clocks(world)

    def _jump(self, world, d, k):
        world.skew[d] = k
        if self.bounds.max_jumps is not None:    # counted only when bounded
            world.jumped += 1
        self._set_clocks(world)

    def _start(self, world, d, task):
        world.impls[d].start_timer(task)
        self._wrote(world, d, [self._begin(world, d, task)], "6.1 start")

    def _switch(self, world, d, task):
        world.impls[d].start_timer(task)
        ended = self._end(world, d, "switch", self._wall(world, d))[:-1]
        self._wrote(world, d, ended + [self._begin(world, d, task)],
                    "6.1 switch (T2b EndsAsRuled, 1.12 step 4)")

    def _stop(self, world, d):
        world.impls[d].stop_timer()
        self._wrote(world, d, self._end(world, d, "stop", self._wall(world, d)),
                    "6.2 stop (T2b EndsAsRuled)")

    def _set_done(self, world, d, task, v):
        wall = self._wall(world, d)
        if not v:
            world.impls[d].untick(task)
            self._wrote(world, d, [(task, "done", None)], "TickEndsOnlyOwn (un-tick)")
        else:
            world.impls[d].tick(task)
            want = [(task, "done", wall)]
            if world.timer[d] is not None and world.timer[d][0] == task:
                want += self._end(world, d, "stop", wall)
            self._wrote(world, d, want, "TickEndsOnlyOwn, timer rule of 3.4 (T2b EndsAsRuled)")
        world.dones += 1

    def _correct(self, world, d, m):
        x = world.timer[d][1] + m * MINUTE
        world.impls[d].save_minutes(m)
        self._wrote(world, d, self._end(world, d, "correct", x),
                    "CorrectEndsAtM (T2b), m = %d" % m)

    def _deliver(self, world, d, counts):
        """`counts[e]` more lines of e's log reach install d, then the last
        step of its read pass."""
        impl = world.impls[d]
        for e in sorted(counts):
            for raw, _ in world.lines[e][world.pos[d][e]:world.pos[d][e] + counts[e]]:
                impl.apply_line(raw)
            world.pos[d][e] += counts[e]
        impl.after_read_pass(impl.clock.now())
        if world.timer[d] is None:
            self._wrote(world, d, [], "6.3 (no timer runs)")
            return
        # Which test of 6.3 holds, from the lines d has now applied.
        task = world.timer[d][0]
        cache = self._known(world, d)
        done = self._done(cache, task)
        own = cache["r" + self.ids[d], "run"][0].stamp
        newer = []
        for e in range(self.n):
            found = cache.get(("r" + self.ids[e], "run"))
            if e != d and found is not None and found[1].value is not None \
                    and found[0].stamp > own:
                newer.append((found[0].stamp, found[1].value["start"]))
        if done is not None:
            # LearnEndsAtWinner: x is the winning done-value d now holds.
            want = self._end(world, d, "done", done)
            rule = "rule 1 of 6.3, T1 RunningNotDone, LearnEndsAtWinner (T2b)"
        elif newer:
            want = self._end(world, d, "newer", max(newer)[1])
            rule = "rule 3 of 6.3, T6 OneTimer, T2b EndsAsRuled (newer run)"
        else:
            # LearnEndsOnlyIfDone, and T2b: rule 3 only for a greater stamp.
            want = []
            rule = "LearnEndsOnlyIfDone / T2b: no test of 6.3 holds"
        self._wrote(world, d, want, rule)

    def _may_write(self, world, d, starting=False):
        limit = self.bounds.limits.get(d)
        if limit is None:
            return True
        if starting and world.starts[d] >= limit[0]:
            return False
        return len(world.lines[d]) - self.setup_lines[d] < limit[1]

    def _actions(self, world):
        """Every action enabled in this state: [(label, function of a copy)]."""
        b = self.bounds
        out = []
        if world.now < b.max_t:
            out.append(("Tick", self._tick))
        for d in range(self.n):
            if d in b.jumps and (b.max_jumps is None or world.jumped < b.max_jumps):
                for k in range(3):
                    if k != world.skew[d]:
                        out.append(("Jump(%d,%d)" % (d, k),
                                    lambda w, d=d, k=k: self._jump(w, d, k)))
            cache = self._known(world, d)
            timer = world.timer[d]
            if timer is not None and self._may_write(world, d):
                out.append(("Stop(%d)" % d, lambda w, d=d: self._stop(w, d)))
            for t, task in enumerate(self.tasks):
                done = self._done(cache, task) is not None
                if (not done and world.starts[d] < b.max_starts
                        and self._may_write(world, d, starting=True)
                        and (timer is None or timer[0] != task)):
                    name = "Start" if timer is None else "Switch"
                    act = self._start if timer is None else self._switch
                    out.append(("%s(%d,t%d)" % (name, d, t),
                                lambda w, d=d, task=task, act=act: act(w, d, task)))
                if world.dones < b.max_done and self._may_write(world, d):
                    out.append(("SetDone(%d,t%d,%s)" % (d, t, not done),
                                lambda w, d=d, task=task, v=not done:
                                self._set_done(w, d, task, v)))
            if b.correct and self._question(world, d) and self._may_write(world, d):
                for m in self._minutes(world, d):
                    out.append(("Correct(%d,%d)" % (d, m),
                                lambda w, d=d, m=m: self._correct(w, d, m)))
            waiting = {e: len(world.lines[e]) - world.pos[d][e]
                       for e in range(self.n) if e != d}
            for e, count in sorted(waiting.items()):
                if count > 0:
                    out.append(("Deliver(%d,%d)" % (d, e),
                                lambda w, d=d, e=e: self._deliver(w, d, {e: 1})))
            if b.passes and sum(waiting.values()) > 1:
                out.append(("Pass(%d)" % d,
                            lambda w, d=d, waiting=waiting: self._deliver(w, d, waiting)))
        return out

    def _minutes(self, world, d):
        """The m a correction is tried with."""
        elapsed = self._elapsed(world, d)
        if self.bounds.correct == "all":
            return list(range(elapsed + 1))
        some = {0, 1, elapsed - 1, elapsed} | set(range(0, elapsed + 1, self.bounds.tick))
        return sorted(m for m in some if 0 <= m <= elapsed)

    def _nothing(self, world, d, call, rule):
        """`call` on a copy of install d must write nothing.  Returns the copy."""
        probe = world.impls[d].clone()
        call(probe)
        if bytes(probe.log) != bytes(world.impls[d].log):
            raise Failed("%s: install %d wrote %r, it should write nothing"
                         % (rule, d, bytes(probe.log)[world.size[d]:]))
        return probe

    def _refusals(self, world):
        """Actions that must do nothing, each tried on a copy."""
        for d in range(self.n):
            cache = self._known(world, d)
            timer = world.timer[d]
            for task in self.tasks:
                if self._done(cache, task) is not None or (timer and timer[0] == task):
                    self._nothing(world, d, lambda impl, task=task: impl.start_timer(task),
                                  "6.1: start on a done task or on the task being "
                                  "timed (T1 RunningNotDone)")
            if timer is None:
                self._nothing(world, d, lambda impl: impl.stop_timer(),
                              "6.2: stop without a timer")
                self._nothing(world, d, lambda impl: impl.save_minutes(0),
                              "6.5: Save without a timer")
            elif not self._question(world, d):
                self._nothing(world, d, lambda impl: impl.save_minutes(0),
                              "6.5: Save while the question is not shown")
            else:
                elapsed = self._elapsed(world, d)
                for m in (elapsed + 1, None):
                    probe = self._nothing(
                        world, d, lambda impl, m=m: impl.save_minutes(m),
                        "6.5 Save with m = %r, elapsed %d (T2b: a correction is "
                        "between start and now)" % (m, elapsed))
                    if not probe.question_shown():
                        raise Failed("6.5: the question went away after a refused Save")

    # ---- the invariants ---------------------------------------------------

    def _check(self, world):
        b = self.bounds
        running = 0
        for d in range(self.n):
            impl = world.impls[d]
            # No install wrote anything the action did not account for.
            self._wrote(world, d, [], "an install never writes outside its action")
            cache = self._known(world, d)
            timer = world.timer[d]
            run = impl.own_run()
            wall = self._wall(world, d)

            # T5 RunPublished: the run entry matches the real timer, and
            # the last run value in the own log.
            last = None
            for _, edit in world.lines[d]:
                for w in edit.writes:
                    if (w.item, w.field) == ("r" + self.ids[d], "run"):
                        last = w.value
            want = None if timer is None else {"task": timer[0], "start": timer[1]}
            if not equal(run, want) or not equal(last, want):
                raise Failed("T5 RunPublished: install %d really times %r, its run is %r, "
                             "the last run in its log %r" % (d, want, run, last))
            running += timer is not None

            # T1 RunningNotDone, with `done` as the lines d has read give it.
            for task in self.tasks:
                done = self._done(cache, task)
                if not equal(impl.value(task, "done"), done):
                    raise Failed("3.4: install %d has done = %r, its lines give %r"
                                 % (d, impl.value(task, "done"), done))
                if done is not None and timer is not None and timer[0] == task:
                    raise Failed("T1 RunningNotDone: install %d times a task it knows "
                                 "to be done" % d)

            segs = self._segments(world, d)
            for seg in segs:
                # T2 SegsPositive.
                if not items.allowed("g" + "0" * 16, "seg", seg) or seg["by"] != self.ids[d]:
                    raise Failed("T2 SegsPositive: install %d wrote the segment %r" % (d, seg))
                # T2b SegsInPast.
                if not b.jumps and seg["end"] > wall:
                    raise Failed("T2b SegsInPast: segment %r of install %d ends after "
                                 "its now %d" % (seg, d, wall))
            # T3 NoOverlap.
            spans = sorted((seg["start"], seg["end"]) for seg in segs)
            for one, two in zip(spans, spans[1:]):
                if one[1] > two[0]:
                    raise Failed("T3 NoOverlap: install %d has segments %r and %r"
                                 % (d, one, two))
            if timer is not None and spans and max(e for _, e in spans) > timer[1]:
                raise Failed("T3 NoOverlap: install %d runs from %d, before the end of "
                             "its segment %r" % (d, timer[1], max(spans, key=lambda s: s[1])))

            if not b.jumps:
                for task in self.tasks:
                    if timer is not None and timer[0] == task:
                        continue
                    rec = sum(seg["end"] - seg["start"] for seg in segs
                              if seg["task"] == task)
                    # T4b PlainExact.
                    if world.plain[d, task] and rec != world.truth[d, task]:
                        raise Failed("T4b PlainExact: install %d recorded %d, its timer "
                                     "ran %d" % (d, rec, world.truth[d, task]))
                    # T4 Exact.
                    if rec + world.lost[d, task] != world.truth[d, task]:
                        raise Failed("T4 Exact: install %d recorded %d, %d was taken off, "
                                     "its timer ran %d" % (d, rec, world.lost[d, task],
                                                           world.truth[d, task]))

            # 6.4: measured minutes, from the segments d has read.
            for task in self.tasks:
                known = [(v["start"], v["end"]) for (item, field), (_, w) in cache.items()
                         if items.kind_of(item) == "g" and field == "seg"
                         for v in [w.value] if v["task"] == task]
                if impl.measured_minutes(task) != _union(known) // MINUTE:
                    raise Failed("6.4: install %d measures %d minutes, its segments %r"
                                 % (d, impl.measured_minutes(task), sorted(known)))

            # 6.5: when the question shows.
            if b.correct and impl.question_shown() != self._question(world, d):
                raise Failed("6.5: install %d shows the question: %r"
                             % (d, impl.question_shown()))

        # T6 OneTimer.
        if running > 1 and self._synced(world):
            raise Failed("T6 OneTimer: %d timers run and every install has read "
                         "every line" % running)

        # T7 NoDoubleCount.
        if self.equal_clocks:
            for task in self.tasks:
                measured = _union((seg["start"], seg["end"]) for d in range(self.n)
                                  for seg in self._segments(world, d)
                                  if seg["task"] == task)
                if measured > world.real[task]:
                    raise Failed("T7 NoDoubleCount: %d measured, a timer ran %d"
                                 % (measured, world.real[task]))

    # ---- the enumeration --------------------------------------------------

    def _initial(self):
        b = self.bounds
        world = World()
        world.impls = [self.new_install(self.ids[d], FakeClock(now_ms=BASE - self.unit),
                                        FakeRandom(d + 1)) for d in range(self.n)]
        world.now = 0
        world.skew = list(b.skews)
        world.lines = [[] for _ in range(self.n)]
        world.size = [0] * self.n
        world.pos = [[0] * self.n for _ in range(self.n)]
        world.path = None
        # Install 0 makes the tasks before time 0; every install reads them.
        first = world.impls[0]
        self.tasks = [first.create_task("task %d" % t) for t in range(b.tasks)]
        if b.length:
            for task in self.tasks:
                first.set_length(task, b.length)
        self._take(world, 0)
        for d in range(1, self.n):
            for raw, _ in world.lines[0]:
                world.impls[d].apply_line(raw)
            world.pos[d][0] = len(world.lines[0])
            world.impls[d].after_read_pass(world.impls[d].clock.now())
        self.setup_lines = [len(one) for one in world.lines]
        pairs = [(d, task) for d in range(self.n) for task in self.tasks]
        world.timer = [None] * self.n
        world.truth = {pair: 0 for pair in pairs}
        world.lost = {pair: 0 for pair in pairs}
        world.plain = {pair: True for pair in pairs}
        world.real = {task: 0 for task in self.tasks}
        world.starts = [0] * self.n
        world.dones = 0
        world.jumped = 0
        self._set_clocks(world)
        return world

    @staticmethod
    def _path(world):
        labels = []
        node = world.path
        while node is not None:
            labels.append(node[1])
            node = node[0]
        return " ".join(reversed(labels)) or "(the first state)"

    def run(self):
        """Take every sequence of actions.  Returns (states, steps).
        Raises Failed at the first property that does not hold."""
        first = self._initial()
        try:
            self._check(first)
        except Failed as e:
            raise Failed("in the first state: %s" % e) from e
        seen = {self._key(first)}
        stack = [first]
        steps = 0
        while stack:
            world = stack.pop()
            try:
                self._refusals(world)
                actions = self._actions(world)
            except Failed as e:
                raise Failed("after %s: %s" % (self._path(world), e)) from e
            for label, act in actions:
                after = world.copy()
                after.path = (world.path, label)
                try:
                    act(after)
                    self._check(after)
                except Failed as e:
                    raise Failed("after %s: %s" % (self._path(after), e)) from e
                steps += 1
                key = self._key(after)
                if key not in seen:
                    seen.add(key)
                    stack.append(after)
        return len(seen), steps
