"""The cache of the reference and the two Settings lines about it and
about the clock (SPEC.md 1.9, 1.14).

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.fakes.interfaces import CacheError, FakePrivateStorage
from harness.reference.storage import NO_LOCAL_DATA, RESTART, App, Cache
from harness.tests.storage_kit import (
    ID, OTHER, TASK, THIRD, Device, folded, line, shown, valid_lines, watched)
from harness.tests.test_storage import B, C, fields, lines_for


# ---- the cache -------------------------------------------------------------

def test_damaged_lines_skipped(new_app=App):
    # covers: 0.4, 1.9
    d = Device(new_app)
    app = d.start()
    assert app.damaged_text() is None
    good = lines_for(OTHER, 3)
    d.folder.deliver(B, good[0] + b"junk\n" + good[1])
    # 1.9: this pass starts from a cache into which nothing has been
    # read yet, so it counts (see Cache.empty).
    app.read_pass()
    assert app.damaged_text() == "1 damaged line skipped"
    # A later pass is not one that started from an empty cache.
    d.folder.deliver(B, good[0] + b"junk\n" + good[1] + b"more junk\n" + good[2])
    app.read_pass()
    assert app.store.damaged == 1 and fields(app) == ["f1", "f2", "f3"]
    assert d.start().damaged_text() == "1 damaged line skipped"     # N is kept
    d.private.delete_cache()
    app = d.start()
    assert app.damaged_text() == "2 damaged lines skipped"
    d.folder.deliver(C, b"\n" * 10)                 # ten empty lines, all invalid
    d.private.delete_cache()
    assert d.start().damaged_text() == "12 damaged lines skipped"
    d.folder.remove(B)
    d.folder.remove(C)
    d.private.delete_cache()
    assert d.start().damaged_text() is None


def test_damaged_lines_after_a_folder_change(new_app=App):
    # covers: 1.9, 3.10
    d = Device(new_app)
    app = d.start()
    d.folder.deliver(B, b"junk\njunk\n")
    app.read_pass()
    assert app.damaged_text() == "2 damaged lines skipped"
    d.disk.create("/new")
    d.folder.unreadable.add(B)                      # it is left out
    assert app.change_folder("/new") == RESTART
    assert d.private.cache.damaged == 2             # the cache is kept
    # 1.9: the cache holds no line and every pos was forgotten, so
    # the pass of the restart starts from an empty cache and counts anew
    # (see Cache.empty).
    assert d.start().damaged_text() is None


def test_cache_deleted_while_the_app_is_closed(new_app=App):
    # covers: 1.9, S1
    d = Device(new_app)
    app = d.start()
    task = app.create_task("x")
    app.set_length(task, 30)
    d.folder.deliver(B, b"".join(lines_for(OTHER, 2)))
    app.read_pass()
    before = shown(app)
    for spoil in ("missing", "unreadable", "another id"):
        if spoil == "missing":
            d.private.delete_cache()
        elif spoil == "unreadable":
            d.private.cache_unreadable = True
        else:
            other = Cache(OTHER)
            other.lines = valid_lines(line(9, 9, OTHER, "stray", 1))
            other.damaged = 7
            d.private.cache = other
        app = d.start()
        assert app.exit is None and shown(app) == before
        assert d.private.cache is app.store and app.store.install_id == ID
        assert app.damaged_text() is None
        assert app.set_length(task, 30) is None and app.create_task("y") is not None
        before = shown(app)


def test_cache_deleted_while_the_app_runs(new_app=App):
    # covers: 1.9, 1.12, S1
    # 1.9: "The cache is found missing only when the app starts (a cache
    # deleted while the app runs is noticed at the next start)".  The
    # running app goes on with the cache it has open, as a SQLite
    # connection does with a file unlinked behind it.
    d = Device(new_app)
    app = d.start()
    task = app.create_task("x")
    d.folder.deliver(B, b"".join(lines_for(OTHER, 2)))
    app.read_pass()
    kept = app.store
    d.private.delete_cache()
    d.folder.remove(B)                              # its lines are only in the cache now
    app.read_pass()
    d.clock.advance(1)
    assert app.edit(app.now(), [(task, "len", 30)])[0] == "written"
    assert app.exit is None and app.store is kept and d.private.cache is None
    assert {"f1", "f2"} <= set(fields(app))         # not rebuilt while it runs
    app = d.start()                                 # found missing at the start
    assert app.exit is None and d.private.cache is app.store and app.store is not kept
    assert not {"f1", "f2"} & set(fields(app)) and app.value(task, "len") == 30
    assert shown(app) == folded(valid_lines(d.own()))


def test_lines_only_in_the_cache_are_gone_after_a_rebuild(new_app=App):
    # covers: 1.7, 1.9
    d = Device(new_app)
    app = d.start()
    d.folder.deliver(B, b"".join(lines_for(OTHER, 2)))
    app.read_pass()
    d.folder.deliver(B, lines_for(OTHER, 1)[0])     # the log has shrunk
    for _ in range(3):
        app.read_pass()
        assert fields(app) == ["f1", "f2"]          # nothing takes a line out
    assert fields(d.start()) == ["f1", "f2"]
    d.private.delete_cache()
    assert fields(d.start()) == ["f1"]              # except deleting the cache


def test_cache_transaction_fails_in_a_read_pass(new_app=App):
    # covers: 1.9
    for good_first in range(4):
        d = Device(watched(new_app))
        app = d.start()
        d.folder.deliver(B, b"".join(lines_for(OTHER, 3)))
        old = app.store
        d.private.fail_cache, d.private.fail_cache_after = 1, good_first
        app.read_pass()
        assert app.exit is None and fields(app) == ["f1", "f2", "f3"]
        if good_first < 3:
            assert app.store is not old and d.private.cache is app.store
            assert d.private.fail_cache == 0
        assert len(app.passes()) == 2               # one last step, not two


def test_cannot_open_local_data(new_app=App):
    # covers: 1.9
    d = Device(new_app)
    app = d.start()
    d.folder.deliver(B, b"".join(lines_for(OTHER, 3)))
    d.private.fail_cache = 1000
    app.read_pass()
    assert app.exit == NO_LOCAL_DATA == "Cannot open local data"
    left = d.private.fail_cache
    app.read_pass()
    app.thirty_seconds_passed()
    assert app.edit(1, [(TASK, "len", 1)]) == ("disabled", None, [])
    assert d.private.fail_cache == left             # it does nothing any more
    # The rebuild fails at its second line.
    d.private.fail_cache = 0
    app = d.start()
    assert app.exit is None and fields(app) == ["f1", "f2", "f3"]
    d.folder.deliver(C, b"".join(lines_for(THIRD, 3, start=4)))
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    old = app.store
    app.read_pass()
    assert app.exit is None and app.store is not old

    class FailsAtFifth(FakePrivateStorage):
        """Every fifth cache transaction fails."""
        count = 0

        def commit_cache(self):
            self.count += 1
            if self.count % 5 == 0:
                raise CacheError("planned")

    d = Device(new_app)
    d.private = FailsAtFifth()
    app = d.start()                                 # 1: the empty cache
    d.folder.deliver(B, b"".join(lines_for(OTHER, 9)))
    app.read_pass()     # 2-4 lines, 5 fails, 6 new cache, 7-9 lines, 10 fails
    assert app.exit == NO_LOCAL_DATA

    # 1.9: a start with no cache is a rebuild; when its first
    # transaction fails the app exits (see App._read_pass).
    d = Device(new_app)
    d.private.fail_cache = 1
    assert d.start().exit == NO_LOCAL_DATA


# ---- 1.14 ------------------------------------------------------------------

def test_clock_warning(new_app=App):
    # covers: 1.11, 1.14
    d = Device(new_app)
    app = d.start()
    now = d.clock.now()
    assert app.clock_warning() is None
    d.folder.deliver(B, line(now + 600000, 5, OTHER, "f", 1))
    app.read_pass()
    assert app.newest_lc() == (now + 600000, 5) and app.clock_warning() is None
    d.folder.deliver(C, line(now + 600001, 0, THIRD, "f", 2))
    app.read_pass()
    assert app.clock_warning() == "A device clock looks wrong"
    d.clock.advance(1)                              # it follows the clock shown
    assert app.clock_warning() is None
    d.clock.jump_to(now - 1)
    assert app.clock_warning() == "A device clock looks wrong"
    d.clock.jump_to(-1)                             # a reading below 0 counts as 0
    assert app.clock_warning() == "A device clock looks wrong"


def test_the_clock_warning_goes_at_next_change(new_app=App):
    # covers: 1.14
    # The warning goes by itself when the clock comes within 600000 of L:
    # the screen says when, so that the shell can draw it then.
    d = Device(new_app)
    app = d.start()
    now = d.clock.now()
    d.folder.deliver(B, line(now + 700000, 0, OTHER, "f", 1))
    app.read_pass()
    assert app.screen()["next_change"] is None      # Settings is not shown
    app.press("show_view", "settings")
    shown = app.screen()
    assert shown["settings"]["clock_warning"] == "A device clock looks wrong"
    assert shown["next_change"] == now + 100000
    d.clock.jump_to(now + 100000 - 1)
    assert app.screen()["settings"]["clock_warning"] is not None
    d.clock.advance(1)
    shown = app.screen()
    assert shown["settings"]["clock_warning"] is None and shown["next_change"] is None


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class NoLock(App):
    def __init__(self, clock, rng, private, disk):
        private.release_lock()
        super().__init__(clock, rng, private, disk)


class CountsDamagedLinesInEveryPass(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data, True)


class NeverResetsTheCount(App):
    def _read_logs(self):
        saved = self.store.damaged
        complete = super()._read_logs()
        self.store.damaged = max(saved, self.store.damaged)
        return complete


class NeverCountsDamagedLines(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data, False)


class SaysLinesForOne(App):
    def damaged_text(self):
        n = self.store.damaged
        return None if n == 0 else "%d damaged lines skipped" % n


class KeepsACacheOfAnotherInstall(App):
    def _open_cache(self):
        store = self.private.cache
        if store is not None and not self.private.cache_unreadable:
            store.install_id = self.id
        return super()._open_cache()


class GivesUpAtTheFirstCacheError(App):
    def _rebuild(self):
        self.exit = NO_LOCAL_DATA


class GoesOnWhenTheRebuildFails(App):
    def _read_pass(self):
        super()._read_pass()
        if self.exit == NO_LOCAL_DATA:
            self.exit = None


class LastStepInTheFailedPassToo(App):
    def _rebuild(self):
        self.after_read_pass(self.now())
        super()._rebuild()


class NoticesADeletedCacheWhileRunning(App):
    """The reading 1.9 no longer allows: a cache deleted behind the
    running app is a failed transaction, and the cache is rebuilt at once."""
    def _transaction(self):
        if self.private.cache is not self.store:
            raise CacheError("the cache is missing")
        super()._transaction()


class NextChangeWithoutTheClockWarning(App):
    """1.14: the warning goes when the clock comes within 600000 of L;
    here the screen does not say when."""
    def next_change(self):
        saved = self.clock_warning
        self.clock_warning = lambda: None
        try:
            return super().next_change()
        finally:
            del self.clock_warning


class WarnsAtTenMinutesExactly(App):
    def clock_warning(self):
        return "A device clock looks wrong" if self.newest_lc()[0] - self.now() >= 600000 \
            else None


class WarnsByTheClockOfTheLastPass(App):
    def after_read_pass(self, now):
        self.pass_now = now
        super().after_read_pass(now)

    def clock_warning(self):
        return "A device clock looks wrong" if self.newest_lc()[0] - self.pass_now > 600000 \
            else None


PLANTED = [
    (CountsDamagedLinesInEveryPass, test_damaged_lines_skipped),
    (NeverResetsTheCount, test_damaged_lines_after_a_folder_change),
    (NeverCountsDamagedLines, test_damaged_lines_skipped),
    (SaysLinesForOne, test_damaged_lines_skipped),
    (KeepsACacheOfAnotherInstall, test_cache_deleted_while_the_app_is_closed),
    (GivesUpAtTheFirstCacheError, test_cache_transaction_fails_in_a_read_pass),
    (GoesOnWhenTheRebuildFails, test_cannot_open_local_data),
    (LastStepInTheFailedPassToo, test_cache_transaction_fails_in_a_read_pass),
    (WarnsAtTenMinutesExactly, test_clock_warning),
    (WarnsByTheClockOfTheLastPass, test_clock_warning),
    (NoticesADeletedCacheWhileRunning, test_cache_deleted_while_the_app_runs),
    (NextChangeWithoutTheClockWarning, test_the_clock_warning_goes_at_next_change),
    (WarnsAtTenMinutesExactly, test_the_clock_warning_goes_at_next_change),
]


@pytest.mark.parametrize("planted, test", PLANTED,
                         ids=[planted.__name__ for planted, _ in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.9, 1.14
    with pytest.raises(AssertionError):
        test(planted)
