"""Several installs syncing through their folders, with the faults of
HARNESS.md layer 4, on the reference.  After every step guarantee S1 is
asserted as code: an install's cache equals `fold` over the valid lines it
has read since its cache was last empty.

What an install has read is worked out here, from outside the app: the
complete valid lines that were in its folder when one of its read passes
ran to the end, and the lines of its own edits; all forgotten when a new
cache appears in its private storage.

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import itertools
import random
import re

import pytest

from harness.fakes.interfaces import Died
from harness.reference.line import crc32, write_line
from harness.reference.merge import fold
from harness.reference.storage import NO_LOCAL_DATA, App
from harness.tests.storage_kit import (
    ID, OTHER, TASK, THIRD, Device, folded, shown, valid_lines, watched)

LOG = re.compile(r"[0-9a-f]{16}.*\.log", re.DOTALL)


class World:
    """Some devices and, for each, what S1 says its cache must hold."""

    def __init__(self, new_app, ids):
        self.devices = [Device(watched(new_app), install_id=i, seed=n)
                        for n, i in enumerate(ids)]
        self.read = [{} for _ in ids]       # raw line -> edit, per device
        self.cache = [None for _ in ids]    # the cache object last seen
        self.passes = [0 for _ in ids]
        self.parsed = {}
        for n, d in enumerate(self.devices):
            d.start()
            self.passes[n] = 0
            self.check(n)

    def name_at(self, source, dest):
        """The name the sync tool gives device `source`'s log in the folder
        of `dest`: a conflict copy when the plain name is taken."""
        ids = [d.app.id for d in self.devices]
        first = ids.index(ids[source])
        if ids[dest] == ids[source] or first != source:
            return "%s.sync-conflict-%d.log" % (ids[source], source)
        return ids[source] + ".log"

    def _valid(self, data):
        out = {}
        for raw in bytes(data).split(b"\n")[:-1]:
            if raw not in self.parsed:
                self.parsed[raw] = valid_lines(raw + b"\n")
            for edit in self.parsed[raw]:
                out[raw] = edit
        return out

    def wrote(self, n, stamp, kept):
        """Device n made this edit (outcome "written")."""
        self.read[n].update(self._valid(write_line(stamp[0], stamp[1], stamp[2], kept)))

    def start(self, n):
        """Start device n's app again, as after its process ended."""
        self.devices[n].start()
        self.passes[n] = 0

    def check(self, n):
        """Call after every step.  Brings what device n has read up to
        date, then asserts S1 and S2."""
        d = self.devices[n]
        if d.app.exit == NO_LOCAL_DATA:
            # 1.9: a cache error while the cache was deleted or created,
            # or in the read pass that rebuilds it (the first one after
            # the cache was deleted or found missing, whenever it runs).
            # The user starts the app again.
            assert d.private.cache is None or d.app._rebuilding
            self.start(n)
            if d.app.exit == NO_LOCAL_DATA:
                # A planned failure was still waiting and met the making
                # of the cache at that start.
                assert d.private.cache is None and d.private.fail_cache == 0
                self.start(n)
        app = d.app
        assert app.exit is None
        if d.private.cache is not None and d.private.cache is not self.cache[n]:
            self.cache[n] = d.private.cache     # a cache built from empty
            self.read[n] = {}
        if len(app.passes()) > self.passes[n]:  # a read pass ran to its end
            self.passes[n] = len(app.passes())
            for name, data in d.folder.files.items():
                if LOG.fullmatch(name) and name not in d.folder.unreadable:
                    self.read[n].update(self._valid(data))
        edits = list(self.read[n].values())
        assert shown(app) == folded(edits), "S1, device %d" % n
        newest = max(((e.l, e.c) for e in edits), default=(0, 0))
        assert app.newest_lc() >= newest, "S2, device %d" % n

    def check_all(self):
        for n in range(len(self.devices)):
            self.check(n)

    def deliver_everything(self):
        """Edits have stopped: heal every fault, let every install read
        every line, and assert S4."""
        for d in self.devices:
            d.folder.available, d.folder.read_only = True, False
            d.folder.unreadable.clear()
            d.private.fail_cache = 0
        for source, s in enumerate(self.devices):
            for dest, d in enumerate(self.devices):
                if source != dest:
                    d.folder.deliver(self.name_at(source, dest), s.own())
        everything = {}
        for n, d in enumerate(self.devices):
            d.app.thirty_seconds_passed()
            if d.app.unavailable:
                # 1.10: an attempt that finds the cache unusable ends, and
                # the mode stays; the read pass of the next one rebuilds it.
                assert d.app._fresh
                d.app.thirty_seconds_passed()
            self.check(n)
            assert not d.app.unavailable
            everything.update(self._valid(d.own()))
        for n, d in enumerate(self.devices):
            assert shown(d.app) == folded(list(everything.values())), "S4, device %d" % n


