"""The timer rules on the app with a real folder: the edits of 6.1-6.3 go
through 1.12 into the own log, and other installs read them from it."""

import pytest

from harness.reference.storage import App
from harness.tests.storage_kit import ID, OTHER, Device, valid_lines

M = 60_000


def two(new_app=App):
    a, b = Device(new_app, ID, 1), Device(new_app, OTHER, 2)
    a.start(), b.start()
    return a, b


def sync(src, dst):
    dst.folder.deliver(src.app.own, src.own())
    dst.app.read_pass()


def last(device):
    return valid_lines(device.own())[-1]


def test_a_newer_run_ends_the_timer_through_the_folder(new_app=App):
    # covers: 6.1, 6.3, 1.12, T2b, T6
    a, b = two(new_app)
    task = a.app.create_task("Write", a.app.today(), 0)
    a.app.start_timer(task)
    assert a.app.own_run() is not None
    start = a.clock.now()
    sync(a, b)
    for d in (a, b):
        d.clock.advance(5 * M)
    other = b.app.create_task("Read", b.app.today(), 0)
    b.app.start_timer(other)
    for d in (a, b):
        d.clock.advance(5 * M)
    size = len(a.own())
    sync(b, a)
    assert a.app.own_run() is None
    edit = last(a)
    seg = [w.value for w in edit.writes if w.field == "seg"][0]
    assert seg == {"task": task, "by": ID, "start": start, "end": start + 5 * M}
    assert len(a.own()) > size
    sync(a, b)
    assert b.app.own_run() is not None          # the newer run goes on
    assert b.app.measured_minutes(task) == 5 == a.app.measured_minutes(task)


def test_a_tick_from_another_install_ends_the_timer_at_its_done_time(new_app=App):
    # covers: 6.3, 3.4, T1, T2b
    a, b = two(new_app)
    task = a.app.create_task("Write", a.app.today(), 0)
    a.app.start_timer(task)
    start = a.clock.now()
    sync(a, b)
    for d in (a, b):
        d.clock.advance(3 * M)
    b.app.tick(task)
    for d in (a, b):
        d.clock.advance(4 * M)
    sync(b, a)
    assert a.app.own_run() is None
    seg = [w.value for w in last(a).writes if w.field == "seg"][0]
    assert seg["end"] == start + 3 * M


def test_no_timer_edit_in_folder_unavailable_mode(new_app=App):
    # covers: 1.10, 6.1
    a, _ = two(new_app)
    task = a.app.create_task("Write", a.app.today(), 0)
    a.folder.available = False
    a.app.thirty_seconds_passed()
    assert a.app.unavailable
    size = len(a.own())
    a.app.start_timer(task)
    a.folder.available = True
    assert len(a.own()) == size and a.app.own_run() is None


def test_the_snooze_is_kept_in_app_private_storage(new_app=App):
    # covers: 6.5, 1.2
    a, _ = two(new_app)
    task = a.app.create_task("Write", a.app.today(), 0)
    a.app.set_length(task, 10)
    a.app.start_timer(task)
    a.clock.advance(60 * M)
    assert a.app.question_shown()
    a.app.still_working()
    assert not a.app.question_shown()
    a.start()                                   # a new process
    assert a.app.own_run() is not None and not a.app.question_shown()


# Planted bugs (STYLE TEST-5): each must make its test fail.

class NoTimerRulesAfterAPass(App):
    def end_after_read_pass(self, now):
        pass


class SnoozeOnlyInMemory(App):
    def _stored_snooze(self):
        return self.__dict__.get("_mem")

    def _store_snooze(self, pair):
        self.__dict__["_mem"] = pair


PLANTS = [
    (NoTimerRulesAfterAPass, test_a_newer_run_ends_the_timer_through_the_folder),
    (NoTimerRulesAfterAPass, test_a_tick_from_another_install_ends_the_timer_at_its_done_time),
    (SnoozeOnlyInMemory, test_the_snooze_is_kept_in_app_private_storage),
]


@pytest.mark.parametrize("plant,test", PLANTS)
def test_planted_bugs_are_caught(plant, test):
    with pytest.raises(AssertionError):
        test(plant)
