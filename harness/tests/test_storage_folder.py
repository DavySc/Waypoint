"""Changing the folder on the reference (SPEC.md 3.10).

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.fakes.interfaces import FakeFolder
from harness.reference.storage import CANNOT_USE, RESTART, App
from harness.tests.storage_kit import (
    ID, OTHER, THIRD, Device, folded, has, line, shown, valid_lines, watched)

B = OTHER + ".log"
C = THIRD + ".log"
HOME = "/private/logs"
NEW = "/shared/waypoint"


class Noting(FakeFolder):
    """A folder that notes the name of every file created in it."""

    def __init__(self):
        super().__init__()
        self.created = []

    def create(self, name):
        if name not in self.files:
            self.created.append(name)
        super().create(name)


def files(folder):
    return {name: bytes(data) for name, data in folder.files.items()}


def device(new_app):
    """A running app with a task, two logs of other installs and a file
    that is no log in its folder; and an empty folder NEW."""
    d = Device(watched(new_app))
    app = d.start()
    task = app.create_task("x")
    d.folder.deliver(B, line(5, 0, OTHER, "b1", 1) + line(6, 0, OTHER, "b2", 1))
    d.folder.deliver(C, line(7, 0, THIRD, "c1", 1))
    d.folder.deliver("notes.txt", line(8, 0, THIRD, "notes", 1))
    app.read_pass()
    d.disk.folders[NEW] = Noting()
    d.clock.advance(1000)
    return d, app, task


def test_cannot_use_this_folder(new_app=App):
    # covers: 3.10
    for why in ("does not exist", "cannot be listed", "cannot be written"):
        d, app, task = device(new_app)
        new = d.disk.folders[NEW]
        if why == "does not exist":
            del d.disk.folders[NEW]
        elif why == "cannot be listed":
            new.available = False
        else:
            new.read_only = True
        assert app.change_folder(NEW) == CANNOT_USE == "Cannot use this folder", why
        assert app.exit is None and app.folder_path == HOME, why
        assert d.private.get("folder") == HOME.encode() and new.files == {}, why
        assert list(d.disk.folders) == [HOME] + ([NEW] if why != "does not exist" else [])
        assert app.store.logs != {}, why
        assert app.edit(app.now(), [(task, "len", 5)])[0] == "written", why
        assert d.start().value(task, "len") == 5, why


def test_change_folder_copies_the_logs_and_restarts(new_app=App):
    # covers: 1.8, 3.10, 10.1
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    before, old_files = shown(app), files(old)
    assert app.change_folder(NEW) == RESTART and app.exit == RESTART
    # Every log, in order of name, under its name, flushed; nothing else.
    assert files(new) == {name: data for name, data in old_files.items() if name != "notes.txt"}
    assert new.created == [app.own, B, C]
    assert new.flushed == {name: len(data) for name, data in new.files.items()}
    assert files(old) == old_files                  # the old folder is left as it is
    # Step 3: the folder is stored, every pos and head forgotten, the cache kept.
    assert d.private.get("folder") == NEW.encode("utf-8")
    assert d.private.cache is app.store and app.store.logs == {}
    assert shown(app) == before
    assert app.edit(app.now(), [(task, "len", 5)]) == ("disabled", None, [])
    # The restart is a start like any other (1.8), in the new folder.
    again = d.start()
    assert again.exit is None and not again.unavailable and again.folder_path == NEW
    assert shown(again) == before and len(again.passes()) == 1
    assert set(again.store.logs) == {again.own, B, C}
    assert again.edit(again.now(), [(task, "len", 5)])[0] == "written"
    assert files(old) == old_files and len(new.files[again.own]) > len(old_files[again.own])


def test_files_of_the_same_name(new_app=App):
    # covers: 3.10
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    conflict = OTHER + ".sync-conflict-1.log"
    old.deliver(conflict, line(9, 0, OTHER, "b3", 1))
    app.read_pass()
    now = d.clock.now()
    theirs = line(1, 0, OTHER, "theirs", 1)
    new.deliver(app.own, line(2, 0, ID, "old own", 1))      # different bytes
    new.deliver(B, theirs)                                  # different bytes
    new.deliver(conflict, theirs)                           # different bytes
    new.deliver(C, old.files[C])                            # identical bytes
    new.deliver("%s.from-%d-0.log" % (ID, now), b"taken\n")
    new.deliver("%s.from-%d-2.log" % (ID, now), b"taken\n")
    there = files(new)
    assert app.change_folder(NEW) == RESTART
    added = {name: data for name, data in files(new).items() if name not in there}
    assert added == {
        "%s.from-%d-1.log" % (ID, now): bytes(old.files[app.own]),
        "%s.from-%d-0.log" % (OTHER, now): bytes(old.files[B]),
        "%s.from-%d-1.log" % (OTHER, now): bytes(old.files[conflict]),
    }
    assert {name: data for name, data in files(new).items() if name in there} == there
    # Nothing shown disappears, and what the new folder had is read too.
    again = d.start()
    assert all(has(again, f) for f in ("b1", "b2", "b3", "c1", "theirs", "old own"))
    assert again.value(task, "title") == "x"
    assert shown(again) == folded(
        [e for data in new.files.values() for e in valid_lines(data)])


def test_a_same_name_file_that_cannot_be_read(new_app=App):
    # covers: 3.10
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    new.deliver(B, old.files[B])                    # identical, if it could be read
    new.unreadable.add(B)
    assert app.change_folder(NEW) == RESTART
    assert new.files.get("%s.from-%d-0.log" % (OTHER, d.clock.now())) == old.files[B]


def test_an_empty_log_is_copied_under_its_from_name(new_app=App):
    # covers: 3.10
    # Step 2 copies every log: an empty one too, also under a `.from-`
    # name; the copy is a file with no bytes.
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    old.deliver(C, b"")
    new.deliver(C, line(1, 0, THIRD, "theirs", 1))          # different bytes
    new.deliver(B, b"")                                     # B is not empty
    now = d.clock.now()
    assert app.change_folder(NEW) == RESTART
    assert new.files.get("%s.from-%d-0.log" % (THIRD, now)) == b""
    assert new.files.get("%s.from-%d-0.log" % (OTHER, now)) == old.files[B]


def test_logs_that_cannot_be_read_are_left_out(new_app=App):
    # covers: 3.10
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    old.unreadable.add(B)
    before = shown(app)
    assert app.change_folder(NEW) == RESTART
    assert sorted(new.files) == [app.own, C]
    # The cache is kept: lines of the log left out are still shown.
    again = d.start()
    assert shown(again) == before and has(again, "b1")

    # The current folder cannot be listed: nothing is copied.
    d, app, task = device(new_app)
    d.folder.available = False
    before = shown(app)
    assert app.change_folder(NEW) == RESTART and d.disk.folders[NEW].files == {}
    again = d.start()
    assert shown(again) == before and not again.unavailable
    assert files(d.folder) == {again.own: b""}      # the repair of the restart

    # Settings stays usable in "Folder unavailable" mode (1.10).
    d, app, task = device(new_app)
    d.folder.available = False
    app = d.start()
    assert app.unavailable and app.change_folder(NEW) == RESTART
    again = d.start()
    assert not again.unavailable and again.value(task, "title") == "x"
    assert again.edit(again.now(), [(task, "len", 5)])[0] == "written"


def test_a_log_that_cannot_be_read_to_its_end_is_left_out(new_app=App):
    # covers: 3.10
    # Its first line can be read, its second cannot: "nothing of it is
    # written to `F` (a log is read whole before its copy is written)".
    d, app, task = device(new_app)
    old, new = d.folder, d.disk.folders[NEW]
    first = len(line(5, 0, OTHER, "b1", 1))
    assert first < len(old.files[B])
    old.unreadable_from[B] = first
    assert old.read(B, 0, first) == line(5, 0, OTHER, "b1", 1)
    before = shown(app)
    assert app.change_folder(NEW) == RESTART
    assert sorted(new.files) == [app.own, C] and new.created == [app.own, C]
    assert files(new) == {name: files(old)[name] for name in (app.own, C)}
    again = d.start()
    assert shown(again) == before and has(again, "b1") and has(again, "b2")
    # One byte short of its end is not its end either.
    d, app, task = device(new_app)
    d.folder.unreadable_from[C] = len(d.folder.files[C]) - 1
    assert app.change_folder(NEW) == RESTART
    assert sorted(d.disk.folders[NEW].files) == [app.own, B]


def test_what_was_written_is_left_when_a_copy_fails(new_app=App):
    # covers: 3.10
    # "what was written to `F` so far, an incomplete copy included, is
    # left there": the own log was copied, the copy of B is torn.
    d, app, task = device(new_app)
    old = d.folder

    class TearsTheSecond(Noting):
        appends = 0

        def append(self, name, data):
            self.appends += 1
            if self.appends == 2:
                self.tear_append = 7
            super().append(name, data)

    new = d.disk.folders[NEW] = TearsTheSecond()
    assert app.change_folder(NEW) == CANNOT_USE
    assert files(new) == {app.own: files(old)[app.own], B: files(old)[B][:7]}
    assert app.exit is None and app.folder_path == HOME


def test_writing_a_copy_fails(new_app=App):
    # covers: 3.10
    for fault in ("append", "flush", "short write"):
        d, app, task = device(new_app)
        new = d.disk.folders[NEW]
        if fault == "append":
            new.fail_append = 1
        elif fault == "flush":
            new.fail_flush = 1
        else:
            new.tear_append = 3
        logs = dict(app.store.logs)
        assert app.change_folder(NEW) == CANNOT_USE, fault
        # The current folder stays in use.
        assert app.exit is None and app.folder_path == HOME, fault
        assert d.private.get("folder") == HOME.encode() and app.store.logs == logs, fault
        assert B not in new.files and C not in new.files, fault     # it stopped
        assert app.edit(app.now(), [(task, "len", 5)])[0] == "written", fault
        assert d.start().folder_path == HOME, fault


def test_there_and_back(new_app=App):
    # covers: 1.7, 3.10, S1
    d, app, task = device(new_app)
    home, new = d.folder, d.disk.folders[NEW]
    assert app.change_folder(NEW) == RESTART
    app = d.start()
    d.clock.advance(1000)
    assert app.edit(app.now(), [(task, "len", 20)])[0] == "written"     # in NEW
    back = d.clock.now()
    assert app.change_folder(HOME) == RESTART
    # HOME has the own log as it was; the longer one arrives as a copy.
    copy = "%s.from-%d-0.log" % (ID, back)
    assert sorted(home.files) == sorted([app.own, copy, B, C, "notes.txt"])
    assert bytes(home.files[copy]) == bytes(new.files[app.own])
    app = d.start()
    assert app.value(task, "len") == 20
    d.clock.advance(1000)
    outcome, stamp, _ = app.edit(app.now(), [(task, "prio", 2)])        # in HOME
    assert outcome == "written" and stamp[0] == d.clock.now()
    assert app.change_folder(NEW) == RESTART
    again = "%s.from-%d-0.log" % (ID, d.clock.now())
    assert sorted(new.files) == sorted([app.own, copy, again, B, C])
    app = d.start()
    assert (app.value(task, "len"), app.value(task, "prio")) == (20, 2)
    # Every line is in the folder the app is in: a rebuild loses nothing.
    before = shown(app)
    d.private.delete_cache()
    assert shown(d.start()) == before


def test_forgetting_the_positions_fails(new_app=App):
    # covers: 1.9, 3.10
    d, app, task = device(new_app)
    before = shown(app)
    d.private.fail_cache = 1
    assert app.change_folder(NEW) == RESTART
    assert d.private.cache is None and d.private.get("folder") == NEW.encode()
    again = d.start()
    assert again.exit is None and shown(again) == before and again.folder_path == NEW


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class CopiesOverAFileOfTheSameName(App):
    def _copy_name(self, target, there, name, data, now):
        if name in there:
            del target.files[name]
        return name


class LeavesOutWhatTheNewFolderHas(App):
    def _copy_name(self, target, there, name, data, now):
        return None if name in there else name


class CopiesIdenticalFilesToo(App):
    def _copy_name(self, target, there, name, data, now):
        return super()._copy_name(target, there | {name}, name, data + b"x", now) \
            if name in there else name


class UnreadableCountsAsIdentical(App):
    def _copy_name(self, target, there, name, data, now):
        if name in target.unreadable:
            return None
        return super()._copy_name(target, there, name, data, now)


class AlwaysTakesK0(App):
    def _copy_name(self, target, there, name, data, now):
        to_name = super()._copy_name(target, there, name, data, now)
        if to_name not in (None, name):
            to_name = "%s.from-%d-0.log" % (name[:16], now)
            target.files.pop(to_name, None)
        return to_name


class NamesTheCopyAfterTheWholeName(App):
    def _copy_name(self, target, there, name, data, now):
        to_name = super()._copy_name(target, there, name, data, now)
        if to_name not in (None, name):
            to_name = name[:-4] + to_name[16:]
        return to_name


class LeavesOutAnEmptyLogUnderAFromName(App):
    def _copy_name(self, target, there, name, data, now):
        to_name = super()._copy_name(target, there, name, data, now)
        return None if to_name not in (None, name) and not data else to_name


class CopiesEveryFile(App):
    def change_folder(self, path):
        result = super().change_folder(path)
        if result == RESTART:
            for name, data in self.disk.folders[HOME].files.items():
                self.disk.folders[path].files.setdefault(name, bytearray(data))
        return result


class KeepsThePositions(App):
    def change_folder(self, path):
        logs = dict(self.store.logs)
        result = super().change_folder(path)
        self.store.logs.update(logs)
        return result


class DropsTheCache(App):
    def change_folder(self, path):
        result = super().change_folder(path)
        if result == RESTART:
            self.private.delete_cache()
        return result


class DoesNotRestart(App):
    def change_folder(self, path):
        result = super().change_folder(path)
        if result == RESTART:
            self.exit = None
            self.folder_path = path
        return result


class StoresTheFolderFirst(App):
    def change_folder(self, path):
        result = super().change_folder(path)
        if result == CANNOT_USE and self.disk.exists(path):
            self.private.put("folder", path.encode("utf-8"))
        return result


class GivesUpOnAnUnreadableLog(App):
    def change_folder(self, path):
        if self.disk.exists(self.folder_path) and self._folder().unreadable:
            return CANNOT_USE
        return super().change_folder(path)


class CopiesALogAsItReadsIt(App):
    """A copy made piece by piece, as a `copy` call of the folder could."""
    def change_folder(self, path):
        if self.disk.exists(path) and self.disk.exists(self.folder_path):
            source, target = self._folder(), self.disk.folders[path]
            for name, k in source.unreadable_from.items():
                if name not in target.files and k > 0:
                    target.create(name)
                    target.append(name, source.read(name, 0, k))
        return super().change_folder(path)


class RemovesWhatItWroteWhenACopyFails(App):
    def change_folder(self, path):
        there = set(self.disk.folders[path].files) if self.disk.exists(path) else set()
        result = super().change_folder(path)
        if result == CANNOT_USE and self.disk.exists(path):
            for name in set(self.disk.folders[path].files) - there:
                del self.disk.folders[path].files[name]
        return result


class CreatesTheNewFolder(App):
    def change_folder(self, path):
        self.disk.folders.setdefault(path, FakeFolder())
        return super().change_folder(path)


class IgnoresAFailedFlush(App):
    def change_folder(self, path):
        if self.disk.exists(path):
            self.disk.folders[path].fail_flush = 0
        return super().change_folder(path)


PLANTED = [
    (CreatesTheNewFolder, test_cannot_use_this_folder),
    (StoresTheFolderFirst, test_cannot_use_this_folder),
    (CopiesEveryFile, test_change_folder_copies_the_logs_and_restarts),
    (KeepsThePositions, test_change_folder_copies_the_logs_and_restarts),
    (DoesNotRestart, test_change_folder_copies_the_logs_and_restarts),
    (CopiesOverAFileOfTheSameName, test_files_of_the_same_name),
    (LeavesOutWhatTheNewFolderHas, test_files_of_the_same_name),
    (CopiesIdenticalFilesToo, test_files_of_the_same_name),
    (AlwaysTakesK0, test_files_of_the_same_name),
    (NamesTheCopyAfterTheWholeName, test_files_of_the_same_name),
    (LeavesOutAnEmptyLogUnderAFromName, test_an_empty_log_is_copied_under_its_from_name),
    (UnreadableCountsAsIdentical, test_a_same_name_file_that_cannot_be_read),
    (GivesUpOnAnUnreadableLog, test_logs_that_cannot_be_read_are_left_out),
    (DropsTheCache, test_logs_that_cannot_be_read_are_left_out),
    (CopiesALogAsItReadsIt, test_a_log_that_cannot_be_read_to_its_end_is_left_out),
    (RemovesWhatItWroteWhenACopyFails, test_what_was_written_is_left_when_a_copy_fails),
    (IgnoresAFailedFlush, test_writing_a_copy_fails),
    (StoresTheFolderFirst, test_writing_a_copy_fails),
    (LeavesOutWhatTheNewFolderHas, test_there_and_back),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 3.10
    with pytest.raises(AssertionError):
        test(planted)