def edit(world, n, writes):
    """An edit on device n, noted for S1; S3 is asserted when it is claimed."""
    app = world.devices[n].app
    outcome, stamp, kept = app.edit(app.now(), writes)
    if outcome == "written":
        world.wrote(n, stamp, kept)
        ids = [d.app.id for d in world.devices]
        if ids.count(app.id) == 1:              # S3: not between shared ids
            for item, field, value in kept:
                assert app.entry(item, field) == stamp, "S3, device %d" % n
                assert app.cache()[item, field][1].value == value, "S3, device %d" % n
    world.check(n)
    return outcome


# ---- two installs, every order ---------------------------------------------

def test_two_installs_sync_prefixes_in_any_order(new_app=App):
    # covers: 1.5, 1.7, S1, S2, S3, S4
    def deliveries(world):
        a, b = world.devices
        whole_a, whole_b = a.own(), b.own()
        first_a = whole_a.index(b"\n") + 1
        first_b = whole_b.index(b"\n") + 1
        return [(0, whole_b[:first_b]),             # one line
                (0, whole_b[:first_b + 30]),        # and a part of the next
                (0, whole_b),
                (0, whole_b[:first_b]),             # late, and twice
                (1, whole_a[:first_a - 1]),         # all but the newline
                (1, whole_a)]

    for order in itertools.permutations(range(6)):
        world = World(new_app, [ID, OTHER])
        a, b = world.devices
        b.clock.advance(500)                        # the clocks disagree
        for step in range(3):
            assert edit(world, 0, [(TASK, "len", 10 + step), (TASK, "prio", step)]) == "written"
            assert edit(world, 1, [(TASK, "len", 20 + step)]) == "written"
            a.clock.advance(300)
            b.clock.advance(100)
        steps = deliveries(world)
        for i in order:
            dest, data = steps[i]
            world.devices[dest].folder.deliver(world.name_at(1 - dest, dest), data)
            world.devices[dest].app.read_pass()
            world.check_all()
        assert shown(a.app) == shown(b.app)
        assert (a.app.value(TASK, "len"), a.app.value(TASK, "prio")) == (22, 2)
        world.deliver_everything()


def test_conflict_copies_of_the_own_log(new_app=App):
    # covers: 1.1, 1.5, 1.7, S1, S4
    # Two devices with one install id, and a third install.
    world = World(new_app, [ID, ID, OTHER])
    one, two, other = world.devices
    assert one.app.id == two.app.id == ID
    assert edit(world, 0, [(TASK, "len", 10)]) == "written"
    assert edit(world, 1, [(TASK, "len", 20)]) == "written"     # the same stamp
    assert one.own() != two.own() and one.own()[9:40] == two.own()[9:40]
    assert edit(world, 1, [(TASK, "prio", 2)]) == "written"
    assert edit(world, 2, [(TASK, "title", "x")]) == "written"
    # The sync tool keeps the other device's version as a conflict copy.
    one.folder.deliver(world.name_at(1, 0), two.own())
    one.app.read_pass()
    world.check_all()
    assert (one.app.value(TASK, "len"), one.app.value(TASK, "prio")) == (20, 2)
    # A copy made by 3.10 is an own-id log too.
    two.folder.deliver(ID + ".from-1800000000000-0.log", one.own())
    two.app.read_pass()
    world.check_all()
    assert shown(one.app) == shown(two.app)
    assert edit(world, 0, [(TASK, "len", 30)]) == "written"
    world.deliver_everything()
    assert other.app.value(TASK, "len") == 30 and other.app.value(TASK, "title") == "x"


# ---- seeded runs with faults -----------------------------------------------

FIELDS = (("len", (0, 15, 30, 45)), ("prio", (0, 1, 2, 3)), ("title", ("a", "b", "c")),
          ("kept", (0, 5)))


