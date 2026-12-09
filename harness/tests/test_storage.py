"""Storage on the reference: start-up and the read pass (SPEC.md 1.1-1.3,
1.7, 1.8, 1.13).  The cache is in test_storage_cache.py.

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import re

import pytest

from harness.fakes.interfaces import (
    FakeClock, FakeDisk, FakeFolder, FakePrivateStorage, FakeRandom)
from harness.reference.line import LIMIT, crc32
from harness.reference.storage import ALREADY_RUNNING, App, resume_passes
from harness.tests.storage_kit import (
    ID, OTHER, TASK, THIRD, Device, folded, line, shown, valid_lines, watched)

B = OTHER + ".log"
C = THIRD + ".log"


def lines_for(d, count, field="f", start=1):
    """`count` valid lines of the other install, each writing its own field."""
    return [line(start + i, 0, d, "%s%d" % (field, start + i), start + i)
            for i in range(count)]


def fields(app):
    return sorted(field for _, field in shown(app))


# ---- start-up --------------------------------------------------------------

def test_first_run(new_app=App):
    # covers: 1.1, 1.2, 1.8, 10.1
    d = Device(watched(new_app), install_id=None, seed=5)
    app = d.start()
    assert app.exit is None and not app.unavailable and app.banner() is None
    assert re.fullmatch("[0-9a-f]{16}", app.id)
    assert app.id == FakeRandom(5).bytes(8).hex()
    assert d.private.values == {"install id": app.id.encode("ascii"),
                                "folder": b"/private/logs"}
    assert list(d.disk.folders) == ["/private/logs"]
    assert d.folder.files == {app.id + ".log": b""}
    assert app.passes() == [d.clock.now()]      # one read pass, with its last step
    assert shown(app) == {} and app.newest_lc() == (0, 0)
    assert app.damaged_text() is None


def test_a_start_without_an_install_id_is_a_first_run(new_app=App):
    # covers: 10.1, 1.2
    # A path is stored and no install id: the default folder's path is
    # stored in its place and that folder is used.
    d = Device(new_app, install_id=None, seed=5)
    d.private.put("folder", b"/shared/waypoint")
    d.disk.create("/shared/waypoint")
    app = d.start()
    assert app.exit is None and not app.unavailable
    assert app.id == FakeRandom(5).bytes(8).hex()
    assert app.folder_path == "/private/logs"
    assert d.private.get("folder") == b"/private/logs"
    assert d.disk.folders["/shared/waypoint"].files == {}
    assert d.folder.files == {app.own: b""}
    # The same when the stored path is of a folder that does not exist.
    d = Device(new_app, install_id=None)
    d.private.put("folder", b"/gone")
    app = d.start()
    assert not app.unavailable and d.private.get("folder") == b"/private/logs"

    # An install id and no folder path: the default folder, and its path
    # is stored; the id is kept.
    d = Device(new_app)
    first = d.start()
    first.create_task("x")
    d.private.delete("folder")
    app = d.start()
    assert app.id == first.id and app.folder_path == "/private/logs"
    assert d.private.get("folder") == b"/private/logs"
    # An install id and a folder path: that folder, whatever it is.
    d.private.put("folder", b"/shared/waypoint")
    d.disk.create("/shared/waypoint")
    app = d.start()
    assert app.id == first.id and app.folder_path == "/shared/waypoint"
    assert d.private.get("folder") == b"/shared/waypoint"


def test_a_stored_id_that_is_not_hex_is_a_first_run(new_app=App):
    # covers: 1.2, 10.1
    # "A stored install id that is not 16 lowercase hex digits counts as
    # none": a new id, and the default folder in place of the stored one.
    for stored in (b"", b"00000000000000AB", b"00000000000000a", b"000000000000000ab",
                   b"000000000000000g", b"00000000000000ab\n"):
        d = Device(new_app, install_id=None, seed=5)
        d.private.put("install id", stored)
        d.private.put("folder", b"/shared/waypoint")
        d.disk.create("/shared/waypoint")
        app = d.start()
        assert app.exit is None and not app.unavailable, stored
        assert app.id == FakeRandom(5).bytes(8).hex(), stored
        assert d.private.get("install id") == app.id.encode("ascii"), stored
        assert app.folder_path == "/private/logs", stored
        assert d.private.get("folder") == b"/private/logs", stored


def test_later_start(new_app=App):
    # covers: 1.2, 1.8
    d = Device(watched(new_app))
    app = d.start()
    task = app.create_task("Write report")
    before, files = shown(app), dict(d.folder.files)
    unused = d.rng.clone()
    d.clock.advance(5)
    again = d.start()
    assert again.exit is None and again.id == app.id
    assert d.rng.bytes(8) == unused.bytes(8)        # no new id was drawn
    assert shown(again) == before and d.folder.files == files
    assert again.value(task, "title") == "Write report"
    assert again.passes() == [d.clock.now()]
    assert d.private.cache.install_id == app.id


def test_default_folder_is_created_at_every_start(new_app=App):
    # covers: 1.1, 1.8
    d = Device(new_app)
    task = d.start().create_task("x")
    del d.disk.folders["/private/logs"]
    app = d.start()
    assert not app.unavailable and d.folder.files == {app.own: b""}
    assert app.value(task, "title") == "x"
    # A chosen folder that does not exist is not created.
    d.private.put("folder", b"/shared/waypoint")
    app = d.start()
    assert app.unavailable and list(d.disk.folders) == ["/private/logs"]


def test_second_process_exits(new_app=App):
    # covers: 1.13
    d = Device(new_app)
    first = d.start()
    first.create_task("x")
    values, files, state = dict(d.private.values), dict(d.folder.files), shown(first)
    second = new_app(d.clock, d.rng, d.private, d.disk)
    assert second.exit == ALREADY_RUNNING
    second.read_pass()
    second.thirty_seconds_passed()
    assert second.edit(1, [(TASK, "len", 1)]) == ("disabled", None, [])
    assert d.private.values == values and d.folder.files == files
    assert first.exit is None and shown(first) == state
    assert first.edit(first.now(), [(TASK, "len", 1)])[0] == "written"
    assert d.start().exit is None       # once the first has ended

    # A second process on storage that has no install id yet makes none.
    private, disk = FakePrivateStorage(), FakeDisk()
    assert private.take_lock()
    late = new_app(FakeClock(), FakeRandom(1), private, disk)
    assert late.exit == ALREADY_RUNNING
    assert private.values == {} and disk.folders == {} and private.cache is None


# ---- the read pass ---------------------------------------------------------

def test_which_files_are_logs(new_app=App):
    # covers: 1.1
    names = {
        OTHER + ".log": True,
        OTHER + ".sync-conflict-20261207-101500-ABCDEFG.log": True,
        OTHER + "x.log": True,
        OTHER + ".log.log": True,
        OTHER[:15] + ".log": False,
        OTHER.upper() + ".log": False,
        OTHER + ".txt": False,
        OTHER + ".log.tmp": False,
        OTHER + ".LOG": False,
        OTHER + "log": False,
        "x" + OTHER + ".log": False,
        "notes.log": False,
        ".log": False,
    }
    d = Device(new_app)
    app = d.start()
    for i, name in enumerate(names):
        d.folder.deliver(name, line(i + 1, 0, OTHER, "f%d" % i, i))
    app.read_pass()
    want = sorted("f%d" % i for i, name in enumerate(names) if names[name])
    assert fields(app) == want


class Listening(FakeFolder):
    """A folder that notes the name of every file read."""

    def __init__(self):
        super().__init__()
        self.heard = []

    def read(self, name, offset, length):
        if self.heard[-1:] != [name]:
            self.heard.append(name)
        return super().read(name, offset, length)


def test_order_of_logs(new_app=App):
    # covers: 1.7
    d = Device(new_app)
    d.disk.folders["/private/logs"] = Listening()
    app = d.start()
    names = [ID + ".log", ID + ".from-5-0.log", ID + ".sync-conflict-2.log", ID + "0.log",
             "0000000000000001.log", B, B[:-4] + ".sync-conflict-1.log",
             "ffffffffffffffff.log", "notes.txt"]
    for i, name in enumerate(reversed(names)):
        d.folder.deliver(name, line(i + 1, 0, OTHER, "f%d" % i, i))
    d.folder.heard = []
    app.read_pass()
    assert d.folder.heard == [
        ID + ".log",
        ID + ".from-5-0.log", ID + ".sync-conflict-2.log", ID + "0.log",
        "0000000000000001.log", B, B[:-4] + ".sync-conflict-1.log",
        "ffffffffffffffff.log"]
    assert len(fields(app)) == 8


def test_pos_and_head(new_app=App):
    # covers: 1.3, 1.7
    d = Device(new_app)
    app = d.start()
    one, two, three = lines_for(OTHER, 3)
    assert app.store.logs.get(B, (0, 0)) == (0, 0)
    d.folder.deliver(B, one + two[:-1])             # the last line is not complete
    app.read_pass()
    assert app.store.logs[B] == (len(one), crc32(one))
    assert fields(app) == ["f1"]
    d.folder.deliver(B, one + two + three + b"ffff")
    app.read_pass()
    assert app.store.logs[B] == (len(one + two + three), crc32(one + two + three))
    assert fields(app) == ["f1", "f2", "f3"]
    before = dict(app.store.logs)
    app.read_pass()
    assert app.store.logs == before
    # The CRC-32 of no bytes is 0, and a log with no entry passes with pos 0.
    assert resume_passes(b"", 0, 0) and resume_passes(one, 0, 0)
    assert not resume_passes(one, len(one) + 1, 0)
    assert not resume_passes(one, len(one), crc32(one) ^ 1)


def test_log_shrinks(new_app=App):
    # covers: 1.7
    d = Device(new_app)
    app = d.start()
    one, two, three = lines_for(OTHER, 3)
    d.folder.deliver(B, one + two)
    app.read_pass()
    d.folder.deliver(B, one)
    app.read_pass()
    assert app.store.logs[B] == (len(one), crc32(one))
    assert fields(app) == ["f1", "f2"]              # nothing leaves the cache
    d.folder.deliver(B, one + three)
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f3"]
    assert app.store.logs[B] == (len(one + three), crc32(one + three))


def test_log_is_replaced_by_a_different_one(new_app=App):
    # covers: 1.7
    d = Device(new_app)
    app = d.start()
    one, two = lines_for(OTHER, 2)
    d.folder.deliver(B, one + two)
    app.read_pass()
    # Same name, other content, longer than pos, lines at other places.
    long = line(7, 0, THIRD, "long", "x" * 300)
    four, five = lines_for(THIRD, 2, start=4)
    assert len(long) > len(one + two)
    d.folder.deliver(B, long + four + five)
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f4", "f5", "long"]
    assert app.store.logs[B] == (len(long + four + five), crc32(long + four + five))
    # Same length as before, one byte different before pos.
    same = bytearray(long + four + five)
    same[10] ^= 1
    six = lines_for(THIRD, 1, start=6)[0]
    d.folder.deliver(B, bytes(same) + six)
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f4", "f5", "f6", "long"]
    assert app.store.logs[B] == (len(same + six), crc32(bytes(same) + six))


def test_log_vanishes_and_comes_back(new_app=App):
    # covers: 1.7
    d = Device(watched(new_app))
    app = d.start()
    one, two, three = lines_for(OTHER, 3)
    d.folder.deliver(B, one + two)
    app.read_pass()
    d.folder.remove(B)
    d.folder.remove(app.own)                        # the own log included
    app.read_pass()
    assert not app.unavailable and len(app.passes()) == 3
    assert fields(app) == ["f1", "f2"]
    assert app.store.logs[B] == (len(one + two), crc32(one + two))
    d.folder.deliver(B, one + two + three)
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f3"]


def test_log_cannot_be_read_for_a_while(new_app=App):
    # covers: 1.7
    d = Device(watched(new_app))
    app = d.start()
    d.folder.deliver(B, lines_for(OTHER, 1)[0])
    d.folder.deliver(C, lines_for(THIRD, 1, start=2)[0])
    d.folder.unreadable.add(B)
    app.read_pass()
    # It is left for the next pass; the pass goes on with the other logs.
    assert fields(app) == ["f2"] and B not in app.store.logs
    assert not app.unavailable and len(app.passes()) == 2
    d.folder.unreadable.clear()
    d.folder.unopenable.add(B)
    app.read_pass()
    assert fields(app) == ["f2"] and not app.unavailable
    d.folder.unopenable.clear()
    app.read_pass()
    assert fields(app) == ["f1", "f2"]


def test_a_log_is_read_to_its_end_before_its_lines_are_applied(new_app=App):
    # covers: 1.7
    # "A log's bytes from `pos` to its end are read before any of its lines
    # is applied.  A log that ... cannot be ... read to its end during a
    # pass is left for the next pass, none of those lines applied".
    d = Device(watched(new_app))
    app = d.start()
    one, two, three = lines_for(OTHER, 3)
    d.folder.deliver(B, one)
    app.read_pass()
    assert fields(app) == ["f1"] and app.store.logs[B] == (len(one), crc32(one))
    d.folder.deliver(B, one + two + three)
    # From `pos` on, the second line can be read and the third cannot.
    d.folder.unreadable_from[B] = len(one + two) + 3
    app.read_pass()
    assert fields(app) == ["f1"] and app.store.logs[B] == (len(one), crc32(one))
    assert not app.unavailable and len(app.passes()) == 3
    del d.folder.unreadable_from[B]
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f3"]
    # An own-id log the same way: the pass stops there (1.10), nothing of
    # it applied.
    copy = ID + ".sync-conflict-1.log"
    d.folder.deliver(copy, line(9, 0, ID, "c1", 1) + line(10, 0, ID, "c2", 1))
    d.folder.unreadable_from[copy] = len(line(9, 0, ID, "c1", 1)) + 1
    app.read_pass()
    assert fields(app) == ["f1", "f2", "f3"] and app.unavailable


def test_own_id_log_that_cannot_be_read_stops_the_pass(new_app=App):
    # covers: 1.7, 1.10
    d = Device(watched(new_app))
    app = d.start()
    first, second = ID + ".from-5-0.log", ID + ".sync-conflict-9.log"
    d.folder.deliver(app.own, line(1, 0, ID, "own", 1))
    d.folder.deliver(first, line(2, 0, ID, "first", 1))
    d.folder.deliver(second, line(3, 0, ID, "second", 1))
    d.folder.deliver(B, line(4, 0, OTHER, "other", 1))
    d.folder.unreadable.add(second)
    app.read_pass()
    assert fields(app) == ["first", "own"]          # nothing after it was read
    assert app.unavailable and len(app.passes()) == 1
    d.folder.unreadable.clear()
    app.thirty_seconds_passed()
    assert fields(app) == ["first", "other", "own", "second"]
    assert not app.unavailable and len(app.passes()) == 2


def test_damaged_line_in_the_middle(new_app=App):
    # covers: 1.3, 1.7, S1
    d = Device(new_app)
    app = d.start()
    one, two, three = lines_for(OTHER, 3)
    data = bytearray(one + two + three)
    data[len(one) + 20] ^= 1
    d.folder.deliver(B, data)
    app.read_pass()
    assert fields(app) == ["f1", "f3"]
    assert app.store.logs[B] == (len(data), crc32(bytes(data)))
    # Damaged on disk after it was read: it stays in the cache.
    data[5] ^= 1
    d.folder.deliver(B, data)
    app.read_pass()
    assert fields(app) == ["f1", "f3"]
    assert shown(app) == folded(valid_lines(one + three))


def test_read_pass_takes_one_clock_reading(new_app=App):
    # covers: 0.1, 1.8
    d = Device(watched(new_app))
    app = d.start()
    d.clock.jump_to(-5)
    app.read_pass()
    d.clock.jump_to(LIMIT)
    app.thirty_seconds_passed()
    d.clock.jump_to(LIMIT - 1)
    app.read_pass()
    assert app.passes()[1:] == [0, 0, LIMIT - 1]


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class NoLock(App):
    def __init__(self, clock, rng, private, disk):
        private.release_lock()
        super().__init__(clock, rng, private, disk)


class NewIdAtEveryStart(App):
    def __init__(self, clock, rng, private, disk):
        private.delete("install id")
        super().__init__(clock, rng, private, disk)


class NeverCreatesTheDefaultFolder(App):
    def _open_folder(self):
        self.disk.folders.setdefault("/elsewhere", FakeFolder())
        saved, self.folder_path = self.folder_path, "/elsewhere"
        super()._open_folder()
        self.folder_path = saved


class ReadsEveryFile(App):
    def _read_logs(self):
        import harness.reference.storage as storage
        real, storage.is_log = storage.is_log, lambda name: True
        try:
            return super()._read_logs()
        finally:
            storage.is_log = real


class ReadsOnlyPlainLogNames(App):
    def _read_logs(self):
        import harness.reference.storage as storage
        real = storage.is_log
        storage.is_log = lambda name: re.fullmatch(r"[0-9a-f]{16}\.log", name) is not None
        try:
            return super()._read_logs()
        finally:
            storage.is_log = real


class ReadsLogsInNameOrder(App):
    def _read_logs(self):
        saved, self.id = self.id, "no install has this id"
        try:
            return super()._read_logs()
        finally:
            self.id = saved


class ReadsBytesAfterTheLastNewline(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data + b"\n", counting)


class ResumeTestIgnoresHead(App):
    def _read_log(self, name, data, counting):
        pos, _ = self.store.logs.get(name, (0, 0))
        if len(data) >= pos:
            self.store.logs[name] = (pos, crc32(data[:pos]))
        super()._read_log(name, data, counting)


class ResumeTestIgnoresLength(App):
    def _read_log(self, name, data, counting):
        pos, head = self.store.logs.get(name, (0, 0))
        if len(data) < pos:
            return
        super()._read_log(name, data, counting)


class StopsAtADamagedLine(App):
    def _read_log(self, name, data, counting):
        good = b""
        for raw in data.split(b"\n")[:-1]:
            if not valid_lines(raw + b"\n"):
                break
            good += raw + b"\n"
        super()._read_log(name, good, counting)


class ForgetsALogThatVanished(App):
    def _read_logs(self):
        here = set(self._folder().list()) if self.disk.exists(self.folder_path) else set()
        for name in list(self.store.logs):
            if name not in here:
                del self.store.logs[name]
                self.store.lines[:] = [e for e in self.store.lines if e.d != name[:16]]
                self._folded = (-1, {})
        return super()._read_logs()


class AppliesTheLinesBeforeAnUnreadableByte(App):
    """1.7 as a core that reads a log in pieces and applies each piece:
    the lines before the byte that cannot be read are applied."""
    def _read_logs(self):
        try:
            folder = self._folder()
        except Exception:
            return super()._read_logs()
        plain = folder.read

        def read(name, offset, length):
            k = folder.unreadable_from.get(name)
            if k is not None and name not in folder.unreadable and offset < k < offset + length:
                data = plain(name, offset, k - offset)
                return data[:data.rfind(b"\n") + 1]
            return plain(name, offset, length)
        folder.read = read
        try:
            return super()._read_logs()
        finally:
            del folder.read


class UnreadableLogStopsThePass(App):
    def _read_logs(self):
        folder = self._folder()
        if any(n in folder.unreadable | folder.unopenable for n in folder.list()):
            return False
        return super()._read_logs()


class GoesOnPastAnUnreadableOwnIdLog(App):
    def _read_logs(self):
        folder = self._folder()
        saved = set(folder.unreadable)
        hidden = {n: folder.files.pop(n) for n in saved}
        folder.unreadable.clear()
        try:
            return super()._read_logs()
        finally:
            folder.files.update(hidden)
            folder.unreadable |= saved


class AFirstRunKeepsAStoredPath(App):
    """10.1 as it was read before "in place of any stored path"."""
    def __init__(self, clock, rng, private, disk):
        path = private.get("folder")
        super().__init__(clock, rng, private, disk)
        if path is not None and self.exit is None \
                and self.folder_path != path.decode("utf-8"):
            private.put("folder", path)
            self.folder_path = path.decode("utf-8")
            self.unavailable = False
            self._open_folder()


class EveryStartUsesTheDefaultFolder(App):
    def __init__(self, clock, rng, private, disk):
        private.delete("folder")
        super().__init__(clock, rng, private, disk)


class ClockReadTwiceInAPass(App):
    def now(self):
        return self.clock.now()


PLANTED = [
    (NoLock, test_second_process_exits),
    (NewIdAtEveryStart, test_later_start),
    (NeverCreatesTheDefaultFolder, test_first_run),
    (AFirstRunKeepsAStoredPath, test_a_start_without_an_install_id_is_a_first_run),
    (EveryStartUsesTheDefaultFolder, test_a_start_without_an_install_id_is_a_first_run),
    (ReadsEveryFile, test_which_files_are_logs),
    (ReadsOnlyPlainLogNames, test_which_files_are_logs),
    (ReadsLogsInNameOrder, test_order_of_logs),
    (ReadsBytesAfterTheLastNewline, test_pos_and_head),
    (ResumeTestIgnoresHead, test_log_is_replaced_by_a_different_one),
    (ResumeTestIgnoresLength, test_log_shrinks),
    (StopsAtADamagedLine, test_damaged_line_in_the_middle),
    (ForgetsALogThatVanished, test_log_vanishes_and_comes_back),
    (UnreadableLogStopsThePass, test_log_cannot_be_read_for_a_while),
    (AppliesTheLinesBeforeAnUnreadableByte,
     test_a_log_is_read_to_its_end_before_its_lines_are_applied),
    (GoesOnPastAnUnreadableOwnIdLog, test_own_id_log_that_cannot_be_read_stops_the_pass),
    (ClockReadTwiceInAPass, test_read_pass_takes_one_clock_reading),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.1, 1.2, 1.7, 1.8, 1.13, 10.1
    with pytest.raises(AssertionError):
        test(planted)
