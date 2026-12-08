"""Which read pass is "the read pass that rebuilds the cache" on the
reference (SPEC.md 1.9): the first one that reads a log after the cache
was deleted or found missing, whenever it runs, with its last step.

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference.storage import NO_LOCAL_DATA, App
from harness.tests.storage_kit import ID, OTHER, TASK, THIRD, Device, line
from harness.tests.test_storage import B, C, fields, lines_for

COPY = ID + ".sync-conflict-1.log"


def closed_with_two_lines(new_app):
    """A device whose app has read two lines of another install and has
    ended."""
    d = Device(new_app)
    app = d.start()
    d.folder.deliver(B, b"".join(lines_for(OTHER, 2)))
    app.read_pass()
    assert [f for f in fields(app) if f != "len"] == ["f1", "f2"]
    return d


def test_the_rebuilding_pass_may_run_later(new_app=App):
    # covers: 1.9, 1.10
    # The cache is found missing at a start that cannot use the folder: no
    # read pass runs.  The first that does run is the one that rebuilds.
    d = closed_with_two_lines(new_app)
    d.private.delete_cache()
    d.folder.available = False
    app = d.start()
    assert app.exit is None and app.unavailable and fields(app) == []
    app.thirty_seconds_passed()                     # an attempt; no read pass
    assert app.exit is None and app.unavailable
    d.folder.available = True
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    app.thirty_seconds_passed()                     # fails at its second line
    assert app.exit == NO_LOCAL_DATA
    assert app.screen() == {"exit": "Cannot open local data"}

    # Without the cache error that pass rebuilds the cache, and a cache
    # error in a later pass is met by a rebuild as usual.
    d = closed_with_two_lines(new_app)
    d.private.delete_cache()
    d.folder.available = False
    app = d.start()
    d.folder.available = True
    app.thirty_seconds_passed()
    assert app.exit is None and not app.unavailable and fields(app) == ["f1", "f2"]
    d.folder.deliver(C, b"".join(lines_for(THIRD, 2, start=3)))
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    old = app.store
    app.read_pass()
    assert app.exit is None and app.store is not old
    assert fields(app) == ["f1", "f2", "f3", "f4"]

    # A start that cannot use the folder and has its cache: the first pass
    # is no rebuild.  A cache error ends that attempt (1.10), and the
    # pass of the next attempt is the rebuild.
    d = closed_with_two_lines(new_app)
    d.folder.available = False
    app = d.start()
    assert app.exit is None and app.unavailable and fields(app) == ["f1", "f2"]
    d.folder.available = True
    d.folder.deliver(C, b"".join(lines_for(THIRD, 2, start=3)))
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    app.thirty_seconds_passed()
    assert app.exit is None and app.unavailable and fields(app) == []
    app.thirty_seconds_passed()
    assert app.exit is None and not app.unavailable
    assert fields(app) == ["f1", "f2", "f3", "f4"]


def test_a_pass_that_read_a_log_and_stopped_was_the_pass(new_app=App):
    # covers: 1.9, 1.10
    # 1.9 "the first read pass that reads a log": a pass that read the
    # own log and stopped at another own-id log was that pass; the next
    # one is a pass like any other.
    d = closed_with_two_lines(new_app)
    d.folder.deliver(COPY, line(5, 0, ID, "copy", 1))
    d.folder.unreadable.add(COPY)
    d.private.delete_cache()
    app = d.start()
    assert app.exit is None and app.unavailable
    d.folder.unreadable.clear()
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    app.thirty_seconds_passed()                     # ended by the error (1.10)
    assert app.exit is None and app.unavailable and fields(app) == []
    app.thirty_seconds_passed()
    assert app.exit is None and not app.unavailable
    assert fields(app) == ["copy", "f1", "f2"]


def test_a_pass_that_read_no_log_was_not_the_pass(new_app=App):
    # covers: 1.9, 1.10
    # The pass of the start stops at the own log, the first one: it has
    # read no log, so the pass that rebuilds the cache is still to come.
    d = closed_with_two_lines(new_app)
    d.private.delete_cache()
    d.folder.unreadable.add(ID + ".log")            # empty: the repair passes
    app = d.start()
    assert app.exit is None and app.unavailable and fields(app) == []
    app.thirty_seconds_passed()                     # again no log is read
    assert app.exit is None and app.unavailable
    d.folder.unreadable.clear()
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    app.thirty_seconds_passed()                     # fails at its second line
    assert app.exit == NO_LOCAL_DATA

    # Without the cache error that attempt rebuilds the cache.
    d = closed_with_two_lines(new_app)
    d.private.delete_cache()
    d.folder.unreadable.add(ID + ".log")
    app = d.start()
    d.folder.unreadable.clear()
    app.thirty_seconds_passed()
    assert app.exit is None and not app.unavailable and fields(app) == ["f1", "f2"]


def edits_in_the_last_step(new_app):
    """The app, making one edit in the last step of each read pass."""
    class Edits(new_app):
        def after_read_pass(self, now):
            super().after_read_pass(now)
            self.__dict__.setdefault("_made", []).append(
                self.edit(now, [(TASK, "len", len(self.edits) + 1)])[0])
    return Edits


def test_cache_error_in_the_last_step_of_the_rebuilding_pass(new_app=App):
    # covers: 1.9, 1.8, 1.12
    # 1.9 "its last step included": the last step is part of the pass
    # that rebuilds the cache, so the app exits.
    d = closed_with_two_lines(edits_in_the_last_step(new_app))
    assert d.app._made == ["written", "written"]
    d.private.delete_cache()
    d.private.release_lock()
    # The new cache, the two own lines and the two lines of B succeed; the
    # edit of the last step fails.
    d.private.fail_cache, d.private.fail_cache_after = 1, 5
    app = d.new_app(d.clock, d.rng, d.private, d.disk)
    assert d.private.fail_cache == 0
    assert app._made == ["rebuilt"]
    assert app.exit == NO_LOCAL_DATA
    left = len(d.folder.files[app.own])

    # In the last step of any other pass the cache is rebuilt as soon as
    # the pass has ended (1.12 step 2), and the line is read from the log.
    d = closed_with_two_lines(edits_in_the_last_step(new_app))
    app = d.app
    d.folder.deliver(C, b"".join(lines_for(THIRD, 1, start=3)))
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    old = app.store
    app.read_pass()
    assert app._made == ["written", "written", "rebuilt", "written"]
    assert app.exit is None and app.store is not old
    assert fields(app) == ["f1", "f2", "f3", "len"]
    assert len(d.folder.files[app.own]) > left


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class OnlyAPassOfTheStartRebuilds(App):
    def _open_folder(self):
        super()._open_folder()
        self._fresh = False


class EveryPassAfterAStartWithoutAFolderRebuilds(App):
    def _read_pass(self):
        if self.unavailable:
            self._fresh = True
        super()._read_pass()


class AStoppedPassWasNotThePass(App):
    def _read_pass(self):
        fresh = self._fresh
        super()._read_pass()
        if self.unavailable and self.exit is None:
            self._fresh = fresh


class TheFirstPassIsThePassWhateverItReads(App):
    """1.9 as it was read before "that reads a log"."""
    def _read_logs(self):
        if self._fresh:
            self._fresh, self._rebuilding = False, True
        return super()._read_logs()


class NeverExitsInTheRebuildingPass(App):
    def _read_pass(self):
        self._fresh = False
        super()._read_pass()


class RebuildsOnceMoreAfterTheLastStep(App):
    def after_read_pass(self, now):
        self._rebuilding = False
        super().after_read_pass(now)


class ExitsInEveryLastStep(App):
    def after_read_pass(self, now):
        self._rebuilding = True
        super().after_read_pass(now)


class TheAttemptThatDoesNotReadIsThePass(App):
    def thirty_seconds_passed(self):
        if self.unavailable:
            self._fresh = False
        super().thirty_seconds_passed()


PLANTED = [
    (OnlyAPassOfTheStartRebuilds, test_the_rebuilding_pass_may_run_later),
    (EveryPassAfterAStartWithoutAFolderRebuilds, test_the_rebuilding_pass_may_run_later),
    (TheAttemptThatDoesNotReadIsThePass, test_the_rebuilding_pass_may_run_later),
    (NeverExitsInTheRebuildingPass, test_the_rebuilding_pass_may_run_later),
    (AStoppedPassWasNotThePass, test_a_pass_that_read_a_log_and_stopped_was_the_pass),
    (TheFirstPassIsThePassWhateverItReads, test_a_pass_that_read_no_log_was_not_the_pass),
    (NeverExitsInTheRebuildingPass, test_a_pass_that_read_no_log_was_not_the_pass),
    (RebuildsOnceMoreAfterTheLastStep, test_cache_error_in_the_last_step_of_the_rebuilding_pass),
    (ExitsInEveryLastStep, test_cache_error_in_the_last_step_of_the_rebuilding_pass),
    (NeverExitsInTheRebuildingPass, test_cache_error_in_the_last_step_of_the_rebuilding_pass),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.9
    with pytest.raises(AssertionError):
        test(planted)