def run(new_app, seed, rough, steps=120):
    """One seeded run.  A gentle run has only faults that destroy no line,
    so it ends with S4; a rough run also damages, removes, shrinks and
    replaces logs."""
    rng = random.Random(seed)
    world = World(new_app, [ID, OTHER, ID if seed % 2 else THIRD])
    count = len(world.devices)
    for d in world.devices:
        d.clock.jump_to(d.clock.now() + rng.choice((0, 0, 7_000, 3_600_000)))

    def some_copy(d):
        """The name of a log in d's folder that is not an own-id log."""
        names = sorted(n for n in d.folder.files
                       if LOG.fullmatch(n) and not n.startswith(d.app.id))
        return rng.choice(names) if names else None

    for _ in range(steps):
        n = rng.randrange(count)
        d = world.devices[n]
        app = d.app
        op = rng.choice(GENTLE + ROUGH if rough else GENTLE)
        if op == "edit":
            writes = [(TASK, field, rng.choice(values))
                      for field, values in rng.sample(FIELDS, rng.choice((1, 1, 2)))]
            edit(world, n, writes)
        elif op == "sync":
            source = rng.choice([s for s in range(count) if s != n])
            data = world.devices[source].own()
            cut = rng.choice((len(data), len(data), rng.randrange(len(data) + 1)))
            d.folder.deliver(world.name_at(source, n), data[:cut])
        elif op == "read pass":
            app.read_pass()
        elif op == "30 seconds":
            app.thirty_seconds_passed()
        elif op == "clock":
            d.clock.jump_to(max(0, d.clock.now() + rng.choice((1, 50, 60_000, -30_000))))
        elif op == "restart":
            world.start(n)
        elif op == "delete cache":
            d.private.delete_cache()
        elif op == "cache transaction fails":
            d.private.fail_cache = 1
        elif op == "folder away":
            d.folder.available = not d.folder.available
        elif op == "read-only":
            d.folder.read_only = not d.folder.read_only
        elif op == "heal":
            d.folder.available, d.folder.read_only = True, False
            d.folder.unreadable.clear()
        elif op == "unreadable":
            name = some_copy(d)
            if name in d.folder.unreadable:
                d.folder.unreadable.discard(name)
            elif name is not None:
                d.folder.unreadable.add(name)
        elif op == "die in an edit":
            if rng.random() < 0.5:
                d.folder.die_in_append = rng.choice((0, 10, 60, -1))
            else:
                d.folder.die_after_flush = True
            try:
                edit(world, n, [(TASK, "len", rng.randrange(100, 200))])
            except Died:
                pass
            d.folder.die_in_append, d.folder.die_after_flush = None, False
            world.start(n)
            world.check(n)
            # 1.8: the repair and the read pass of the start come before
            # the user can make another edit, so the own log is caught up.
            assert edit(world, n, [(TASK, "len", rng.randrange(200, 300))]) != "behind"
        elif op == "damage":
            names = sorted(name for name in d.folder.files if d.folder.files[name])
            if names:
                name = rng.choice(names)
                d.folder.damage(name, rng.randrange(len(d.folder.files[name])), rng.randrange(256))
        elif op == "remove":
            names = sorted(d.folder.files)
            if names:
                d.folder.remove(rng.choice(names))
        elif op == "replace":
            source = world.devices[rng.randrange(count)]
            names = sorted(d.folder.files)
            if names:
                d.folder.deliver(rng.choice(names), source.own())
        elif op == "own log shrinks":
            d.folder.deliver(app.own, d.own()[:rng.randrange(len(d.own()) + 1)])
        else:
            raise ValueError(op)
        world.check_all()
    if not rough:
        world.deliver_everything()
        for n in range(count):
            # Nothing is left that keeps an install from making edits.
            first = edit(world, n, [(TASK, "len", 1000 + n)])
            assert "written" in (first, edit(world, n, [(TASK, "len", 1000 + n)]))
        world.deliver_everything()


GENTLE = ["edit"] * 6 + ["sync"] * 6 + ["read pass"] * 4 + ["30 seconds"] * 4 + [
    "heal", "heal", "clock", "restart", "delete cache", "cache transaction fails",
    "folder away", "read-only", "unreadable", "die in an edit"]
ROUGH = ["damage", "remove", "replace", "replace", "own log shrinks"]
SEEDS = range(40)


def test_seeded_runs_without_lost_lines(new_app=App):
    # covers: 1.5, 1.7, 1.8, 1.9, 1.10, 1.12, S1, S2, S3, S4
    for seed in SEEDS:
        run(new_app, seed, rough=False)


def test_seeded_runs_with_lost_lines(new_app=App):
    # covers: 1.5, 1.7, 1.8, 1.9, 1.10, 1.12, S1, S2
    for seed in SEEDS:
        run(new_app, seed, rough=True)


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class LastLineReadWins(App):
    def cache(self):
        out = {}
        for e in self.edits:
            for w in e.writes:
                out[w.item, w.field] = (e, w)
        return out


