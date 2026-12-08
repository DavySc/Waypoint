""""Folder unavailable" mode on the reference (SPEC.md 1.10): every way
in, what is disabled, the attempts and the way out.

Every test takes the app class, so that the planted bugs at the end can
be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.fakes.interfaces import FakeFolder
from harness.reference.storage import NO_LOCAL_DATA, App
from harness.tests.storage_kit import (
    ID, OTHER, TASK, Device, has, line, shown, watched)

B = OTHER + ".log"
COPY = ID + ".sync-conflict-1.log"


def started(new_app):
    """A device whose app has run once and has ended, with one task."""
    d = Device(watched(new_app))
    app = d.start()
    task = app.create_task("x")
    d.clock.advance(1)
    return d, task


# Each cause: (how the folder gets that way, how it gets well again).

def cannot_list(d):
    d.folder.available = False
    return lambda: setattr(d.folder, "available", True)


def cannot_create_default_folder(d):
    gone = d.disk.folders.pop("/private/logs")
    d.disk.fail_create = True

    def heal():
        d.disk.fail_create = False
        d.disk.folders["/private/logs"] = gone
    return heal


def cannot_create_own_log(d):
    d.folder.remove(ID + ".log")
    d.folder.read_only = True
    return lambda: setattr(d.folder, "read_only", False)


def cannot_open_own_log(d):
    d.folder.unopenable.add(ID + ".log")
    return d.folder.unopenable.clear


def cannot_write(d):
    d.folder.read_only = True
    return lambda: setattr(d.folder, "read_only", False)


def cannot_read_own_id_log(d):
    d.folder.deliver(COPY, line(5, 0, ID, "copy", 1))
    d.folder.unreadable.add(COPY)
    return d.folder.unreadable.clear


def repair_append_fails(d):
    d.folder.files[ID + ".log"] += b"half a line"
    d.folder.fail_append = 1
    return lambda: None


def repair_flush_fails(d):
    d.folder.files[ID + ".log"] += b"half a line"
    d.folder.fail_flush = 1
    return lambda: None


CAUSES = [cannot_list, cannot_create_default_folder, cannot_create_own_log,
          cannot_open_own_log, cannot_write, cannot_read_own_id_log,
          repair_append_fails, repair_flush_fails]


def test_unavailable_at_start(new_app=App):
    # covers: 1.8, 1.10
    for cause in CAUSES:
        d, task = started(new_app)
        heal = cause(d)
        app = d.start()
        why = cause.__name__
        assert app.exit is None and app.unavailable, why
        assert app.banner() == "Folder unavailable", why
        assert app.passes() == [], why              # no last step
        assert app.value(task, "title") == "x", why     # the cache as it is
        heal()
        app.thirty_seconds_passed()
        assert not app.unavailable and app.banner() is None, why
        assert len(app.passes()) == 1, why
        assert app.edit(app.now(), [(task, "len", 5)])[0] == "written", why


def test_what_is_disabled(new_app=App):
    # covers: 1.10
    d, task = started(new_app)
    heal = cannot_list(d)
    app = d.start()
    d.folder.files[B] = bytearray(line(5, 0, OTHER, "f", 1))
    files = {name: bytes(data) for name, data in d.folder.files.items()}
    before = shown(app)
    heal()                              # the folder is well, the mode is still on
    assert app.edit(app.now(), [(task, "len", 5)]) == ("disabled", None, [])
    app.set_length(task, 5)
    app.create_task("y")
    app.read_pass()                     # a file has changed: no read pass
    app.read_pass()
    assert app.unavailable and shown(app) == before and app.passes() == []
    assert {name: bytes(data) for name, data in d.folder.files.items()} == files
    app.thirty_seconds_passed()         # the attempt
    assert not app.unavailable and has(app, "f")


def test_mode_entered_while_the_app_runs(new_app=App):
    # covers: 1.7, 1.8, 1.10
    for cause in (cannot_list, cannot_read_own_id_log):
        for trigger in ("a file changed", "30 seconds"):
            d, task = started(new_app)
            app = d.start()
            heal = cause(d)
            if trigger == "a file changed":
                app.read_pass()
            else:
                app.thirty_seconds_passed()
            why = cause.__name__ + ", " + trigger
            assert app.unavailable and len(app.passes()) == 1, why
            assert app.edit(app.now(), [(task, "len", 5)])[0] == "disabled", why
            heal()
            app.thirty_seconds_passed()
            assert not app.unavailable and len(app.passes()) == 2, why
            assert app.edit(app.now(), [(task, "len", 5)])[0] == "written", why
    # By the repair that follows an edit stopped at step 2 of 1.12.
    d, task = started(new_app)
    app = d.start()
    d.folder.files[app.own] += b"half a line"
    d.folder.read_only = True
    assert app.edit(app.now(), [(task, "len", 5)])[0] == "behind"
    assert app.unavailable and len(app.passes()) == 1


def test_attempt_stops_at_its_first_failing_step(new_app=App):
    # covers: 1.10
    # The default folder cannot be created: nothing after that is done.
    d, task = started(new_app)
    heal = cannot_create_default_folder(d)
    app = d.start()
    for _ in range(3):
        app.thirty_seconds_passed()
        assert app.unavailable and app.passes() == [] and d.disk.folders == {}
    heal()

    # The repair fails: the folder is not read, though it could be.
    d, task = started(new_app)
    d.folder.files[ID + ".log"] += b"half a line"
    own = bytes(d.folder.files[ID + ".log"])
    d.folder.deliver(B, line(5, 0, OTHER, "f", 1))
    heal = cannot_write(d)
    app = d.start()
    for _ in range(3):
        app.thirty_seconds_passed()
        assert app.unavailable and app.passes() == []
        assert not has(app, "f") and d.own() == own
    heal()
    app.thirty_seconds_passed()
    assert not app.unavailable and has(app, "f")
    assert d.own() == own + b"\n" and len(app.passes()) == 1

    # The pass stops at an own-id log: what comes before it is read, what
    # comes after it is not, and the last step is not run.
    d, task = started(new_app)
    heal = cannot_read_own_id_log(d)
    app = d.start()
    d.folder.files[app.own] += line(6, 0, ID, "own", 1)
    d.folder.deliver(B, line(5, 0, OTHER, "f", 1))
    for _ in range(3):
        app.thirty_seconds_passed()
        assert app.unavailable and app.passes() == []
        assert has(app, "own") and not has(app, "f")
    heal()
    app.thirty_seconds_passed()
    assert not app.unavailable and len(app.passes()) == 1
    assert has(app, "copy") and has(app, "f")

    # The folder cannot be listed.
    d, task = started(new_app)
    heal = cannot_list(d)
    app = d.start()
    for _ in range(3):
        app.thirty_seconds_passed()
        assert app.unavailable and app.passes() == []


def test_attempt_ended_by_a_cache_error(new_app=App):
    # covers: 1.9, 1.10
    # An attempt's read pass meets a cache error: the cache is deleted,
    # the attempt stops there and the mode stays.  The rebuild is not run
    # at once; the read pass of the next attempt is the rebuild.
    def in_the_mode():
        d, task = started(new_app)
        heal = cannot_list(d)
        app = d.start()
        assert app.unavailable and app.value(task, "title") == "x"
        heal()
        d.folder.deliver(B, line(5, 0, OTHER, "f", 1))
        return d, app, task

    d, app, task = in_the_mode()
    old = app.store
    d.private.fail_cache = 1
    app.thirty_seconds_passed()
    assert app.exit is None and app.unavailable and app.passes() == []
    assert app.banner() == "Folder unavailable"
    assert app.store is not old and d.private.cache is app.store
    assert shown(app) == {} and app.store.empty()   # nothing was read again
    app.read_pass()                                 # a file changes: no pass
    assert app.unavailable and shown(app) == {}
    app.thirty_seconds_passed()                     # the rebuild
    assert app.exit is None and not app.unavailable and len(app.passes()) == 1
    assert app.value(task, "title") == "x" and has(app, "f")
    assert app.edit(app.now(), [(task, "len", 5)])[0] == "written"

    # The pass of the next attempt is the pass that rebuilds the cache: a
    # cache error in it ends the app.
    d, app, task = in_the_mode()
    d.private.fail_cache = 1
    app.thirty_seconds_passed()
    d.private.fail_cache, d.private.fail_cache_after = 1, 1
    app.thirty_seconds_passed()
    assert app.exit == NO_LOCAL_DATA

    # The cache cannot be created again: the app ends at once.
    d, app, task = in_the_mode()
    d.private.fail_cache = 2
    app.thirty_seconds_passed()
    assert app.exit == NO_LOCAL_DATA


def acting_in_the_last_step(new_app, behind_once=False):
    """The app, making an edit in the last step of every read pass, as the
    timer rules of 6.3 will.  `behind_once`: the first time, the own log
    has just been changed behind the app."""
    class Acting(new_app):
        def after_read_pass(self, now):
            notes = self.__dict__.setdefault("notes", [])
            notes.append("last step starts, mode %s" % ("on" if self.unavailable else "off"))
            if behind_once and len(notes) == 1:
                self._folder().files[self.own] += line(now + 9, 0, self.id, "behind", 1)
            outcome, _, _ = self.edit(now, [(TASK, "len", len(notes))])
            notes.append(outcome)
            notes.append("last step ends")
    return Acting


def test_mode_ends_before_the_last_step(new_app=App):
    # covers: 1.8, 1.10
    d = Device(new_app)
    d.start().create_task("x")
    heal = cannot_list(d)
    d.new_app = acting_in_the_last_step(new_app)
    app = d.start()
    assert app.unavailable and "notes" not in app.__dict__
    heal()
    app.thirty_seconds_passed()
    assert app.notes == ["last step starts, mode off", "written", "last step ends"]
    assert not app.unavailable and app.value(TASK, "len") == 1


def test_edit_in_the_last_step_that_stops_at_step_2(new_app=App):
    # covers: 1.8, 1.12
    d = Device(acting_in_the_last_step(new_app, behind_once=True))
    app = d.start()
    # The repair and read pass run when the read pass has ended, not
    # inside its last step.
    assert app.notes == ["last step starts, mode off", "behind", "last step ends",
                         "last step starts, mode off", "written", "last step ends"]
    assert has(app, "behind") and app.value(TASK, "len") == 4


def test_edit_in_the_last_step_that_fails(new_app=App):
    # covers: 1.9, 1.10, 1.12
    d = Device(acting_in_the_last_step(new_app))
    d.disk.create("/private/logs")
    d.disk.folders["/private/logs"].fail_append = 1
    app = d.start()
    assert app.notes == ["last step starts, mode off", "failed", "last step ends"]
    assert app.unavailable
    app.thirty_seconds_passed()
    assert app.notes[3:] == ["last step starts, mode off", "written", "last step ends"]
    # Step 6 fails: the rebuild runs when the pass has ended.
    d.private.fail_cache = 1
    app.read_pass()
    assert app.notes[6:] == ["last step starts, mode off", "rebuilt", "last step ends",
                             "last step starts, mode off", "written", "last step ends"]
    assert app.exit is None and app.value(TASK, "len") == 10


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

class NeverUnavailable(App):
    def __setattr__(self, name, value):
        super().__setattr__(name, False if name == "unavailable" else value)


class EditsInTheMode(App):
    def edit(self, now, writes):
        saved, self.unavailable = self.unavailable, False
        try:
            return super().edit(now, writes)
        finally:
            self.unavailable = self.unavailable or saved


class ReadsInTheMode(App):
    def read_pass(self):
        self.thirty_seconds_passed()


class LastStepWhenThePassStopped(App):
    def _read_pass(self):
        super()._read_pass()
        if self.unavailable:
            self.after_read_pass(self.now())


class AttemptWithoutRepair(App):
    def thirty_seconds_passed(self):
        if self.unavailable and self.exit is None:
            self._read_pass()
        else:
            super().thirty_seconds_passed()


class AttemptReadsThoughTheRepairFailed(App):
    def _repair(self):
        super()._repair()
        return True


class AttemptCreatesAnyFolder(App):
    def _open_folder(self):
        self.disk.folders.setdefault(self.folder_path, FakeFolder())
        super()._open_folder()


class ModeEndsAfterTheLastStep(App):
    def __setattr__(self, name, value):
        if name == "unavailable" and value is False and "unavailable" in self.__dict__:
            return
        super().__setattr__(name, value)
        if name == "_in_last_step" and value is False:
            super().__setattr__("unavailable", False)


class ModeNeverEnds(App):
    def _read_pass(self):
        was = self.unavailable
        super()._read_pass()
        self.unavailable = self.unavailable or was


class CatchesUpInsideTheLastStep(App):
    def _after_this(self, what):
        saved, self._in_last_step = self._in_last_step, False
        super()._after_this(what)
        self._in_last_step = saved


class RebuildsAtOnceInTheMode(App):
    """1.9 as it was before "in 'Folder unavailable' mode the rebuild is
    not run at once"."""
    def _rebuild_at_the_next_attempt(self):
        self._rebuild()


