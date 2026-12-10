"""The To-do list, the parts of a day, what a card shows of start and
length, and where an undo offer is shown, on the reference: SPEC.md 4.1,
4.2, 4.4 and 7.5.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import (
    shown_groups,
    MONDAY, SUNDAY, TUESDAY, WEDNESDAY, install, later, raw, task, tid)


def place(day, part, start, at):
    return {"day": day, "part": part, "start": start, "at": at}


# ---- 4.1 -------------------------------------------------------------------

def test_todo_list_groups(new=Install):
    # covers: 4.1
    a = install(new)
    # The four priority groups are always shown, empty ones too.
    assert a.todo_list() == [("High", []), ("Medium", []), ("Low", []), ("No priority", [])]
    t1, t2, t3, t4, t5 = (task(a, n) for n in (1, 2, 3, 4, 5))
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2, t3, t4, t5])]
    later(a, a.set_priority, t2, 3)
    later(a, a.set_priority, t4, 1)
    assert a.todo_list() == [("High", [t2]), ("Medium", []), ("Low", [t4]),
                             ("No priority", [t1, t3, t5])]
    later(a, a.set_priority, t5, 2)
    later(a, a.set_priority, t1, 3)
    assert shown_groups(a.todo_list()) == [("High", [t1, t2]), ("Medium", [t5]), ("Low", [t4]),
                             ("No priority", [t3])]
    later(a, a.set_priority, t3, 2)
    assert shown_groups(a.todo_list()) == [("High", [t1, t2]), ("Medium", [t3, t5]), ("Low", [t4])]
    # A `prio` that is not allowed is 0 (1.6).
    for bad in (4, -1, "3", None):
        raw(a, t1, "prio", bad)
        assert shown_groups(a.todo_list()) == [("High", [t2]), ("Medium", [t3, t5]), ("Low", [t4]),
                                 ("No priority", [t1])]


def test_todo_list_order_in_a_group(new=Install):
    # covers: 4.1
    a = install(new)
    # Created in the order 9, 8, 7, then 2 and 1 in the same millisecond.
    t9, t8, t7 = (task(a, n) for n in (9, 8, 7))
    t2 = task(a, 2)
    a.rng.force((1).to_bytes(8, "big"))
    t1 = a.create_task("x")
    assert a.value(t1, "created") == a.value(t2, "created")
    # By `created` ascending, then id.
    assert shown_groups(a.todo_list()) == [("No priority", [t9, t8, t7, t1, t2])]
    raw(a, t9, "created", a.value(t7, "created"))
    assert shown_groups(a.todo_list()) == [("No priority", [t8, t7, t9, t1, t2])]
    # A `created` that is not allowed is 0 (1.6).
    raw(a, t2, "created", 2 ** 53)
    assert shown_groups(a.todo_list()) == [("No priority", [t2, t8, t7, t9, t1])]
    raw(a, t7, "created", "early")
    assert shown_groups(a.todo_list()) == [("No priority", [t2, t7, t8, t9, t1])]
    # The same order inside every group; nothing else moves a task.
    for t in (t2, t9, t1):
        later(a, a.set_priority, t, 2)
    later(a, a.set_title, t1, "aaa")
    later(a, a.set_length, t1, 5)
    later(a, a.tick, t2)
    assert shown_groups(a.todo_list()) == [("Medium", [t9, t1]), ("No priority", [t7, t8]), ("Done", [t2])]


def test_todo_list_holds_visible_tasks_without_a_place(new=Install):
    # covers: 4.1
    a = install(new)
    t1, t2, t3, t4 = (task(a, n) for n in (1, 2, 3, 4))
    on_a_day = task(a, 5, "x", MONDAY, 0)
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2, t3, t4])]
    later(a, a.put_on_day, t1, TUESDAY, 2)
    later(a, a.delete, t2)
    raw(a, t3, "title", "")
    raw(a, tid(6), "prio", 3)                       # a task with no title
    assert shown_groups(a.todo_list()) == [("No priority", [t4])]
    later(a, a.put_on_todo, t1)
    later(a, a.undo, t2, "deleted")
    raw(a, t3, "title", "back")
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2, t3, t4])]
    # A task ticked today stays on the list, in "Done".
    later(a, a.tick, t2)
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t3, t4]), ("Done", [t2])]
    # A `place` that is not allowed is null (1.6): the task is on the list.
    raw(a, on_a_day, "place", place(MONDAY, 1, 800, 5))
    raw(a, t4, "place", place("2026-02-30", 0, None, 5))
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t3, t4, on_a_day]), ("Done", [t2])]


def test_todo_list_done_group(new=Install):
    # covers: 4.1, 0.1
    a = install(new)                                # Monday, nine in the morning
    t1, t2, t3, t4 = (task(a, n) for n in (1, 2, 3, 4))
    later(a, a.set_priority, t4, 3)
    later(a, a.tick, t1)
    later(a, a.tick, t3)
    # The tasks not done in their groups; "Done" last, the last ticked first.
    assert shown_groups(a.todo_list()) == [("High", [t4]), ("No priority", [t2]), ("Done", [t3, t1])]
    # Ticked in the same millisecond: by id.
    raw(a, t3, "done", a.value(t1, "done"))
    assert a.todo_list()[-1] == ("Done", [t1, t3])
    # Un-ticked: back in its group, in its place.
    later(a, a.untick, t1)
    assert shown_groups(a.todo_list()) == [("High", [t4]), ("No priority", [t1, t2]), ("Done", [t3])]
    # A done task of any priority is in "Done", and only there.
    later(a, a.tick, t4)
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2]), ("Done", [t4, t3])]
    # A task on a day is not on the list, done or not.
    later(a, a.put_on_day, t4, MONDAY, 0)
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2]), ("Done", [t3])]
    # The next day: what was ticked before its start has left the list ...
    tuesday = (items.to_date(TUESDAY) - items.FIRST_DAY).days * 86_400_000
    a.clock.jump_to(tuesday)
    assert a.today_start() == tuesday
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2])]
    # ... ticked at its very start, it is on it; a millisecond before, not.
    raw(a, t1, "done", tuesday)
    raw(a, t2, "done", tuesday - 1)
    assert shown_groups(a.todo_list()) == [("Done", [t1])]
    # The task is kept: un-ticked, it is back.
    raw(a, t2, "done", None)
    assert shown_groups(a.todo_list()) == [("No priority", [t2]), ("Done", [t1])]
    # A `done` that is not allowed is null (1.6): not done.
    raw(a, t3, "done", "yesterday")
    assert shown_groups(a.todo_list()) == [("No priority", [t2, t3]), ("Done", [t1])]


def test_start_of_today_follows_the_local_date(new=Install):
    # covers: 0.1
    a = install(new)
    monday = (items.to_date(MONDAY) - items.FIRST_DAY).days * 86_400_000
    assert a.today_start() == monday
    # Two hours east of UTC, local midnight is two hours earlier.
    a.clock.utc_offset_min = 120
    assert a.today_start() == monday - 2 * 3_600_000
    # Twelve hours west: still Sunday's night there, so Sunday began 12 h after UTC midnight.
    a.clock.utc_offset_min = -12 * 60
    assert a.today_start() == monday - 86_400_000 + 12 * 3_600_000
    # A start out of range is replaced like a clock reading (0.1).
    a.clock.utc_offset_min = 0
    a.clock.jump_to(5)
    assert a.today_start() == 0


# ---- 4.2 -------------------------------------------------------------------

def test_a_day_has_four_parts(new=Install):
    # covers: 4.2
    a = install(new)
    assert a.day_parts(MONDAY) == [[], [], [], []]
    t0, t1, t2, t3 = (task(a, n, "x", MONDAY, n) for n in (0, 1, 2, 3))
    other_day = task(a, 5, "x", TUESDAY, 1)
    todo = task(a, 6)
    assert a.day_parts(MONDAY) == [[t0], [t1], [t2], [t3]]
    assert a.day_parts(TUESDAY) == [[], [other_day], [], []]
    assert a.day_parts(WEDNESDAY) == [[], [], [], []]
    # Only visible tasks.
    later(a, a.delete, t1)
    raw(a, t2, "title", "")
    assert a.day_parts(MONDAY) == [[t0], [], [], [t3]]
    # A start time decides the part (2.1).
    later(a, a.set_start, t0, 800)
    assert a.day_parts(MONDAY) == [[], [], [t0], [t3]]
    later(a, a.put_on_day, todo, MONDAY, 3)
    later(a, a.put_on_todo, t3)
    assert a.day_parts(MONDAY) == [[], [], [t0], [todo]]
    # Any day that 2.1 allows.
    later(a, a.put_on_day, t0, "1970-01-01", 2)
    later(a, a.put_on_day, t3, "9999-12-31", 0)
    assert a.day_parts("1970-01-01") == [[], [], [t0], []]
    assert a.day_parts("9999-12-31") == [[t3], [], [], []]


def test_order_inside_a_part(new=Install):
    # covers: 4.2
    a = install(new)
    ids = [task(a, n) for n in range(1, 10)]
    t1, t2, t3, t4, t5, t6, t7, t8, t9 = ids
    for t, start, at in ((t1, None, 50), (t2, None, 20), (t3, None, 20),    # no start
                         (t4, 600, 90), (t5, 540, 95), (t6, 600, 40),
                         (t7, 600, 40), (t8, 0, 99), (t9, 719, 1)):
        raw(a, t, "place", place(MONDAY, 1, start, at))
    # With a start time first: by start, then `at`, then id.  Then those
    # without: by `at`, then id.
    assert a.day_parts(MONDAY) == [[], [t8, t5, t6, t7, t4, t9, t2, t3, t1], [], []]
    # Each part on its own.
    raw(a, t6, "place", place(MONDAY, 3, 1080, 40))
    raw(a, t4, "place", place(MONDAY, 3, None, 7))
    raw(a, t1, "place", place(MONDAY, 3, None, 3))
    raw(a, t2, "place", place(MONDAY, 0, None, 9))
    raw(a, t9, "place", place(MONDAY, 0, None, 8))
    assert a.day_parts(MONDAY) == [[t9, t2], [t8, t5, t7, t3], [], [t6, t1, t4]]
    # `at` is compared as a number.
    raw(a, t1, "place", place(MONDAY, 3, None, 10))
    assert a.day_parts(MONDAY)[3] == [t6, t4, t1]


def test_done_tasks_keep_their_position(new=Install):
    # covers: 4.2
    a = install(new)
    t1, t2, t3, t4 = (task(a, n, "x", MONDAY, 1) for n in (1, 2, 3, 4))
    later(a, a.set_start, t3, 600)
    later(a, a.set_start, t4, 500)
    assert a.day_parts(MONDAY)[1] == [t4, t3, t1, t2]
    for t in (t1, t4, t3, t2):
        later(a, a.tick, t)
        assert a.day_parts(MONDAY)[1] == [t4, t3, t1, t2]
    later(a, a.untick, t1)
    assert a.day_parts(MONDAY)[1] == [t4, t3, t1, t2]
    # Nothing else changes the order either: title, length, priority.
    later(a, a.set_title, t2, "a")
    later(a, a.set_length, t2, 5)
    later(a, a.set_priority, t2, 3)
    assert a.day_parts(MONDAY)[1] == [t4, t3, t1, t2]
    # Clearing a start time keeps `at` (3.7): back to the order by `at`.
    later(a, a.set_start, t4, None)
    later(a, a.set_start, t3, None)
    assert a.day_parts(MONDAY)[1] == [t1, t2, t3, t4]
    # Being put there again is a new `at` (3.6).
    later(a, a.put_on_day, t1, TUESDAY, 1)
    later(a, a.put_on_day, t1, MONDAY, 1)
    assert a.day_parts(MONDAY)[1] == [t2, t3, t4, t1]


# ---- 4.4 -------------------------------------------------------------------

def test_card_start_and_length(new=Install):
    # covers: 4.4
    a = install(new)
    t = task(a, 1)
    assert a.card(t) == {"start": None, "len": None}
    later(a, a.set_length, t, 1)
    assert a.card(t) == {"start": None, "len": 1}
    later(a, a.put_on_day, t, MONDAY, 2)
    assert a.card(t) == {"start": None, "len": 1}
    later(a, a.set_start, t, 0)                     # midnight is a start time
    assert a.card(t) == {"start": 0, "len": 1}
    later(a, a.set_length, t, 0)
    assert a.card(t) == {"start": 0, "len": None}
    later(a, a.set_start, t, 1439)
    later(a, a.set_length, t, 1440)
    assert a.card(t) == {"start": 1439, "len": 1440}
    # A done task's card too.
    later(a, a.tick, t)
    assert a.card(t) == {"start": 1439, "len": 1440}
    later(a, a.set_start, t, None)
    assert a.card(t) == {"start": None, "len": 1440}
    # Values that are not allowed show as their defaults (1.6).
    raw(a, t, "len", 5000)
    raw(a, t, "place", place(MONDAY, 1, 900, 5))
    assert a.card(t) == {"start": None, "len": None}
    # A task that is not visible has no card.
    later(a, a.delete, t)
    assert a.card(t) is None and a.card(tid(9)) is None


# ---- 7.5: len --------------------------------------------------------------

def test_len_undo_line(new=Install):
    # covers: 7.5
    a = install(new)
    t, other = task(a, 1), task(a, 2)
    assert a.len_undo_line(t) is None
    later(a, a.set_length, t, 30)
    assert a.len_undo_line(t) == "Changed from no length · Undo"
    assert a.len_undo_line(other) is None
    for minutes, text in ((90, "30 min"), (120, "1 h 30"), (59, "2 h"), (60, "59 min"),
                          (1440, "1 h"), (0, "24 h"), (1, None)):
        later(a, a.set_length, t, minutes)
        want = "Changed from %s · Undo" % text if text else "Changed from no length · Undo"
        assert a.len_undo_line(t) == want
    # The same length again: nothing is written, the line stays.
    later(a, a.set_length, t, 1)
    assert a.len_undo_line(t) == "Changed from no length · Undo"
    # After Undo the offer is gone (7.3).
    later(a, a.undo, t, "len")
    assert a.value(t, "len") == 0 and a.len_undo_line(t) is None


def test_len_undo_line_only_while_on_offer_and_visible(new=Install):
    # covers: 7.5
    a = install(new)
    t = task(a, 1)
    later(a, a.set_length, t, 30)
    later(a, a.set_length, t, 45)
    assert a.len_undo_line(t) == "Changed from 30 min · Undo"
    # Not visible: no line.  Visible again: the line again.
    later(a, a.delete, t)
    assert a.undo_offered(t, "len") and a.len_undo_line(t) is None
    later(a, a.undo, t, "deleted")
    assert a.len_undo_line(t) == "Changed from 30 min · Undo"
    raw(a, t, "title", "")
    assert a.undo_offered(t, "len") and a.len_undo_line(t) is None
    raw(a, t, "title", "x")
    assert a.len_undo_line(t) == "Changed from 30 min · Undo"
    # Another write wins the field, with the same value: no offer (7.2).
    raw(a, t, "len", 45)
    assert a.len_undo_line(t) is None
    later(a, a.set_length, t, 50)
    assert a.len_undo_line(t) == "Changed from 45 min · Undo"
    # `before` is the effective value: 0 for a value that is not allowed.
    raw(a, t, "len", 2000)
    later(a, a.set_length, t, 10)
    assert a.len_undo_line(t) == "Changed from no length · Undo"
    # The date changes: slots are emptied (7.4).
    a.clock.advance(86_400_000)
    assert a.len_undo_line(t) is None


# ---- 7.5: place ------------------------------------------------------------

def test_moved_line(new=Install):
    # covers: 7.5
    a = install(new)
    t = task(a, 1, "Write report", MONDAY, 1)
    assert [a.moved_line(d) for d in (MONDAY, TUESDAY, None)] == [None, None, None]
    # The line is on the day the task left and names the new day.
    later(a, a.put_on_day, t, SUNDAY, 2)
    assert a.moved_line(MONDAY) == {"task": t, "text": "Moved Write report to Sunday · Undo"}
    assert a.moved_line(SUNDAY) is None and a.moved_line(None) is None
    assert a.moved_line(TUESDAY) is None
    # To the To-do list.
    later(a, a.put_on_todo, t)
    assert a.moved_line(SUNDAY) == {"task": t, "text": "Moved Write report to To-do · Undo"}
    assert a.moved_line(MONDAY) is None and a.moved_line(None) is None
    # From the To-do list: the line is on the To-do list.
    later(a, a.put_on_day, t, WEDNESDAY, 0)
    assert a.moved_line(None) == {"task": t, "text": "Moved Write report to Wednesday · Undo"}
    assert a.moved_line(WEDNESDAY) is None and a.moved_line(SUNDAY) is None
    # The title as it is now.
    later(a, a.set_title, t, "Read")
    assert a.moved_line(None)["text"] == "Moved Read to Wednesday · Undo"
    # A change inside the day empties the slot (7.1): no line.
    later(a, a.put_on_day, t, WEDNESDAY, 3)
    assert [a.moved_line(d) for d in (None, WEDNESDAY, SUNDAY, MONDAY)] == [None] * 4
    # Undo takes the line away.
    later(a, a.put_on_day, t, "2026-12-11", 1)
    assert a.moved_line(WEDNESDAY)["text"] == "Moved Read to Friday · Undo"
    later(a, a.undo, t, "place")
    assert a.moved_line(WEDNESDAY) is None and a.value(t, "place")["day"] == WEDNESDAY


def test_moved_line_of_the_move_button(new=Install):
    # covers: 7.5
    a = install(new)
    t = task(a, 1, "big", MONDAY, 1)
    later(a, a.set_length, t, 600)
    later(a, a.move, t, MONDAY)
    assert a.moved_line(MONDAY) == {"task": t, "text": "Moved big to Tuesday · Undo"}


def test_moved_line_shows_the_newest_offer_for_that_day(new=Install):
    # covers: 7.5
    a = install(new)
    t3, t2, t1 = (task(a, n, "task %d" % n, MONDAY, 1) for n in (3, 2, 1))
    todo = task(a, 4, "four")
    later(a, a.put_on_day, t1, TUESDAY, 1)
    later(a, a.put_on_day, t3, WEDNESDAY, 1)
    later(a, a.put_on_day, t2, SUNDAY, 1)
    later(a, a.put_on_day, todo, MONDAY, 0)
    # Of the three that left Monday, the one with the greatest slot stamp.
    assert a.moved_line(MONDAY) == {"task": t2, "text": "Moved task 2 to Sunday · Undo"}
    assert a.moved_line(None) == {"task": todo, "text": "Moved four to Monday · Undo"}
    # A task that is not visible has no line; the next one shows.
    later(a, a.delete, t2)
    assert a.undo_offered(t2, "place")
    assert a.moved_line(MONDAY) == {"task": t3, "text": "Moved task 3 to Wednesday · Undo"}
    later(a, a.undo, t2, "deleted")
    assert a.moved_line(MONDAY)["task"] == t2
    # An offer that is gone (7.2) has no line.
    raw(a, t2, "place", a.value(t2, "place"))
    assert not a.undo_offered(t2, "place")
    assert a.moved_line(MONDAY)["task"] == t3
    later(a, a.undo, t3, "place")
    assert a.moved_line(MONDAY) == {"task": t1, "text": "Moved task 1 to Tuesday · Undo"}
    # A task that moves on: the line goes to the day it left last.
    later(a, a.put_on_day, t1, WEDNESDAY, 1)
    assert a.moved_line(MONDAY) is None
    assert a.moved_line(TUESDAY) == {"task": t1, "text": "Moved task 1 to Wednesday · Undo"}
    a.clock.advance(86_400_000)                     # 7.4
    assert a.moved_line(TUESDAY) is None and a.moved_line(None) is None


# ---- 7.5: deleted ----------------------------------------------------------

def test_deleted_line(new=Install):
    # covers: 7.5
    a = install(new)
    t1, t2, t3 = (task(a, n, "task %d" % n) for n in (3, 2, 1))
    assert a.deleted_line() is None
    later(a, a.delete, t2)
    assert a.deleted_line() == {"task": t2, "text": "Deleted task 2 · Undo"}
    # The delete with the greatest slot stamp.
    later(a, a.delete, t3)
    later(a, a.delete, t1)
    assert a.deleted_line() == {"task": t1, "text": "Deleted task 3 · Undo"}
    later(a, a.undo, t1, "deleted")
    assert a.visible(t1)
    assert a.deleted_line() == {"task": t3, "text": "Deleted task 1 · Undo"}
    # 7.5 "the delete on offer": a delete that is no longer on offer is passed over.
    raw(a, t3, "deleted", True)
    assert not a.undo_offered(t3, "deleted")
    assert a.deleted_line() == {"task": t2, "text": "Deleted task 2 · Undo"}
    # The effective title, as it is now; "" when it is not allowed.
    raw(a, t2, "title", "renamed elsewhere")
    assert a.deleted_line()["text"] == "Deleted renamed elsewhere · Undo"
    raw(a, t2, "title", " not allowed ")
    assert a.deleted_line() == {"task": t2, "text": "Deleted  · Undo"}
    # The Undo of a delete (un-deleting) is not a delete: no line for it.
    later(a, a.undo, t2, "deleted")
    assert a.deleted_line() is None
    # The date changes: slots are emptied (7.4).
    later(a, a.delete, t1)
    assert a.deleted_line()["task"] == t1
    a.clock.advance(86_400_000)
    assert a.deleted_line() is None


def test_deleted_line_only_when_before_is_false(new=Install):
    # covers: 7.5
    a = install(new)
    t = task(a, 1)
    later(a, a.delete, t)
    stamp = a.entry(t, "deleted")
    assert a._slots()[t, "deleted"] == (False, True, stamp)
    assert a.deleted_line() is not None
    # No action of section 3 fills a `deleted` slot with any other
    # `before`; the slot is set by hand here to reach the condition.
    a._slots()[t, "deleted"] = (True, True, stamp)
    assert a.undo_offered(t, "deleted") and a.deleted_line() is None


# ---- on the reference with a folder ----------------------------------------

TESTS = [test_todo_list_groups, test_todo_list_order_in_a_group,
         test_todo_list_holds_visible_tasks_without_a_place, test_todo_list_done_group,
         test_start_of_today_follows_the_local_date, test_a_day_has_four_parts,
         test_order_inside_a_part, test_done_tasks_keep_their_position,
         test_card_start_and_length, test_len_undo_line,
         test_len_undo_line_only_while_on_offer_and_visible, test_moved_line,
         test_moved_line_of_the_move_button,
         test_moved_line_shows_the_newest_offer_for_that_day, test_deleted_line,
         test_deleted_line_only_when_before_is_false]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 4.1, 4.2, 4.4, 7.5
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class _Todo(Install):
    """todo_list again, with places to plant a bug."""
    groups = ((3, "High"), (2, "Medium"), (1, "Low"), (0, "No priority"))
    show_empty = True
    show_empty_done = False
    done_heading = "Done"
    done_first = False

    def listed(self, task):
        return self.visible(task) and self.value(task, "place") is None

    def prio(self, task):
        return self.value(task, "prio")

    def order(self, task):
        return (self.value(task, "created"), task.encode())

    def is_done(self, task):
        return self.value(task, "done") is not None

    def since(self):
        return self.today_start()

    def done_order(self, task):
        return (-self.value(task, "done"), task.encode())

    def todo_list(self):
        out = []
        for prio, heading in self.groups:
            group = sorted((t for t in self.task_ids()
                            if self.listed(t) and not self.is_done(t) and self.prio(t) == prio),
                           key=self.order)
            if group or self.show_empty:
                out.append((heading, group))
        done = sorted((t for t in self.task_ids() if self.listed(t) and self.is_done(t)
                       and self.value(t, "done") >= self.since()), key=self.done_order)
        if done or self.show_empty_done:
            out.insert(0, (self.done_heading, done)) if self.done_first else \
                out.append((self.done_heading, done))
        return out


class TodoLowFirst(_Todo):
    groups = _Todo.groups[::-1]


class TodoNoneBeforeLow(_Todo):
    groups = ((3, "High"), (2, "Medium"), (0, "No priority"), (1, "Low"))


class TodoHeadingNone(_Todo):
    groups = ((3, "High"), (2, "Medium"), (1, "Low"), (0, "None"))


class TodoHeadingsLowercase(_Todo):
    groups = ((3, "high"), (2, "medium"), (1, "low"), (0, "no priority"))


class TodoHidesEmptyGroups(_Todo):
    show_empty = False


class TodoShowsAnEmptyDoneGroup(_Todo):
    show_empty_done = True


class TodoRawPriority(_Todo):
    def prio(self, task):
        entry = self.cache().get((task, "prio"))
        value = entry[1].value if entry else 0
        return 3 if value == 4 else self.value(task, "prio")


class TodoNewestFirst(_Todo):
    def order(self, task):
        return (-self.value(task, "created"), task.encode())


class TodoByIdOnly(_Todo):
    def order(self, task):
        return task.encode()


class TodoByCreatedOnly(_Todo):
    def todo_list(self):
        # A stable sort over the ids in descending order.
        out = []
        for heading, group in super().todo_list():
            group = sorted(sorted(group, reverse=True),
                           key=lambda t: self.value(t, "created"))
            out.append((heading, group))
        return out


class TodoByTitle(_Todo):
    def order(self, task):
        return (self.value(task, "title"), self.value(task, "created"), task.encode())


class TodoDoneStaysInItsGroup(_Todo):
    def is_done(self, task):
        return False


class TodoDoneOldestFirst(_Todo):
    def done_order(self, task):
        return (self.value(task, "done"), task.encode())


class TodoDoneByIdOnly(_Todo):
    def done_order(self, task):
        return task.encode()


class TodoDoneGroupFirst(_Todo):
    done_first = True


class TodoDoneHeadingLowercase(_Todo):
    done_heading = "done"


class TodoKeepsDoneForever(_Todo):
    def since(self):
        return 0


class TodoDoneForADayFromNow(_Todo):
    def since(self):
        return self.now() - 86_400_000


class TodoDoneAfterTheStart(_Todo):
    def todo_list(self):
        out = super().todo_list()
        if out and out[-1][0] == "Done":
            kept = [t for t in out[-1][1] if self.value(t, "done") > self.since()]
            out = out[:-1] + ([("Done", kept)] if kept else [])
        return out


class TodoHidesDone(_Todo):
    def listed(self, task):
        return super().listed(task) and self.value(task, "done") is None


class TodoRawCreated(_Todo):
    def order(self, task):
        entry = self.cache().get((task, "created"))
        value = entry[1].value if entry and isinstance(entry[1].value, int) else 0
        return (value, task.encode())


class TodoShowsDeleted(_Todo):
    def listed(self, task):
        return self.value(task, "title") != "" and self.value(task, "place") is None


class TodoShowsUntitled(_Todo):
    def listed(self, task):
        return not self.value(task, "deleted") and self.value(task, "place") is None


class TodoShowsPlacedTasks(_Todo):
    def listed(self, task):
        return self.visible(task)


class TodoFromTheRawPlace(_Todo):
    def listed(self, task):
        entry = self.cache().get((task, "place"))
        return self.visible(task) and (entry is None or entry[1].value is None)


class _Day(Install):
    """day_parts again, with places to plant a bug."""
    def shown(self, day):
        return self.tasks_on(day)

    def part(self, task):
        return self.value(task, "place")["part"]

    def order(self, task):
        place = self.value(task, "place")
        if place["start"] is not None:
            return (0, place["start"], place["at"], task.encode())
        return (1, 0, place["at"], task.encode())

    def day_parts(self, day):
        parts = [[], [], [], []]
        for task in self.shown(day):
            parts[self.part(task)].append(task)
        return [sorted(part, key=self.order) for part in parts]


def day_order(key):
    class DayOrder(_Day):
        def order(self, task):
            return key(self, task, self.value(task, "place"))
    return DayOrder


def _neg(task):
    return [-b for b in task.encode()]


WithoutAStartFirst = day_order(
    lambda a, t, p: (p["start"] is not None, p["start"] or 0, p["at"], t))
ByAtOnly = day_order(lambda a, t, p: (p["at"], t))
ByStartThenId = day_order(
    lambda a, t, p: (p["start"] is None, p["start"] or 0, t) if p["start"] is not None
    else (1, 0, p["at"], t))
WithoutAStartById = day_order(
    lambda a, t, p: (0, p["start"], p["at"], t) if p["start"] is not None else (1, 0, 0, t))
LatestStartFirst = day_order(
    lambda a, t, p: (0, -p["start"], p["at"], t) if p["start"] is not None
    else (1, 0, p["at"], t))
NewestAtFirst = day_order(
    lambda a, t, p: (0, p["start"], -p["at"], t) if p["start"] is not None
    else (1, 0, -p["at"], t))
NewestAtFirstWithoutAStart = day_order(
    lambda a, t, p: (0, p["start"], p["at"], t) if p["start"] is not None
    else (1, 0, -p["at"], t))
IdDescending = day_order(
    lambda a, t, p: (0, p["start"], p["at"], _neg(t)) if p["start"] is not None
    else (1, 0, p["at"], _neg(t)))
AtAsText = day_order(
    lambda a, t, p: (0, p["start"], str(p["at"]), t) if p["start"] is not None
    else (1, 0, str(p["at"]), t))
DoneTasksLast = day_order(
    lambda a, t, p: (a.value(t, "done") is not None, p["start"] is None, p["start"] or 0,
                     p["at"], t))
ByCreated = day_order(
    lambda a, t, p: (p["start"] is None, p["start"] or 0, a.value(t, "created"), t))


class DayHidesDone(_Day):
    def shown(self, day):
        return [t for t in self.tasks_on(day) if self.value(t, "done") is None]


class DayShowsEveryDay(_Day):
    def shown(self, day):
        return [t for t in self.task_ids()
                if self.visible(t) and self.value(t, "place") is not None]


class DayShowsDeleted(_Day):
    def shown(self, day):
        return [t for t in self.task_ids() if self.value(t, "title") != ""
                and (self.value(t, "place") or {}).get("day") == day]


class DayShowsUntitled(_Day):
    def shown(self, day):
        return [t for t in self.task_ids() if not self.value(t, "deleted")
                and (self.value(t, "place") or {}).get("day") == day]


class DayPartFromTheStartOnly(_Day):
    def part(self, task):
        start = self.value(task, "place")["start"]
        return 0 if start is None else items.part_of(start)


class DayPartsFromOne(_Day):
    def part(self, task):
        return (super().part(task) + 1) % 4


class DayLeavesOutEmptyParts(_Day):
    """The parts that have tasks come first: a part with no task is left
    out, and the next part shows in its place."""
    def day_parts(self, day):
        full = [part for part in super().day_parts(day) if part]
        return full + [[] for _ in range(4 - len(full))]


class _Card(Install):
    def card(self, task):
        if not self.visible(task):
            return None
        return self.shows(self.value(task, "place"), self.value(task, "len"))


class CardShowsNoLengthAsZero(_Card):
    def shows(self, place, length):
        return {"start": None if place is None else place["start"], "len": length}


class CardHidesTheLengthOfOneMinute(_Card):
    def shows(self, place, length):
        return {"start": None if place is None else place["start"],
                "len": length if length > 1 else None}


class CardHidesAStartAtMidnight(_Card):
    def shows(self, place, length):
        return {"start": (place or {}).get("start") or None,
                "len": length if length > 0 else None}


class CardShowsTheStartOfThePart(_Card):
    def shows(self, place, length):
        start = None
        if place is not None:
            start = place["start"] if place["start"] is not None else \
                (None, 0, 720, 1080)[place["part"]]
        return {"start": start, "len": length if length > 0 else None}


class CardHidesTheStartOfADoneTask(_Card):
    def shows(self, place, length):
        return {"start": None, "len": length if length > 0 else None} \
            if any(self.value(t, "done") is not None for t in self.task_ids()) else \
            {"start": None if place is None else place["start"],
             "len": length if length > 0 else None}


class CardForADeletedTask(Install):
    def card(self, task):
        place = self.value(task, "place")
        length = self.value(task, "len")
        return {"start": None if place is None else place["start"],
                "len": length if length > 0 else None}


class CardFromRawValues(Install):
    def card(self, task):
        got = super().card(task)
        entry = self.cache().get((task, "len"))
        if got is not None and entry is not None and entry[1].value == 5000:
            got["len"] = 5000
        return got


class _LenLine(Install):
    """len_undo_line again, with places to plant a bug."""
    zero = "Changed from no length · Undo"
    text = "Changed from %s · Undo"
    which = 0

    def shown(self, task):
        return self.visible(task) and self.undo_offered(task, "len")

    def len_undo_line(self, task):
        if not self.shown(task):
            return None
        n = self._slots()[task, "len"][self.which]
        return self.zero if n == 0 else self.text % items.minutes_text(n)


class LenLineZeroAsMinutes(_LenLine):
    zero = "Changed from 0 min · Undo"


class LenLineWithoutUndo(_LenLine):
    text = "Changed from %s"


class LenLineWithAHyphen(_LenLine):
    text = "Changed from %s - Undo"
    zero = "Changed from no length - Undo"


class LenLineShowsTheNewLength(_LenLine):
    which = 1


class LenLineInPlainMinutes(_LenLine):
    def len_undo_line(self, task):
        if not self.shown(task):
            return None
        n = self._slots()[task, "len"][0]
        return self.zero if n == 0 else "Changed from %d min · Undo" % n


class LenLineForAHiddenTask(_LenLine):
    def shown(self, task):
        return self.undo_offered(task, "len")


class LenLineForADeletedTaskOnly(_LenLine):
    def shown(self, task):
        return self.value(task, "title") != "" and self.undo_offered(task, "len")


class LenLineWhileTheSlotIsFull(_LenLine):
    def shown(self, task):
        return self.visible(task) and (task, "len") in self._slots()


class LenLineWhileTheValueIsTheSame(_LenLine):
    def shown(self, task):
        slot = self._slots().get((task, "len"))
        return self.visible(task) and slot is not None and self.value(task, "len") == slot[1]


class LenLineAfterMidnight(_LenLine):
    def _slots(self):
        return self._slot


class _Moved(Install):
    """moved_line again, with places to plant a bug."""
    todo = "To-do"
    text = "Moved %s to %s · Undo"
    pick = max

    def on_offer(self):
        return [(stamp, task, before, after)
                for (task, f), (before, after, stamp) in self._slots().items()
                if f == "place" and self.undo_offered(task, "place")]

    def shown(self, task):
        return self.visible(task)

    def left(self, before, after):
        return None if before is None else before["day"]

    def to(self, before, after):
        return self.todo if after is None else items.weekday(after["day"])

    def moved_line(self, day=None):
        left = [o for o in self.on_offer()
                if self.shown(o[1]) and self.left(o[2], o[3]) == day]
        if not left:
            return None
        _, task, before, after = type(self).pick(left, key=lambda o: o[0])
        return {"task": task,
                "text": self.text % (self.value(task, "title"), self.to(before, after))}


class MovedLineOnTheNewDay(_Moved):
    def left(self, before, after):
        return None if after is None else after["day"]


class MovedLineNamesTheDayLeft(_Moved):
    def to(self, before, after):
        return self.todo if before is None else items.weekday(before["day"])


class MovedLineNamesTheDate(_Moved):
    def to(self, before, after):
        return self.todo if after is None else after["day"]


class MovedLineTodoLowercase(_Moved):
    todo = "to-do"


class MovedLineTodoOneWord(_Moved):
    todo = "Todo"


class MovedLineWithoutUndo(_Moved):
    text = "Moved %s to %s"


class MovedLineWithQuotes(_Moved):
    text = "Moved \"%s\" to %s · Undo"


class MovedLineShowsTheOldestOffer(_Moved):
    pick = min


class MovedLineForAHiddenTask(_Moved):
    def shown(self, task):
        return True


class MovedLineWhileTheSlotIsFull(_Moved):
    def on_offer(self):
        return [(stamp, task, before, after)
                for (task, f), (before, after, stamp) in self._slots().items()
                if f == "place"]


class MovedLineOnEveryList(_Moved):
    def left(self, before, after):
        return self._asked

    def moved_line(self, day=None):
        self._asked = day
        return super().moved_line(day)


class MovedLineNotOnTheTodoList(_Moved):
    def moved_line(self, day=None):
        return None if day is None else super().moved_line(day)


class MovedLineByTheGreatestId(_Moved):
    def moved_line(self, day=None):
        left = [o for o in self.on_offer() if self.shown(o[1]) and self.left(o[2], o[3]) == day]
        if not left:
            return None
        _, task, before, after = max(left, key=lambda o: o[1])
        return {"task": task,
                "text": self.text % (self.value(task, "title"), self.to(before, after))}


class MovedLineKeepsTheOldTitle(_Moved):
    def moved_line(self, day=None):
        got = super().moved_line(day)
        if got is not None:
            first = [w.value for e in self.edits for w in e.writes
                     if (w.item, w.field) == (got["task"], "title")][0]
            got["text"] = self.text % (first, got["text"].split(" to ")[1][:-len(" · Undo")])
        return got


class MovedLineForAChangeInsideTheDay(Install):
    def _act(self, now, writes, creating=False):
        before = {(i, f): self.value(i, f) for i, f, _ in writes}
        outcome = super()._act(now, writes, creating)
        for item, field, value in writes:
            if field == "place" and not creating and outcome == "written":
                self._slots()[item, field] = (before[item, field], value,
                                              self.entry(item, field))
        return outcome


class MovedLineAfterMidnight(_Moved):
    def _slots(self):
        return self._slot


class _Deleted(Install):
    """deleted_line again, with places to plant a bug."""
    text = "Deleted %s · Undo"
    pick = max

    def on_offer(self):
        return [(stamp, task, before) for (task, f), (before, _, stamp)
                in self._slots().items()
                if f == "deleted" and self.undo_offered(task, "deleted")]

    def counts(self, task, before):
        return before is False

    def title(self, task):
        return self.value(task, "title")

    def deleted_line(self):
        deletes = [o for o in self.on_offer() if self.counts(o[1], o[2])]
        if not deletes:
            return None
        _, task, _ = type(self).pick(deletes, key=lambda o: o[0])
        return {"task": task, "text": self.text % self.title(task)}


class DeletedLineWithoutUndo(_Deleted):
    text = "Deleted %s"


class DeletedLineLowercase(_Deleted):
    text = "deleted %s · Undo"


class DeletedLineShowsTheOldest(_Deleted):
    pick = min


class DeletedLineOnlyForAVisibleTask(_Deleted):
    def counts(self, task, before):
        return before is False and self.visible(task)


class DeletedLineWhateverBeforeWas(_Deleted):
    def counts(self, task, before):
        return True


class DeletedLineNotForAnUntitledTask(_Deleted):
    def counts(self, task, before):
        return before is False and self.value(task, "title") != ""


class DeletedLineWithTheRawTitle(_Deleted):
    def title(self, task):
        return self.cache()[task, "title"][1].value


class DeletedLineWithTheTitleAtTheDelete(_Deleted):
    def title(self, task):
        stamp = self._slots()[task, "deleted"][2]
        return [w.value for e in self.edits if e.stamp < stamp for w in e.writes
                if (w.item, w.field) == (task, "title")][-1]


class DeletedLineWhileTheSlotIsFull(_Deleted):
    def on_offer(self):
        return [(stamp, task, before) for (task, f), (before, _, stamp)
                in self._slots().items() if f == "deleted"]


class DeletedLineOnlyWhenTheNewestIsOnOffer(_Deleted):
    """The greatest among all filled slots, not among those on offer (7.5)."""
    def on_offer(self):
        slots = [(stamp, task, before) for (task, f), (before, _, stamp)
                 in self._slots().items() if f == "deleted"]
        newest = max(slots, default=None)
        return [newest] if newest and self.undo_offered(newest[1], "deleted") else []


class DeletedLineByTheGreatestId(_Deleted):
    def deleted_line(self):
        deletes = [o for o in self.on_offer() if self.counts(o[1], o[2])]
        if not deletes:
            return None
        task = max(o[1] for o in deletes)
        return {"task": task, "text": self.text % self.title(task)}


class DeletedLineAfterMidnight(_Deleted):
    def _slots(self):
        return self._slot


for _name, _made in list(globals().items()):
    if isinstance(_made, type) and _made.__name__ == "DayOrder":
        _made.__name__ = _name

PLANTED = [
    (TodoLowFirst, test_todo_list_groups),
    (TodoNoneBeforeLow, test_todo_list_groups),
    (TodoHeadingNone, test_todo_list_groups),
    (TodoHeadingsLowercase, test_todo_list_groups),
    (TodoHidesEmptyGroups, test_todo_list_groups),
    (TodoShowsAnEmptyDoneGroup, test_todo_list_groups),
    (TodoRawPriority, test_todo_list_groups),
    (TodoNewestFirst, test_todo_list_order_in_a_group),
    (TodoByIdOnly, test_todo_list_order_in_a_group),
    (TodoByCreatedOnly, test_todo_list_order_in_a_group),
    (TodoByTitle, test_todo_list_order_in_a_group),
    (TodoDoneStaysInItsGroup, test_todo_list_order_in_a_group),
    (TodoDoneOldestFirst, test_todo_list_done_group),
    (TodoDoneByIdOnly, test_todo_list_done_group),
    (TodoDoneGroupFirst, test_todo_list_done_group),
    (TodoDoneHeadingLowercase, test_todo_list_done_group),
    (TodoKeepsDoneForever, test_todo_list_done_group),
    (TodoDoneForADayFromNow, test_todo_list_done_group),
    (TodoDoneAfterTheStart, test_todo_list_done_group),
    (TodoRawCreated, test_todo_list_order_in_a_group),
    (TodoHidesDone, test_todo_list_holds_visible_tasks_without_a_place),
    (TodoShowsDeleted, test_todo_list_holds_visible_tasks_without_a_place),
    (TodoShowsUntitled, test_todo_list_holds_visible_tasks_without_a_place),
    (TodoShowsPlacedTasks, test_todo_list_holds_visible_tasks_without_a_place),
    (TodoFromTheRawPlace, test_todo_list_holds_visible_tasks_without_a_place),
    (DayShowsEveryDay, test_a_day_has_four_parts),
    (DayShowsDeleted, test_a_day_has_four_parts),
    (DayShowsUntitled, test_a_day_has_four_parts),
    (DayPartFromTheStartOnly, test_a_day_has_four_parts),
    (DayPartsFromOne, test_a_day_has_four_parts),
    (DayLeavesOutEmptyParts, test_a_day_has_four_parts),
    (WithoutAStartFirst, test_order_inside_a_part),
    (ByAtOnly, test_order_inside_a_part),
    (ByStartThenId, test_order_inside_a_part),
    (WithoutAStartById, test_order_inside_a_part),
    (LatestStartFirst, test_order_inside_a_part),
    (NewestAtFirst, test_order_inside_a_part),
    (NewestAtFirstWithoutAStart, test_order_inside_a_part),
    (IdDescending, test_order_inside_a_part),
    (AtAsText, test_order_inside_a_part),
    (ByCreated, test_order_inside_a_part),
    (DoneTasksLast, test_done_tasks_keep_their_position),
    (DayHidesDone, test_done_tasks_keep_their_position),
    (ByCreated, test_done_tasks_keep_their_position),
    (CardShowsNoLengthAsZero, test_card_start_and_length),
    (CardHidesTheLengthOfOneMinute, test_card_start_and_length),
    (CardHidesAStartAtMidnight, test_card_start_and_length),
    (CardShowsTheStartOfThePart, test_card_start_and_length),
    (CardHidesTheStartOfADoneTask, test_card_start_and_length),
    (CardForADeletedTask, test_card_start_and_length),
    (CardFromRawValues, test_card_start_and_length),
    (LenLineZeroAsMinutes, test_len_undo_line),
    (LenLineWithoutUndo, test_len_undo_line),
    (LenLineWithAHyphen, test_len_undo_line),
    (LenLineShowsTheNewLength, test_len_undo_line),
    (LenLineInPlainMinutes, test_len_undo_line),
    (LenLineForAHiddenTask, test_len_undo_line_only_while_on_offer_and_visible),
    (LenLineForADeletedTaskOnly, test_len_undo_line_only_while_on_offer_and_visible),
    (LenLineWhileTheSlotIsFull, test_len_undo_line_only_while_on_offer_and_visible),
    (LenLineWhileTheValueIsTheSame, test_len_undo_line_only_while_on_offer_and_visible),
    (LenLineAfterMidnight, test_len_undo_line_only_while_on_offer_and_visible),
    (MovedLineOnTheNewDay, test_moved_line),
    (MovedLineNamesTheDayLeft, test_moved_line),
    (MovedLineNamesTheDate, test_moved_line),
    (MovedLineTodoLowercase, test_moved_line),
    (MovedLineTodoOneWord, test_moved_line),
    (MovedLineWithoutUndo, test_moved_line),
    (MovedLineWithQuotes, test_moved_line),
    (MovedLineOnEveryList, test_moved_line),
    (MovedLineNotOnTheTodoList, test_moved_line),
    (MovedLineKeepsTheOldTitle, test_moved_line),
    (MovedLineForAChangeInsideTheDay, test_moved_line),
    (MovedLineOnTheNewDay, test_moved_line_of_the_move_button),
    (MovedLineShowsTheOldestOffer, test_moved_line_shows_the_newest_offer_for_that_day),
    (MovedLineByTheGreatestId, test_moved_line_shows_the_newest_offer_for_that_day),
    (MovedLineForAHiddenTask, test_moved_line_shows_the_newest_offer_for_that_day),
    (MovedLineWhileTheSlotIsFull, test_moved_line_shows_the_newest_offer_for_that_day),
    (MovedLineAfterMidnight, test_moved_line_shows_the_newest_offer_for_that_day),
    (DeletedLineWithoutUndo, test_deleted_line),
    (DeletedLineLowercase, test_deleted_line),
    (DeletedLineShowsTheOldest, test_deleted_line),
    (DeletedLineOnlyForAVisibleTask, test_deleted_line),
    (DeletedLineNotForAnUntitledTask, test_deleted_line),
    (DeletedLineWithTheRawTitle, test_deleted_line),
    (DeletedLineWithTheTitleAtTheDelete, test_deleted_line),
    (DeletedLineWhileTheSlotIsFull, test_deleted_line),
    (DeletedLineOnlyWhenTheNewestIsOnOffer, test_deleted_line),
    (DeletedLineByTheGreatestId, test_deleted_line),
    (DeletedLineAfterMidnight, test_deleted_line),
    (DeletedLineWhateverBeforeWas, test_deleted_line_only_when_before_is_false),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 4.1, 4.2, 4.4, 7.5
    with pytest.raises(AssertionError):
        test(planted)