class ComparesStampsOnly(App):
    def cache(self):
        out = {}
        for e in self.edits:
            for w in e.writes:
                key = (w.item, w.field)
                if key not in out or e.stamp > out[key][0].stamp:
                    out[key] = (e, w)
        return out


class ReadsBytesAfterTheLastNewline(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data + b"\n", counting)


class ReadsOnlyPlainLogNames(App):
    def _read_logs(self):
        folder = self._folder()
        hidden = {n: folder.files.pop(n) for n in list(folder.files)
                  if not re.fullmatch(r"[0-9a-f]{16}\.log", n)}
        try:
            return super()._read_logs()
        finally:
            folder.files.update(hidden)


class StopsAtADamagedLine(App):
    def _read_log(self, name, data, counting):
        good = b""
        for raw in data.split(b"\n")[:-1]:
            if not valid_lines(raw + b"\n"):
                break
            good += raw + b"\n"
        super()._read_log(name, good, counting)


class ResumeTestIgnoresHead(App):
    def _read_log(self, name, data, counting):
        pos, _ = self.store.logs.get(name, (0, 0))
        if len(data) >= pos:
            self.store.logs[name] = (pos, crc32(data[:pos]))
        super()._read_log(name, data, counting)


class EditsWithoutCatchingUp(App):
    def edit(self, now, writes):
        log = self._own_log()
        if log is not None and not self.unavailable:
            self.store.logs[self.own] = (len(log), crc32(log))
        return super().edit(now, writes)


class RebuildKeepsTheOldLines(App):
    def _new_cache(self):
        old = list(self.store.lines) if self.store is not None else []
        made = super()._new_cache()
        if made:
            self.store.lines.extend(old)
        return made


class NoRepairAtStart(App):
    def _open_folder(self):
        saved, self._repair = self._repair, lambda: True
        try:
            super()._open_folder()
        finally:
            self._repair = saved


class StampFromTheBareClock(App):
    def edit(self, now, writes):
        outcome, stamp, kept = super().edit(now, writes)
        if outcome == "written" and stamp[:2] != (now, 0):
            self.store.lines[-1] = fold_free_copy(self.store.lines[-1], now)
            self._folded = (-1, {})
            return outcome, (now, 0, self.id), kept
        return outcome, stamp, kept


def fold_free_copy(edit, now):
    """The edit with the stamp (now, 0)."""
    return valid_lines(write_line(now, 0, edit.d, [(w.item, w.field, w.value)
                                                    for w in edit.writes]))[0]


GENTLE_PLANTS = [LastLineReadWins, ReadsBytesAfterTheLastNewline,
                 ReadsOnlyPlainLogNames, StopsAtADamagedLine, NoRepairAtStart,
                 StampFromTheBareClock]
ROUGH_PLANTS = [ResumeTestIgnoresHead, EditsWithoutCatchingUp, RebuildKeepsTheOldLines]


@pytest.mark.parametrize("planted", GENTLE_PLANTS)
def test_gentle_runs_catch_planted_bugs(planted):
    # covers: 1.5, 1.7, 1.8, 1.12, S1, S3, S4
    with pytest.raises(AssertionError):
        test_seeded_runs_without_lost_lines(planted)


@pytest.mark.parametrize("planted", ROUGH_PLANTS)
def test_rough_runs_catch_planted_bugs(planted):
    # covers: 1.7, 1.9, 1.12, S1
    with pytest.raises(AssertionError):
        test_seeded_runs_with_lost_lines(planted)


@pytest.mark.parametrize("planted", [LastLineReadWins, ReadsBytesAfterTheLastNewline])
def test_every_order_catches_planted_bugs(planted):
    # covers: 1.5, 1.7, S1
    with pytest.raises(AssertionError):
        test_two_installs_sync_prefixes_in_any_order(planted)


def test_conflict_copies_catch_planted_bugs():
    # covers: 1.1, 1.5, 1.7
    with pytest.raises(AssertionError):
        test_conflict_copies_of_the_own_log(ReadsOnlyPlainLogNames)
    with pytest.raises(AssertionError):
        test_conflict_copies_of_the_own_log(ComparesStampsOnly)


def test_the_check_of_s1_is_not_the_reference_itself():
    # covers: S1
    # The expected cache is built from bytes in the folders, not from the
    # app's own list of lines: an app that drops a line it has read fails.
    class DropsALine(App):
        def _read_log(self, name, data, counting):
            super()._read_log(name, data, counting)
            if len(self.store.lines) == 3:
                del self.store.lines[1]
                self._folded = (-1, {})
    assert fold([]) == {}
    with pytest.raises(AssertionError, match="S1"):
        test_two_installs_sync_prefixes_in_any_order(DropsALine)
