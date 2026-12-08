"""Making an edit on the reference with a folder: SPEC.md 1.12 step by
step, the crash points inside an edit, and what a stopped or failed edit
does to the undo slots (section 3 intro, 7.1, 7.3).

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import json

import pytest

import harness.reference.install as install

from harness.fakes.interfaces import Died, FakeFolder
from harness.reference.line import LIMIT, crc32, value_text, write_line
from harness.reference.storage import NO_LOCAL_DATA, App
from harness.tests.storage_kit import (
    ID, OTHER, TASK, Device, folded, line, shown, valid_lines, watched)

B = OTHER + ".log"


class Counting(FakeFolder):
    """A folder that notes every append."""

    def __init__(self):
        super().__init__()
        self.appends = []

    def append(self, name, data):
        self.appends.append((name, bytes(data)))
        super().append(name, data)


def device_with_a_length(new_app):
    """A device whose app has a task with `len` 30 and its undo slot filled."""
    d = Device(watched(new_app))
    app = d.start()
    task = app.create_task("x")
    d.clock.advance(1)
    app.set_length(task, 30)
    d.clock.advance(1)
    assert app.undo_offered(task, "len")
    return d, app, task


# ---- the six steps ---------------------------------------------------------

def test_edit_appends_one_line_and_flushes(new_app=App):
    # covers: 1.11, 1.12
    d = Device(new_app)
    d.disk.folders["/private/logs"] = Counting()
    app = d.start()
    now = d.clock.now()
    writes = [(TASK, "len", 30), (TASK, "title", "x")]
    assert app.edit(now, writes) == ("written", (now, 0, ID), writes)
    first = write_line(now, 0, ID, writes)
    assert d.own() == first and d.folder.appends == [(app.own, first)]
    assert d.folder.flushed.get(app.own) == len(first)
    assert app.store.logs[app.own] == (len(first), crc32(first))
    assert shown(app) == folded(valid_lines(first))
    # The clock has not moved: (L, C + 1).  The unchanged write is dropped.
    assert app.edit(now, [(TASK, "len", 30), (TASK, "title", "y")]) == \
        ("written", (now, 1, ID), [(TASK, "title", "y")])
    second = write_line(now, 1, ID, [(TASK, "title", "y")])
    assert d.own() == first + second and len(d.folder.appends) == 2
    assert d.folder.flushed.get(app.own) == len(first + second)
    assert app.store.logs[app.own] == (len(first + second), crc32(first + second))
    assert app.edit(now + 9, [(TASK, "len", 30)]) == ("dropped", None, [])
    assert app.edit(now - 9, [(TASK, "len", 31)])[1] == (now, 2, ID)
    assert app.edit(now + 9, [(TASK, "len", 32)])[1] == (now + 9, 0, ID)
    assert len(d.folder.appends) == 4 and app.value(TASK, "len") == 32


def test_edit_stops_when_the_own_log_is_not_caught_up(new_app=App):
    # covers: 1.8, 1.12, S3
    d = Device(watched(new_app))
    app = d.start()
    now = d.clock.now()
    assert app.edit(now, [(TASK, "len", 30)])[0] == "written"
    # Another device with this install id is ahead, and its line has
    # reached the own log.
    foreign = line(now + 1000, 0, ID, "len", 45)
    behind = d.own() + foreign
    d.folder.deliver(app.own, behind)
    passes = len(app.passes())
    assert app.edit(now + 1, [(TASK, "len", 60)]) == ("behind", None, [])
    assert d.own() == behind                        # nothing was written
    assert len(app.passes()) == passes + 1          # repair and read pass ran
    assert app.value(TASK, "len") == 45
    assert app.store.logs[app.own] == (len(behind), crc32(behind))
    # Caught up now.  The edit is what the install shows (S3).
    outcome, stamp, _ = app.edit(now + 1, [(TASK, "len", 60)])
    assert (outcome, stamp) == ("written", (now + 1000, 1, ID))
    assert app.value(TASK, "len") == 60
    # Bytes after the last newline: the repair completes them.
    d.folder.deliver(app.own, d.own() + b"half a line")
    whole = d.own()
    assert app.edit(now + 2, [(TASK, "len", 61)])[0] == "behind"
    assert d.own() == whole + b"\n" and app.value(TASK, "len") == 60
    assert app.edit(now + 2, [(TASK, "len", 61)])[0] == "written"
    # The own log cannot be read: not caught up, and the repair fails.
    d.folder.unreadable.add(app.own)
    assert app.edit(now + 3, [(TASK, "len", 62)])[0] == "behind"
    assert app.unavailable and app.value(TASK, "len") == 61


def test_missing_own_log(new_app=App):
    # covers: 1.7, 1.8, 1.12
    d = Device(new_app)
    app = d.start()
    now = d.clock.now()
    d.folder.remove(app.own)
    # pos is 0 and a missing own log has length 0: caught up.  Step 5
    # creates the file.
    assert app.edit(now, [(TASK, "len", 30)])[0] == "written"
    first = d.own()
    assert first == line(now, 0, ID, "len", 30)
    d.folder.remove(app.own)
    app.read_pass()
    assert app.value(TASK, "len") == 30 and app.own not in d.folder.files
    assert app.edit(now + 1, [(TASK, "len", 31)])[0] == "behind"
    assert d.folder.files.get(app.own) == b""       # the repair made it, empty
    assert app.value(TASK, "len") == 30
    assert app.store.logs[app.own] == (0, 0)
    assert app.edit(now + 1, [(TASK, "len", 31)])[0] == "written"
    assert d.own() == line(now + 1, 0, ID, "len", 31)


def test_stamp_limit(new_app=App):
    # covers: 1.12
    d, app, task = device_with_a_length(new_app)
    now = d.clock.now()
    slots = dict(app._slots())
    d.folder.deliver(B, line(now + 5, LIMIT - 1, OTHER, "f", 1))
    app.read_pass()
    old = d.own()
    assert app.edit(now, [(task, "len", 31)]) == ("refused", None, [])
    assert app.edit(now + 5, [(task, "len", 31)]) == ("refused", None, [])
    app.set_length(task, 45)
    app.undo(task, "len")
    assert d.own() == old and app.value(task, "len") == 30
    assert app._slots() == slots and not app.unavailable
    assert app.edit(now + 6, [(task, "len", 31)])[1] == (now + 6, 0, ID)
    d.folder.deliver(B, line(LIMIT - 1, 0, OTHER, "f", 2))
    app.read_pass()
    assert app.edit(now + 7, [(task, "len", 32)])[1] == (LIMIT - 1, 1, ID)


def test_append_or_flush_failure(new_app=App):
    # covers: 1.10, 1.12, 7.1
    for fault in ("append", "flush", "short write", "all but the newline"):
        d, app, task = device_with_a_length(new_app)
        old, before, slots = d.own(), shown(app), dict(app._slots())
        new = write_line(d.clock.now(), 0, ID, [(task, "len", 45)])
        if fault == "append":
            d.folder.fail_append, reached = 1, b""
        elif fault == "flush":
            d.folder.fail_flush, reached = 1, new
        elif fault == "short write":
            d.folder.tear_append, reached = 20, new[:20]
        else:
            d.folder.tear_append, reached = len(new) - 1, new[:-1]
        assert app._act(app.now(), [(task, "len", 45)]) == "failed", fault
        # The action is not done: the cache and the slots are as they were.
        assert d.own() == old + reached, fault
        assert shown(app) == before and app._slots() == slots, fault
        assert app.unavailable and app.banner() == "Folder unavailable", fault
        passes = len(app.passes())
        app.thirty_seconds_passed()
        assert not app.unavailable and len(app.passes()) == passes + 1, fault
        # If the whole line did reach the file, it is applied like any other.
        applied = fault in ("flush", "all but the newline")
        assert app.value(task, "len") == (45 if applied else 30), fault
        assert d.own() == old + reached + (b"" if reached in (b"", new) else b"\n"), fault
        assert app._slots() == slots, fault         # still no slot for it
        assert app.undo_offered(task, "len") == (not applied), fault
        assert app.damaged_text() is None, fault
        d.clock.advance(1)
        assert app._act(app.now(), [(task, "len", 50)]) == "written", fault
        assert app._slots()[task, "len"][:2] == (45 if applied else 30, 50), fault


def test_cache_transaction_fails_in_an_edit(new_app=App):
    # covers: 1.9, 1.12, 7.1
    d, app, task = device_with_a_length(new_app)
    old, slots, store = d.own(), dict(app._slots()), app.store
    new = write_line(d.clock.now(), 0, ID, [(task, "len", 45)])
    d.private.fail_cache = 1
    passes = len(app.passes())
    assert app._act(app.now(), [(task, "len", 45)]) == "rebuilt"
    assert app.exit is None and not app.unavailable
    assert d.own() == old + new
    assert app.store is not store and d.private.cache is app.store
    assert len(app.passes()) == passes + 1
    assert app.value(task, "len") == 45             # the rebuild read the line
    assert shown(app) == folded(valid_lines(old + new))
    assert app._slots() == slots and not app.undo_offered(task, "len")
    # The rebuild fails too.
    d.private.fail_cache = 1000
    d.clock.advance(1)
    assert app.edit(app.now(), [(task, "len", 50)]) == ("rebuilt", None, [])
    assert app.exit == NO_LOCAL_DATA
    d.private.fail_cache = 0
    assert d.start().value(task, "len") == 50       # the line is in the log


def test_undo_slot_when_the_own_log_is_behind(new_app=App):
    # covers: 1.12, 7.1, 7.3, U2
    d, app, task = device_with_a_length(new_app)
    now = d.clock.now()
    slots = dict(app._slots())
    # Another device with this install id has written to the own log.
    d.folder.deliver(app.own, d.own() + line(now + 50, 0, ID, "prio", 2, item=task))
    app.set_length(task, 45)
    assert (app.value(task, "len"), app.value(task, "prio")) == (30, 2)
    assert app._slots() == slots
    d.folder.deliver(app.own, d.own() + line(now + 60, 0, ID, "prio", 3, item=task))
    app.undo(task, "len")
    assert (app.value(task, "len"), app.value(task, "prio")) == (30, 3)
    assert app._slots() == slots and app.undo_offered(task, "len")
    app.undo(task, "len")
    assert app.value(task, "len") == 0
    assert app._slots() == {} and not app.undo_offered(task, "len")


def test_undo_keeps_its_slot_when_its_edit_fails(new_app=App):
    # covers: 1.12, 7.3, U2
    d, app, task = device_with_a_length(new_app)
    slots = dict(app._slots())
    d.folder.fail_append = 1
    app.undo(task, "len")
    assert app.unavailable and app.value(task, "len") == 30 and app._slots() == slots
    app.undo(task, "len")                           # the control is disabled
    assert app.value(task, "len") == 30 and app._slots() == slots
    app.thirty_seconds_passed()
    assert app.undo_offered(task, "len")
    d.private.fail_cache = 1
    app.undo(task, "len")
    assert app.value(task, "len") == 0              # the rebuild read the line
    assert app._slots() == slots and not app.undo_offered(task, "len")

    # 7.3: the slot is emptied also when step 1 drops the write.  The raw
    # value 5000 is not allowed, so `before` is the default 0; writing 0
    # is a change, and undoing it writes 0 again.
    d = Device(new_app)
    app = d.start()
    task = app.create_task("x")
    d.folder.deliver(B, line(d.clock.now(), 5, OTHER, "len", 5000, item=task))
    app.read_pass()
    d.clock.advance(1)
    app.set_length(task, 0)
    assert app._slots()[task, "len"][:2] == (0, 0) and app.undo_offered(task, "len")
    old = d.own()
    app.undo(task, "len")
    assert d.own() == old and app._slots() == {}


def raw_line(j):
    """A line around the JSON text `j`, written as it stands."""
    j = j.encode("utf-8")
    return b"%08x %s\n" % (crc32(j), j)


def test_object_members_are_written_in_the_order_of_section_2(new_app=App):
    # covers: 1.12, 7.3
    # 1.12 step 4: "object values with their members in the order section
    # 2 lists them", also when the value was read from another install's
    # line that has them in another order (Undo writes it back).
    d = Device(new_app)
    app = d.start()
    task = app.create_task("x")
    now = d.clock.now()
    for order in ('{"at":%d,"start":null,"part":1,"day":"%s"}',
                  '{"start":null,"day":"%s","at":%d,"part":1}'):
        values = (now, app.today()) if order.startswith('{"at"') else (app.today(), now)
        place = order % values
        d.clock.advance(1000)
        old = d.folder.files.get(B, b"")
        d.folder.deliver(B, bytes(old) + raw_line(
            '{"l":%d,"c":0,"d":"%s","w":[["%s","place",%s]]}'
            % (d.clock.now(), OTHER, task, place)))
        app.read_pass()
        d.clock.advance(1000)
        app.put_on_todo(task)
        d.clock.advance(1000)
        assert app.undo_offered(task, "place")
        app.undo(task, "place")
        last = d.own().splitlines(keepends=True)[-1]
        assert last == write_line(d.clock.now(), 0, ID, [(task, "place", {
            "day": app.today(), "part": 1, "start": None, "at": now})])
        assert b'"place",{"day":' in last
    # The segment and the run (2.3, 2.4), through the line format itself.
    assert write_line(1, 0, ID, [("g", "seg", {"end": 9, "start": 1, "by": ID, "task": "t"}),
                                 ("r", "run", {"start": 1, "task": "t"})]) \
        == write_line(1, 0, ID, [("g", "seg", {"task": "t", "by": ID, "start": 1, "end": 9}),
                                 ("r", "run", {"task": "t", "start": 1})])
    seg = b'{"task":"t","by":"%s","start":1,"end":9}' % ID.encode()
    assert seg in write_line(1, 0, ID, [("g", "seg", {"end": 9, "start": 1, "by": ID,
                                                      "task": "t"})])


# ---- the app dies inside an edit -------------------------------------------

def test_crash_inside_an_edit(new_app=App):
    # covers: 1.8, 1.12, S3, S5
    for point in ("before the append", "a prefix", "all but the newline",
                  "after the flush"):
        d = Device(new_app)
        app = d.start()
        first = app.create_task("first")
        old = d.own()
        d.clock.advance(1000)
        if point == "before the append":
            d.folder.die_in_append = 0
        elif point == "a prefix":
            d.folder.die_in_append = 25
        elif point == "all but the newline":
            d.folder.die_in_append = -1
        else:
            d.folder.die_after_flush = True
        with pytest.raises(Died):
            app.create_task("second")               # an edit with two writes
        left = d.own()[len(old):]
        assert b"\n" not in left[:-1], point
        assert len(left) == {"before the append": 0, "a prefix": 25}.get(point, len(left))
        assert left.endswith(b"\n") == (point == "after the flush"), point
        assert shown(app) == folded(valid_lines(old)), point    # not applied yet

        app = d.start()
        assert app.exit is None and not app.unavailable, point
        # The repair made the bytes left behind a complete line.
        repaired = left if left == b"" or left.endswith(b"\n") else left + b"\n"
        assert d.own() == old + repaired, point
        # The edit is applied completely or not at all (S5).
        applied = point in ("all but the newline", "after the flush")
        tasks = app.task_ids()
        assert len(tasks) == (2 if applied else 1), point
        assert shown(app) == folded(valid_lines(d.own())), point
        if applied:
            second = [t for t in tasks if t != first][0]
            assert app.value(second, "title") == "second", point
            assert app.value(second, "created") == d.clock.now(), point
        assert app.damaged_text() is None, point
        # The user can make the next edit, and it is what is shown (S3).
        outcome, stamp, _ = app.edit(app.now(), [(first, "title", "again")])
        assert outcome == "written", point
        assert stamp == (d.clock.now(), 1 if applied else 0, ID), point
        assert app.value(first, "title") == "again", point
        assert shown(d.start()) == shown(app), point


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class Proxy:
    """A folder with some calls replaced."""

    def __init__(self, real, **calls):
        self.__dict__.update(calls)
        self.real = real

    def __getattr__(self, name):
        return getattr(self.real, name)


def _in_the_order_read(l, c, d, writes):
    """write_line as it was: object members in the order of the dict."""
    def text(v):
        if isinstance(v, dict):
            return "{" + ",".join(json.dumps(k) + ":" + text(x) for k, x in v.items()) + "}"
        return value_text(v)
    w = ",".join("[%s,%s,%s]" % (json.dumps(i), json.dumps(f), text(v)) for i, f, v in writes)
    j = ('{"l":%d,"c":%d,"d":"%s","w":[%s]}' % (l, c, d, w)).encode("utf-8")
    return b"%08x %s\n" % (crc32(j), j)


class ObjectMembersInTheOrderRead(App):
    """1.12 step 4: an object value is written with its members in the
    order the line it was read from had them."""
    def edit(self, now, writes):
        real = install.write_line
        install.write_line = _in_the_order_read
        try:
            return super().edit(now, writes)
        finally:
            install.write_line = real


class NoFlush(App):
    def _folder(self):
        return Proxy(super()._folder(), flush=lambda name: None)


class AppendsInTwoCalls(App):
    def _folder(self):
        real = super()._folder()

        def append(name, data):
            real.append(name, data[:-1])
            real.append(name, data[-1:])
        return Proxy(real, append=append)


class EditsWithoutCatchingUp(App):
    def edit(self, now, writes):
        log = self._own_log()
        if log is not None and not self.unavailable:
            self.store.logs[self.own] = (len(log), crc32(log))
        return super().edit(now, writes)


class CatchesUpWithoutRepair(App):
    def _run_due(self):
        if self._due == "catch up":
            self._due = None
            self._read_pass()
        super()._run_due()


class NoRepairAtStart(App):
    def _open_folder(self):
        saved, self._repair = self._repair, lambda: True
        try:
            super()._open_folder()
        finally:
            self._repair = saved


class StampFromTheBareClock(App):
    def edit(self, now, writes):
        big_l, big_c = self.newest_lc()
        if now <= big_l and self.exit is None and not self.unavailable:
            self.clock.jump_to(big_l + 1)       # so that step 3 takes (now, 0)
            now = big_l + 1
        return super().edit(now, writes)


class WritesPastTheStampLimit(App):
    def edit(self, now, writes):
        outcome, stamp, kept = super().edit(now, writes)
        if outcome == "refused":
            self._folder().append(self.own, write_line(now, 0, self.id, writes))
            return "written", (now, 0, self.id), writes
        return outcome, stamp, kept


class CacheChangedBeforeTheAppend(App):
    def edit(self, now, writes):
        folder = self._folder()
        if folder.fail_append or folder.fail_flush or folder.tear_append is not None:
            self.store.lines.append(valid_lines(write_line(now, 0, self.id, writes))[0])
        return super().edit(now, writes)


class GoesOnAfterAFailedAppend(App):
    def edit(self, now, writes):
        result = super().edit(now, writes)
        if result[0] == "failed":
            self.unavailable = False
        return result


class SlotFilledWhenTheEditFailed(App):
    def edit(self, now, writes):
        outcome, stamp, kept = super().edit(now, writes)
        if outcome in ("failed", "rebuilt", "behind"):
            return "written", (now, 0, self.id), writes
        return outcome, stamp, kept


class UndoEmptiesItsSlotWhateverHappened(App):
    def undo(self, task, field):
        if self.undo_offered(task, field):
            self.edit(self.now(), [(task, field, self._slots()[task, field][0])])
            self._slots().pop((task, field), None)


class UndoKeepsItsSlotWhenTheWriteIsDropped(App):
    def undo(self, task, field):
        if self.undo_offered(task, field):
            outcome, _, _ = self.edit(self.now(), [(task, field, self._slots()[task, field][0])])
            if outcome == "written":
                del self._slots()[task, field]


class NoRebuildAfterAFailedTransaction(App):
    def edit(self, now, writes):
        saved, self._rebuild = self._rebuild, lambda: None
        try:
            return super().edit(now, writes)
        finally:
            self._rebuild = saved


class AppliesHalfAnEdit(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data, counting)
        for edit in self.store.lines:
            del edit.writes[1:]
        self._folded = (-1, {})


PLANTED = [
    (NoFlush, test_edit_appends_one_line_and_flushes),
    (ObjectMembersInTheOrderRead, test_object_members_are_written_in_the_order_of_section_2),
    (AppendsInTwoCalls, test_edit_appends_one_line_and_flushes),
    (StampFromTheBareClock, test_edit_appends_one_line_and_flushes),
    (EditsWithoutCatchingUp, test_edit_stops_when_the_own_log_is_not_caught_up),
    (CatchesUpWithoutRepair, test_edit_stops_when_the_own_log_is_not_caught_up),
    (CatchesUpWithoutRepair, test_missing_own_log),
    (NoRepairAtStart, test_crash_inside_an_edit),
    (AppliesHalfAnEdit, test_crash_inside_an_edit),
    (WritesPastTheStampLimit, test_stamp_limit),
    (CacheChangedBeforeTheAppend, test_append_or_flush_failure),
    (GoesOnAfterAFailedAppend, test_append_or_flush_failure),
    (SlotFilledWhenTheEditFailed, test_append_or_flush_failure),
    (SlotFilledWhenTheEditFailed, test_cache_transaction_fails_in_an_edit),
    (SlotFilledWhenTheEditFailed, test_undo_slot_when_the_own_log_is_behind),
    (NoRebuildAfterAFailedTransaction, test_cache_transaction_fails_in_an_edit),
    (UndoEmptiesItsSlotWhateverHappened, test_undo_slot_when_the_own_log_is_behind),
    (UndoEmptiesItsSlotWhateverHappened, test_undo_keeps_its_slot_when_its_edit_fails),
    (UndoKeepsItsSlotWhenTheWriteIsDropped, test_undo_keeps_its_slot_when_its_edit_fails),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.8, 1.9, 1.10, 1.12, 7.1, 7.3
    with pytest.raises(AssertionError):
        test(planted)