class ACacheErrorInAnAttemptIsLeftAlone(App):
    def _rebuild_at_the_next_attempt(self):
        pass


class ACacheErrorInAnAttemptEndsTheApp(App):
    def _rebuild_at_the_next_attempt(self):
        self.exit = NO_LOCAL_DATA


class ForgetsToCatchUpAfterTheLastStep(App):
    def _after_this(self, what):
        if not self._in_last_step:
            super()._after_this(what)


PLANTED = [
    (NeverUnavailable, test_unavailable_at_start),
    (ModeNeverEnds, test_unavailable_at_start),
    (LastStepWhenThePassStopped, test_unavailable_at_start),
    (AttemptWithoutRepair, test_unavailable_at_start),
    (EditsInTheMode, test_what_is_disabled),
    (ReadsInTheMode, test_what_is_disabled),
    (NeverUnavailable, test_mode_entered_while_the_app_runs),
    (AttemptReadsThoughTheRepairFailed, test_attempt_stops_at_its_first_failing_step),
    (AttemptCreatesAnyFolder, test_attempt_stops_at_its_first_failing_step),
    (RebuildsAtOnceInTheMode, test_attempt_ended_by_a_cache_error),
    (ACacheErrorInAnAttemptIsLeftAlone, test_attempt_ended_by_a_cache_error),
    (ACacheErrorInAnAttemptEndsTheApp, test_attempt_ended_by_a_cache_error),
    (ReadsInTheMode, test_attempt_ended_by_a_cache_error),
    (ModeEndsAfterTheLastStep, test_mode_ends_before_the_last_step),
    (CatchesUpInsideTheLastStep, test_edit_in_the_last_step_that_stops_at_step_2),
    (ForgetsToCatchUpAfterTheLastStep, test_edit_in_the_last_step_that_stops_at_step_2),
    (ForgetsToCatchUpAfterTheLastStep, test_edit_in_the_last_step_that_fails),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 1.8, 1.9, 1.10, 1.12
    with pytest.raises(AssertionError):
        test(planted)
