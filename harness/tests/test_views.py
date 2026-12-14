"""The views and what is open on top of them, on the reference: SPEC.md
10.1, 10.2, section 9 with 7.4, the panel of 5.3, the task view of 10.7,
and which control is on which screen (3.5-3.8, 10.3).

Midnight is rule 9.1; its tests also name 7.4, 5.3 and 10.2, the rules
it points at.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import datetime

import pytest

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference import items
from harness.reference.fields import CREATE_STEP, TITLE, budget
from harness.reference.install import Install
from harness.reference.line import parse_line, write_line
from harness.reference.screen import MONTHS, PART_HEADINGS, date_text
from harness.reference.storage import App
from harness.reference.views import day_before
from harness.tests.lists_kit import (
    MONDAY, SUNDAY, TUESDAY, WEDNESDAY, THURSDAY, count, install, last, later, raw, step, task, tid)
from harness.tests.screen_kit import DAY, M, bare, sample, undo_line
from harness.reference.fields import TITLE as TITLE_FIELD
from harness.tests.storage_kit import ID

HOUR = 3_600_000


def on_top(a):
    """What is open on top of the view: (task of the task view, panel
    open, task of the note)."""
    shown = a.screen()
    card = shown["task"] and (shown["task"]["card"] or {"task": "a task with no card"})
    return (card and card["task"], shown["panel"] is not None,
            shown["note"] and shown["note"]["task"])


def where(a):
    shown = a.screen()
    return shown["view"], a.ui.day


def over(new):
    """An install whose Monday is 2 h over: two tasks of about 5 h each
    in the morning, both offered; and a third task, with a "usually" note
    and a start time in the evening, that is not offered."""
    a = install(new)
    for n in (100, 101, 102):
        sample(a, n, "report", 30)
    t1, t2 = task(a, 1, "One", MONDAY, 1), task(a, 2, "Two", MONDAY, 1)
    later(a, a.set_length, t1, 300)
    later(a, a.set_length, t2, 290)
    x = task(a, 3, "Report", MONDAY, 3)
    later(a, a.set_length, x, 10)
    later(a, a.set_start, x, 1200)
    assert a.day_line(MONDAY) == ("2 h over", True) and a.note(x)["tappable"]
    assert [o["task"] for o in a.offers(MONDAY)] == [t1, t2]
    return a, t1, t2, x


# ---- 10.1 ------------------------------------------------------------------

def test_start(new=Install):
    # covers: 10.1, 10.2
    a = install(new)
    shown = a.screen()
    # 10.2: the To-do list beside the day; one day (10.1).
    assert shown["view"] == "day" and shown["settings"] is None and shown["next_days"] == []
    empty = {"content": "", "enabled": True}
    assert shown["todo"] == {"moved": None, "groups": [
        {"heading": h, "cards": [], "create": empty}
        for h in ("High", "Medium", "Low", "To-do")], "suggested": []}
    assert (shown["day"]["day"], shown["day"]["weekday"], shown["day"]["date"]) == \
        (MONDAY, "Monday", "7 December 2026")
    assert on_top(a) == (None, False, None)
    a = install(new, SUNDAY)
    assert a.screen()["day"]["day"] == SUNDAY and a.screen()["day"]["weekday"] == "Sunday"


def test_start_on_the_local_date(new=Install):
    # covers: 10.1, 10.2, 0.1
    monday = (items.to_date(MONDAY) - items.FIRST_DAY).days * DAY
    for now, offset, day, weekday, date in (
            # "Today" is the device's local date.
            (monday + 23 * HOUR, 120, TUESDAY, "Tuesday", "8 December 2026"),
            (monday + HOUR, -120, "2026-12-06", "Sunday", "6 December 2026"),
            (monday + HOUR, 0, MONDAY, "Monday", "7 December 2026"),
            # A date before or after the range.
            (-5, 0, "1970-01-01", "Thursday", "1 January 1970"),
            (HOUR, -120, "1970-01-01", "Thursday", "1 January 1970"),
            (-400 * DAY, 0, "1970-01-01", "Thursday", "1 January 1970"),
            (2 ** 53 - 1, 0, "9999-12-31", "Friday", "31 December 9999")):
        a = new(ID, FakeClock(now_ms=now, utc_offset_min=offset), FakeRandom(3))
        shown = a.screen()["day"]
        assert (shown["day"], shown["weekday"], shown["date"]) == (day, weekday, date)


def test_every_start_opens_the_day_view_on_today(new=App):
    # covers: 10.1, 3.10
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.press, "show_next_day")
    later(a, a.press, "open_task", t)           # not shown on Tuesday: nothing
    later(a, a.press, "show_view", "settings")
    assert where(a) == ("settings", TUESDAY)
    # The start after the app was closed.
    a.private.release_lock()
    a = type(a)(a.clock, a.rng, a.private, a.disk)
    assert where(a) == ("day", MONDAY) and on_top(a) == (None, False, None)
    # The start after a folder change, on another day.
    a.clock.advance(2 * DAY)
    later(a, a.press, "show_view", "settings")
    assert where(a) == ("settings", MONDAY)
    a.disk.create("/new")
    assert a.press("change_folder", "/new") == "restart"
    assert a.screen() == {"exit": "restart"}
    a.private.release_lock()
    a = type(a)(a.clock, a.rng, a.private, a.disk)
    assert where(a) == ("day", WEDNESDAY) and a.folder_path == "/new"
    assert a.screen()["day"]["weekday"] == "Wednesday"


# ---- 10.2: the Day view and its day -----------------------------------------

def test_day_names(new=Install):
    # covers: 10.2, 0.1
    assert [date_text("2026-%02d-09" % m) for m in range(1, 13)] == [
        "9 January 2026", "9 February 2026", "9 March 2026", "9 April 2026",
        "9 May 2026", "9 June 2026", "9 July 2026", "9 August 2026",
        "9 September 2026", "9 October 2026", "9 November 2026", "9 December 2026"]
    for day, weekday, date in (("2026-12-07", "Monday", "7 December 2026"),
                               ("2027-01-01", "Friday", "1 January 2027"),
                               ("2028-02-29", "Tuesday", "29 February 2028"),
                               ("2026-05-31", "Sunday", "31 May 2026"),
                               ("1970-01-01", "Thursday", "1 January 1970"),
                               ("9999-12-31", "Friday", "31 December 9999")):
        a = install(new, day)
        shown = a.screen()["day"]
        assert (shown["day"], shown["weekday"], shown["date"]) == (day, weekday, date)
    a = install(new, "2026-12-31")
    later(a, a.press, "show_next_day")
    shown = a.screen()["day"]
    assert (shown["weekday"], shown["date"]) == ("Friday", "1 January 2027")


def test_previous_day_next_day_and_today(new=Install):
    # covers: 10.2
    a = install(new)
    before = []
    for control, day in (("show_next_day", TUESDAY), ("show_next_day", WEDNESDAY),
                         ("show_previous_day", TUESDAY), ("show_today", MONDAY),
                         ("show_today", MONDAY), ("show_previous_day", "2026-12-06"),
                         ("show_previous_day", "2026-12-05"), ("show_today", MONDAY)):
        later(a, a.press, control)
        assert where(a) == ("day", day) and a.screen()["day"]["day"] == day
        before.append(day)
    # No day before 1970-01-01 and none after 9999-12-31.
    a = install(new, "1970-01-02")
    for day in ("1970-01-01", "1970-01-01", "1970-01-01"):
        later(a, a.press, "show_previous_day")
        assert where(a) == ("day", day)
    later(a, a.press, "show_next_day")
    assert where(a) == ("day", "1970-01-02")
    a = install(new, "9999-12-30")
    for day in ("9999-12-31", "9999-12-31", "9999-12-31"):
        later(a, a.press, "show_next_day")
        assert where(a) == ("day", day)
    later(a, a.press, "show_previous_day")
    assert where(a) == ("day", "9999-12-30")
    assert count(a) == 0


# ---- 10.2: three days -----------------------------------------------------------

def days_shown(a):
    """The days of the screen's Day view, in order."""
    shown = a.screen()
    return [d["day"] for d in [shown["day"]] + shown["next_days"]] if shown["day"] else []


def test_three_days(new=Install):
    # covers: 10.2, 10.1, 7.5
    a = install(new)
    here = task(a, 1, "Here", MONDAY, 1)
    there = task(a, 2, "There", WEDNESDAY, 2)
    beyond = task(a, 3, "Beyond", "2026-12-10", 0)
    assert days_shown(a) == [MONDAY]                    # 10.1: one day
    for bad in ((0,), (2,), (4,), (7,), (15,), ("3",), ()):
        with pytest.raises(ValueError):
            a.press("set_day_count", *bad)
    later(a, a.press, "open_task", here)
    later(a, a.press, "set_day_count", 1)               # the number set: nothing
    assert on_top(a) == (here, False, None)
    later(a, a.press, "set_day_count", 3)               # closes the task view
    assert on_top(a) == (None, False, None)
    shown = a.screen()
    assert days_shown(a) == [MONDAY, TUESDAY, WEDNESDAY]
    third = shown["next_days"][1]
    assert (third["weekday"], third["date"]) == ("Wednesday", "9 December 2026")
    assert third["line"] == {"text": "8 h free", "colour": "plain", "tappable": False}
    assert [c["task"] for c in third["parts"][2]["cards"]] == [there]
    assert [p["heading"] for p in third["parts"]] == list(PART_HEADINGS)
    # The cards of every day shown have their controls; others none.
    later(a, a.press, "open_task", there)
    assert on_top(a) == (there, False, None)
    later(a, a.press, "open_task", beyond)
    assert on_top(a) == (there, False, None)
    # Previous and next move the first day by one, Today makes today first.
    later(a, a.press, "show_next_day")
    assert days_shown(a) == [TUESDAY, WEDNESDAY, "2026-12-10"] and on_top(a)[0] is None
    later(a, a.press, "show_today")
    assert days_shown(a) == [MONDAY, TUESDAY, WEDNESDAY]
    later(a, a.press, "show_previous_day")
    assert days_shown(a) == ["2026-12-06", MONDAY, TUESDAY]
    # The Day view keeps its number of days in the other views; their
    # controls do nothing there.
    later(a, a.press, "show_view", "todo")
    later(a, a.press, "set_day_count", 1)
    later(a, a.press, "show_view", "day")
    assert days_shown(a) == ["2026-12-06", MONDAY, TUESDAY]
    later(a, a.press, "set_day_count", 1)
    assert days_shown(a) == ["2026-12-06"]
    # Up to 9999-12-31 and no further.
    a = install(new, "9999-12-30")
    later(a, a.press, "set_day_count", 3)
    assert days_shown(a) == ["9999-12-30", "9999-12-31"]
    later(a, a.press, "show_next_day")
    assert days_shown(a) == ["9999-12-31"]
    later(a, a.press, "show_previous_day")
    later(a, a.press, "show_previous_day")
    assert days_shown(a) == ["9999-12-29", "9999-12-30", "9999-12-31"]
    assert count(a) == 0


def test_two_weeks(new=Install):
    # covers: 10.2
    a = install(new)
    last_task = task(a, 1, "Last", "2026-12-20", 3)
    beyond = task(a, 2, "Beyond", "2026-12-21", 0)
    later(a, a.press, "set_day_count", 14)
    shown = a.screen()
    days = days_shown(a)
    assert len(days) == 14 and days[:3] == [MONDAY, TUESDAY, WEDNESDAY]
    assert days[-1] == "2026-12-20"
    last_day = shown["next_days"][12]
    assert (last_day["weekday"], last_day["date"]) == ("Sunday", "20 December 2026")
    assert [c["task"] for c in last_day["parts"][3]["cards"]] == [last_task]
    later(a, a.press, "open_task", beyond)              # not shown: nothing
    assert on_top(a) == (None, False, None)
    later(a, a.press, "open_task", last_task)
    assert on_top(a) == (last_task, False, None)
    later(a, a.press, "set_day_count", 14)              # the number set: nothing
    assert on_top(a) == (last_task, False, None)
    later(a, a.press, "set_day_count", 3)               # closes the task view
    assert on_top(a) == (None, False, None) and len(days_shown(a)) == 3
    later(a, a.press, "set_day_count", 14)
    later(a, a.press, "show_next_day")
    assert days_shown(a)[-1] == "2026-12-21"
    # Up to 9999-12-31 and no further.
    a = install(new, "9999-12-28")
    later(a, a.press, "set_day_count", 14)
    assert days_shown(a) == ["9999-12-28", "9999-12-29", "9999-12-30", "9999-12-31"]
    assert count(a) == 0

def test_moved_lines_of_three_days(new=Install):
    # covers: 7.5, 10.2
    a = install(new)
    t1, t2 = task(a, 1, "One", TUESDAY, 1), task(a, 2, "Two", WEDNESDAY, 0)
    t3 = task(a, 3, "Three")
    later(a, a.press, "set_day_count", 3)
    later(a, a.press, "put_on_day", t1, WEDNESDAY, 1)
    later(a, a.press, "put_on_todo", t2)
    later(a, a.press, "put_on_day", t3, MONDAY, 3)
    shown = a.screen()
    assert [d["moved"] and d["moved"]["text"] for d in [shown["day"]] + shown["next_days"]] == \
        [None, "Moved One to Wednesday · Undo", "Moved Two to To-do · Undo"]
    assert (shown["todo"]["moved"] or {}).get("text") == "Moved Three to Monday · Undo"
    # Each line's Undo is shown, so each works.
    for t in (t1, t2, t3):
        later(a, a.undo, t, "place")
    assert (a.value(t1, "place")["day"], a.value(t2, "place")["day"],
            a.value(t3, "place")) == (TUESDAY, WEDNESDAY, None)


def test_the_panel_of_a_day(new=Install):
    # covers: 5.3, 5.6, 10.2, 0.1
    a, t1, t2, x = over(new)
    w1 = task(a, 11, "Wed one", WEDNESDAY, 2)
    later(a, a.set_length, w1, 500)
    assert [o["task"] for o in a.offers(WEDNESDAY)] == [w1]
    # A day that is not shown has no day total to tap.
    later(a, a.press, "open_panel", WEDNESDAY)
    assert on_top(a) == (None, False, None)
    later(a, a.press, "set_day_count", 3)
    shown = a.screen()
    assert [d["line"]["tappable"] for d in [shown["day"]] + shown["next_days"]] == \
        [True, False, True]
    later(a, a.press, "open_panel", TUESDAY)            # not tappable: nothing
    assert on_top(a) == (None, False, None)
    later(a, a.press, "open_panel", WEDNESDAY)
    shown = a.screen()
    assert shown["panel_day"] == WEDNESDAY and [o["task"] for o in shown["panel"]] == [w1]
    # The day total of another day opens its panel and closes this one.
    later(a, a.press, "open_task", t1)
    later(a, a.press, "open_panel", MONDAY)
    assert on_top(a) == (None, True, None) and a.screen()["panel_day"] == MONDAY
    later(a, a.press, "open_panel", MONDAY)             # its own: nothing
    later(a, a.press, "move_to_next_day", w1)           # not in this panel: nothing
    assert a.value(w1, "place")["day"] == WEDNESDAY
    later(a, a.press, "open_panel", WEDNESDAY)
    assert a.screen()["panel_day"] == WEDNESDAY
    # Move moves to the day after the panel's day.
    a.clock.advance(1)
    a.press("move_to_next_day", w1)
    assert last(a) == [(w1, "place", {"day": "2026-12-10", "part": 2, "start": None,
                                      "at": a.now()})]
    assert on_top(a) == (None, False, None)             # no offer left: it closes
    # A tap that waited names its day (0.1): the days shown moved on.
    a.press("open_panel", MONDAY)
    a.press("close_panel")
    tap = a.chosen("open_panel", MONDAY)
    later(a, a.press, "show_next_day")
    a.press(*tap)
    assert on_top(a) == (None, False, None)
    # Changing the number of days closes the panel.
    later(a, a.press, "show_previous_day")
    later(a, a.press, "open_panel")                     # the first day shown
    assert a.screen()["panel_day"] == MONDAY
    later(a, a.press, "set_day_count", 1)
    assert on_top(a) == (None, False, None)


def test_views(new=Install):
    # covers: 10.2
    a = install(new)
    later(a, a.press, "show_next_day")
    for view in ("todo", "settings", "todo", "day", "settings", "day"):
        later(a, a.press, "show_view", view)
        shown = a.screen()
        assert shown["view"] == view
        # Only the view shown is there; the Day view has the To-do list.
        assert [v for v in ("day", "todo", "settings") if shown[v] is not None] == \
            {"day": ["day", "todo"], "todo": ["todo"], "settings": ["settings"]}[view]
        # The Day view keeps the day it last showed.
        assert a.ui.day == TUESDAY
        if view == "day":
            assert shown["day"]["day"] == TUESDAY
        # The controls of the Day view are not in the other views.
        if view != "day":
            for control in ("show_next_day", "show_previous_day", "show_today"):
                later(a, a.press, control)
            assert where(a) == (view, TUESDAY)
    with pytest.raises(ValueError):
        a.press("show_view", "week")
    with pytest.raises(ValueError):
        a.press("fly")
    assert count(a) == 0


def test_the_four_parts_and_the_todo_groups(new=Install):
    # covers: 10.2, 4.1, 4.2
    a = install(new)
    assert [(p["heading"], p["cards"]) for p in a.screen()["day"]["parts"]] == \
        [("Anytime", []), ("Morning", []), ("Afternoon", []), ("Evening", [])]
    t3, t1 = task(a, 3, "evening", MONDAY, 3), task(a, 1, "morning", MONDAY, 1)
    late = task(a, 5, "late morning", MONDAY, 1)
    early = task(a, 4, "early morning", MONDAY, 1)
    later(a, a.set_start, late, 660)
    later(a, a.set_start, early, 420)
    todo = task(a, 9, "todo")
    high = task(a, 8, "high")
    later(a, a.set_priority, high, 3)
    shown = a.screen()["day"]["parts"]
    assert [p["heading"] for p in shown] == ["Anytime", "Morning", "Afternoon", "Evening"]
    assert [[c["task"] for c in p["cards"]] for p in shown] == [[], [early, late, t1], [], [t3]]
    later(a, a.press, "show_next_day")
    assert [len(p["cards"]) for p in a.screen()["day"]["parts"]] == [0, 0, 0, 0]
    later(a, a.press, "show_view", "todo")
    assert [(g["heading"], [c["task"] for c in g["cards"]])
            for g in a.screen()["todo"]["groups"]] == [("High", [high]), ("Medium", []), ("Low", []),
                                                       ("To-do", [todo])]
    later(a, a.delete, high)
    later(a, a.delete, todo)
    assert [g["cards"] for g in a.screen()["todo"]["groups"]] == [[], [], [], []]


# ---- 10.2, 10.7: the task view, the panel and a note -------------------------

def test_open_and_close_a_task_view(new=Install):
    # covers: 10.2, 10.7
    a, t1, t2, x = over(new)
    elsewhere = task(a, 9, "On Thursday", THURSDAY, 1)     # not on the glance (10.8)
    listed = task(a, 8, "On the list")
    assert on_top(a) == (None, False, None)
    # A tap on a card that is not on the screen cannot happen.
    for t in (elsewhere, tid(77)):
        later(a, a.press, "open_task", t)
        assert on_top(a) == (None, False, None)
    # The To-do list is beside the day (10.2): its cards open.
    later(a, a.press, "open_task", listed)
    assert on_top(a) == (listed, False, None)
    later(a, a.press, "close_task")
    later(a, a.press, "open_task", t1)
    assert on_top(a) == (t1, False, None) and a.screen()["task"]["card"]["title"] == "One"
    # At most one task view: another card opens its own and closes this.
    later(a, a.press, "open_task", t2)
    assert on_top(a) == (t2, False, None)
    later(a, a.press, "close_task")
    assert on_top(a) == (None, False, None)
    # Opening a task view closes the panel and an opened note.
    later(a, a.press, "open_panel")
    assert on_top(a) == (None, True, None)
    later(a, a.press, "open_task", t1)
    assert on_top(a) == (t1, False, None)
    later(a, a.press, "close_task")
    later(a, a.press, "open_note", x)
    assert on_top(a) == (None, False, x)
    later(a, a.press, "open_task", t1)
    assert on_top(a) == (t1, False, None)
    # From the To-do view too.
    later(a, a.press, "show_view", "todo")
    later(a, a.press, "open_task", elsewhere)   # not on the list nor the glance: nothing
    assert on_top(a) == (None, False, None)
    later(a, a.press, "open_task", listed)
    assert on_top(a) == (listed, False, None)
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "open_task", listed)      # Settings has no cards
    assert on_top(a) == (None, False, None)


def test_the_card_of_the_open_task_view_does_nothing(new=Install):
    # covers: 10.2
    a, t1, t2, x = over(new)
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x, True)
    a.field_changed(CREATE_STEP, "a step")
    assert on_top(a) == (x, False, x)
    # The tap that opens the task view of the task whose task view is
    # open: the note opened in it stays, and so does the create-step input.
    later(a, a.press, "open_task", x)
    assert on_top(a) == (x, False, x) and a.ui.dirty == {CREATE_STEP: "a step"}
    # Another card: the note closes with the task view it was opened in.
    later(a, a.press, "open_task", t1)
    assert on_top(a) == (t1, False, None) and a.ui.dirty == {}


def test_going_elsewhere_closes_what_is_open(new=Install):
    # covers: 10.2
    for go in (("show_next_day",), ("show_previous_day",), ("show_view", "todo"),
               ("show_view", "settings")):
        for top in ("task", "panel", "note", "note in the task view"):
            a, t1, t2, x = over(new)
            if top == "task":
                later(a, a.press, "open_task", t1)
            elif top == "panel":
                later(a, a.press, "open_panel")
            elif top == "note":
                later(a, a.press, "open_note", x)
            else:
                later(a, a.press, "open_task", x)
                later(a, a.press, "open_note", x, True)
            assert on_top(a) != (None, False, None)
            # The view and day already shown: nothing closes.
            before = on_top(a)
            later(a, a.press, "show_view", "day")
            later(a, a.press, "show_today")
            assert on_top(a) == before, (go, top)
            later(a, a.press, *go)
            assert on_top(a) == (None, False, None), (go, top)
            # Coming back does not open it again.
            later(a, a.press, "show_view", "day")
            later(a, a.press, "show_today")
            assert where(a) == ("day", MONDAY) and on_top(a) == (None, False, None)


def test_the_panel(new=Install):
    # covers: 5.3, 5.6, 10.2
    a, t1, t2, x = over(new)
    assert a.screen()["day"]["line"] == {"text": "2 h over", "colour": "amber",
                                         "tappable": True}
    assert a.screen()["panel"] is None
    later(a, a.press, "move_to_next_day", t1)   # the panel is not open: nothing
    assert a.value(t1, "place")["day"] == MONDAY
    later(a, a.press, "open_panel")
    assert [o["task"] for o in a.screen()["panel"] or ()] == [t1, t2]
    # A tap on the day total while the panel is open does nothing.
    later(a, a.press, "open_task", t1)
    later(a, a.press, "open_panel")             # closes the task view
    assert on_top(a) == (None, True, None)
    later(a, a.press, "open_panel")
    assert on_top(a) == (None, True, None)
    # Opening the panel closes an opened note; the user can close it.
    later(a, a.press, "close_panel")
    assert on_top(a) == (None, False, None)
    later(a, a.press, "close_panel")
    later(a, a.press, "open_note", x)
    later(a, a.press, "open_panel")
    assert on_top(a) == (None, True, None)
    # Move: only a task that is offered.
    later(a, a.press, "move_to_next_day", x)
    assert a.value(x, "place")["day"] == MONDAY
    a.clock.advance(1)
    a.press("move_to_next_day", t2)
    assert last(a) == [(t2, "place", {"day": TUESDAY, "part": 1, "start": None,
                                      "at": a.now()})]
    # The panel closes when no task is offered any more.
    assert a.day_line(MONDAY) == ("2 h 50 free", False)
    assert on_top(a) == (None, False, None)
    assert a.screen()["day"]["line"] == {"text": "2 h 50 free", "colour": "plain",
                                         "tappable": False}
    later(a, a.press, "open_panel")             # the day total is not tappable
    assert on_top(a) == (None, False, None)
    # It does not open again by itself.
    later(a, a.undo, t2, "place")
    assert a.screen()["day"]["line"]["tappable"] and on_top(a) == (None, False, None)
    # It stays open while a task is offered, whatever else changes.
    later(a, a.press, "open_panel")
    raw(a, t1, "len", 200)
    assert [o["task"] for o in a.screen()["panel"] or ()] == [t2, t1]
    raw(a, t2, "done", 5)
    assert [o["task"] for o in a.screen()["panel"] or ()] == [t1]
    place = a.value(t1, "place")
    raw(a, t1, "place", dict(place, start=600))
    assert a.screen()["panel"] is None and a.day_line(MONDAY)[1]    # still over
    assert a.screen()["day"]["line"] == {"text": "20 min over", "colour": "amber",
                                         "tappable": False}
    # Only the Day view has a day total.
    raw(a, t1, "place", place)
    assert a.screen()["day"]["line"]["tappable"] and a.screen()["panel"] is None
    later(a, a.press, "show_view", "todo")
    later(a, a.press, "open_panel")
    assert on_top(a) == (None, False, None)


def test_opening_a_note_closes_other_things(new=Install):
    # covers: 10.2, 8.5
    a, t1, t2, x = over(new)
    y = task(a, 4, "REPORT", MONDAY, 0)
    later(a, a.set_length, y, 100)
    # It closes the panel.
    later(a, a.press, "open_panel")
    later(a, a.press, "open_note", x)
    assert on_top(a) == (None, False, x)
    # And any other opened note: at most one is open.
    later(a, a.press, "open_note", y)
    assert on_top(a) == (None, False, y) and a.screen()["note"]["keep"] == "Keep 1 h 40"
    # And the task view, unless the note was tapped in that task view.
    later(a, a.press, "open_task", t1)
    later(a, a.press, "open_note", x)
    assert on_top(a) == (None, False, x)
    later(a, a.press, "open_task", y)
    later(a, a.press, "open_note", x)           # on its card, under the task view of y
    assert on_top(a) == (None, False, x)
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x)           # on its own card, under its task view
    assert on_top(a) == (None, False, x)
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", y, True)     # y's note is not in x's task view
    assert on_top(a) == (x, False, None)
    later(a, a.press, "open_note", x, True)
    assert on_top(a) == (x, False, x)
    # One note, wherever its text is tapped: open, a tap does nothing.
    later(a, a.press, "open_note", x)
    assert on_top(a) == (x, False, x)
    # Closing the task view closes a note opened in it.
    later(a, a.press, "close_task")
    assert on_top(a) == (None, False, None)
    # Closing the note leaves the task view.
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x, True)
    later(a, a.press, "close_note")
    assert on_top(a) == (x, False, None)


def test_the_task_view_closes_when_its_task_is_not_visible(new=Install):
    # covers: 10.7, 3.5
    a, t1, t2, x = over(new)
    later(a, a.press, "open_task", t1)
    # Whatever else happens to the task, the task view stays.
    later(a, a.press, "tick", t1)
    later(a, a.press, "put_on_day", t1, WEDNESDAY, 2)
    later(a, a.press, "put_on_todo", t1)
    raw(a, t1, "title", "Renamed")
    assert on_top(a) == (t1, False, None)
    assert a.screen()["task"]["card"]["title"] == "Renamed"
    # Deleted here: after that edit.
    later(a, a.press, "delete_task", t1)
    assert last(a) == [(t1, "deleted", True)] and on_top(a) == (None, False, None)
    assert a.screen()["deleted"] == undo_line(a, t1, "Deleted Renamed · Undo")
    # It does not open again when the task is back.
    later(a, a.press, "undo", t1, "deleted")
    assert a.visible(t1) and on_top(a) == (None, False, None)
    # Deleted or emptied of its title elsewhere: after that read pass.
    for field, value in (("deleted", True), ("title", "")):
        later(a, a.press, "open_task", t2)
        later(a, a.press, "open_note", x)       # on the card: closes the task view
        later(a, a.press, "open_task", t2)
        raw(a, t2, field, value)
        assert on_top(a) == (None, False, None)
        raw(a, t2, field, False if field == "deleted" else "Two")
        assert on_top(a) == (None, False, None)
    # A note opened in it closes with it.
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x, True)
    raw(a, x, "deleted", True)
    assert on_top(a) == (None, False, None)


# ---- which control is where ---------------------------------------------------

def test_controls_of_a_card(new=Install):
    # covers: 10.7, 10.3, 3.4, 3.6
    a = install(new)
    here = task(a, 1, "Here", MONDAY, 1)
    # Not on the glance either (10.8: today and tomorrow).
    there = task(a, 2, "There", THURSDAY, 1)
    listed = task(a, 3, "Listed")
    before = count(a)
    # The card of a task that is not on the screen has no controls (the
    # To-do list is beside the day, 10.2: `listed` is on the screen).  The
    # glance shows today's: their tick and timer are there (10.8).
    later(a, a.press, "show_view", "todo")
    for t in (here, there, tid(77)):
        if t != here:
            later(a, a.press, "tick", t)
            later(a, a.press, "untick", t)
            later(a, a.press, "start_timer", t)
        later(a, a.press, "put_on_todo", t)
        later(a, a.press, "put_on_day", t, WEDNESDAY, 0)
    later(a, a.press, "show_view", "day")
    for t in (there, tid(77)):
        later(a, a.press, "tick", t)
        later(a, a.press, "untick", t)
        later(a, a.press, "start_timer", t)
        later(a, a.press, "put_on_todo", t)
        later(a, a.press, "put_on_day", t, WEDNESDAY, 0)
    assert count(a) == before
    # The card on the screen: tick, timer, and a drag (3.6).
    a.clock.advance(1)
    a.press("start_timer", here)
    assert last(a) == [("r" + ID, "run", {"task": here, "start": a.now()})]
    a.press("start_timer", here)                # it is a Stop control now
    a.clock.advance(5 * M)
    a.press("tick", here)
    assert [w[1] for w in last(a)] == ["done", "seg", "run"]
    assert a.screen()["day"]["parts"][1]["cards"][0]["timer"] is None
    before = count(a)
    later(a, a.press, "start_timer", here)      # a done task has no timer control
    later(a, a.press, "stop_timer")
    assert count(a) == before
    later(a, a.press, "untick", here)
    assert last(a) == [(here, "done", None)]
    later(a, a.press, "put_on_day", here, MONDAY, 3)
    assert a.value(here, "place")["part"] == 3
    later(a, a.press, "put_on_todo", here)
    assert last(a) == [(here, "place", None)]
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "put_on_day", here, MONDAY, 1)    # its card is not shown
    assert a.value(here, "place") is None
    later(a, a.press, "show_view", "todo")
    later(a, a.press, "put_on_day", listed, "9999-12-31", 2)
    assert a.value(listed, "place")["day"] == "9999-12-31"
    for bad in (("put_on_day", here, "2026-02-30", 1), ("put_on_day", here, MONDAY, 4),
                ("put_on_day", here, "1969-12-31", 0), ("tick",), ("tick", here, here)):
        with pytest.raises(ValueError):
            a.press(*bad)


def test_the_stop_control_is_on_the_running_card(new=Install):
    # covers: 10.3, 6.2
    a = install(new)
    t = task(a, 1, "Here", MONDAY, 1)
    later(a, a.press, "start_timer", t)
    before = count(a)
    # The running card is on the glance in every view (10.8), with its Stop
    # control; no question is shown, so "Stop now" and "Still working"
    # cannot be tapped.
    for go in (("show_next_day",), ("show_view", "todo"), ("show_view", "settings")):
        later(a, a.press, *go)
        later(a, a.press, "stop_now")
        later(a, a.press, "still_working")
        assert a.own_run() is not None and count(a) == before and a.snooze() is None
    later(a, a.press, "stop_timer")
    assert a.own_run() is None and count(a) == before + 1
    later(a, a.press, "show_view", "day")
    later(a, a.press, "show_today")
    # A run whose task is done (another device ticked it, no read pass
    # yet: 6.3 has not ended it) has no running card and no Stop control.
    later(a, a.press, "start_timer", t)
    raw(a, t, "done", a.now())
    before = count(a)
    later(a, a.press, "stop_timer", t)
    assert count(a) == before
    later(a, a.press, "untick", t)
    later(a, a.press, "stop_timer")
    assert a.own_run() is None
    # In the task view, which shows everything the card shows.
    later(a, a.press, "open_task", t)
    later(a, a.press, "start_timer", t)
    assert a.screen()["task"]["card"]["timer"] == "stop"
    later(a, a.press, "stop_timer")
    assert a.own_run() is None and a.screen()["task"]["card"]["timer"] == "start"


def test_actions_that_had_to_wait(new=Install):
    # covers: 0.1, 0.7, 7.5, 3.8, 10.3, 8.5
    a = install(new)
    t = task(a, 1, "One", MONDAY, 1)
    u = task(a, 2, "Two", MONDAY, 1)
    # Chosen on the screen as it is, used when its turn comes; nothing
    # changed in between: it is carried out.
    tick = a.chosen("tick", t)
    a.read_pass() if isinstance(a, App) else a.refresh()
    later(a, a.press, *tick)
    assert last(a) == [(t, "done", a.now())]
    # A tick control that has become an un-tick control does not stand
    # for the same action: not carried out.
    tick = a.chosen("tick", u)
    raw(a, u, "done", a.now() - 5)
    done, before = a.value(u, "done"), count(a)
    later(a, a.press, *tick)
    assert a.value(u, "done") == done and count(a) == before
    untick = a.chosen("untick", u)
    raw(a, u, "done", None)
    later(a, a.press, *untick)
    assert a.value(u, "done") is None and count(a) == before
    # A card that is gone: not carried out.
    untick = a.chosen("untick", t)
    raw(a, t, "deleted", True)
    later(a, a.press, *untick)
    assert count(a) == before
    raw(a, t, "deleted", False)

    # "Undo" only with the same slot stamp.
    later(a, a.set_length, u, 30)
    undo = a.chosen("undo", u, "len")
    assert undo == ("undo", u, "len", a.entry(u, "len"))
    later(a, a.set_length, u, 45)               # the offer is another one now
    assert a.len_undo_line(u) == "Changed from 30 min · Undo"
    later(a, a.press, *undo)
    assert a.value(u, "len") == 45 and last(a) == [(u, "len", 45)]
    undo = a.chosen("undo", u, "len")
    later(a, a.press, *undo)
    assert a.value(u, "len") == 30 and a.len_undo_line(u) is None
    # A second tap on the same Undo had to wait for the first.
    later(a, a.set_length, u, 50)
    undo = a.chosen("undo", u, "len")
    later(a, a.press, *undo)
    before = count(a)
    later(a, a.press, *undo)
    assert count(a) == before and a.value(u, "len") == 30

    # A step move: only while the step and the step it was dropped
    # before are visible steps of the task.
    later(a, a.press, "open_task", u)
    s1, s2, s3 = step(a, 11, u, "a"), step(a, 12, u, "b"), step(a, 13, u, "c")
    move = a.chosen("move_step", s1, s3)
    later(a, a.delete_step, s3)
    before = count(a)
    later(a, a.press, *move)
    assert a.steps(u) == [s1, s2] and count(a) == before
    move = a.chosen("move_step", s1, None)
    later(a, a.delete_step, s1)
    later(a, a.press, *move)
    assert a.steps(u) == [s2] and count(a) == before + 1
    s4 = step(a, 14, u, "d")
    move = a.chosen("move_step", s4, s2)
    later(a, a.press, *move)
    assert a.steps(u) == [s4, s2]
    move = a.chosen("move_step", s4, None)
    s5 = step(a, 15, u, "e")                    # another step came: still carried out
    later(a, a.press, *move)
    assert a.steps(u) == [s2, s5, s4]

    # Stop: the Stop control of that task's card.
    later(a, a.press, "untick", t)
    later(a, a.press, "start_timer", u)
    stop = a.chosen("stop_timer")
    assert stop == ("stop_timer", u)
    later(a, a.press, "start_timer", t)         # the timer is on another task now
    later(a, a.press, *stop)
    assert (a.own_run() or {}).get("task") == t
    later(a, a.press, "stop_timer", t)
    assert a.own_run() is None

    # The commit of 0.7 comes first, also before an action that is then
    # not carried out; the test is made after it.
    later(a, a.press, "open_task", t)
    tick = a.chosen("tick", t)
    a.field_changed(TITLE_FIELD, "Renamed")
    a.clock.advance(1)
    raw(a, t, "done", a.now() - 3)
    done, before = a.value(t, "done"), count(a)
    later(a, a.press, *tick)
    assert count(a) == before + 1 and last(a) == [(t, "title", "Renamed")]
    assert a.value(t, "done") == done


def test_note_taps_that_had_to_wait(new=Install):
    # covers: 0.1, 8.5
    a, t1, t2, x = over(new)
    later(a, a.set_length, t2, 60)
    later(a, a.press, "open_note", x)
    use = a.chosen("use_usual")
    assert use == ("use_usual", x, 30)
    # Its note closes and the note of another task opens: "Use N" is of
    # another note, not carried out.
    later(a, a.set_title, t2, "report")
    later(a, a.press, "open_note", t2)
    assert a.screen()["note"]["task"] == t2
    before = count(a)
    later(a, a.press, *use)
    assert count(a) == before and a.value(x, "len") == 10 and a.value(t2, "len") == 60
    later(a, a.press, "use_usual", t2)
    assert a.value(t2, "len") == 30
    # 0.1: "a 'Use N' control (8.5) only with the same N".  The note of x
    # is closed and opened again after U became 60: the "Use 30 min" the
    # user tapped before is not carried out.
    later(a, a.press, "open_note", x)
    close, reopen, use = (a.chosen("close_note"), a.chosen("open_note", x, False),
                          a.chosen("use_usual"))
    assert close == ("close_note", x) and use == ("use_usual", x, 30)
    for n in (103, 104):
        sample(a, n, "report", 60)
    assert a.usually(x) == 60
    later(a, a.press, *close)
    later(a, a.press, *reopen)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 1 h", "keep": "Keep 10 min",
                                  "minutes": 60}
    before = count(a)
    later(a, a.press, *use)
    assert count(a) == before and a.value(x, "len") == 10 and a.screen()["note"]
    later(a, a.press, "use_usual", x, 60)
    assert a.value(x, "len") == 60 and a.screen()["note"] is None


def test_close_controls_that_had_to_wait(new=Install):
    # covers: 0.1, 8.5, 10.7
    # "a control that closes a task view or a note only if it would close
    # the same task's view or note".
    a, t1, t2, x = over(new)
    later(a, a.press, "open_task", t1)
    close = a.chosen("close_task")
    assert close == ("close_task", t1)
    later(a, a.press, "open_task", t2)          # a quick tap on another card first
    later(a, a.press, *close)
    assert on_top(a) == (t2, False, None)
    later(a, a.press, "close_task", t2)
    assert on_top(a) == (None, False, None)
    later(a, a.press, "open_note", x)
    close = a.chosen("close_note")
    assert close == ("close_note", x)
    later(a, a.set_title, t2, "report")
    later(a, a.set_length, t2, 60)
    later(a, a.press, "open_note", t2)
    later(a, a.press, *close)
    assert on_top(a)[2] == t2
    later(a, a.press, "close_note", t2)
    assert on_top(a)[2] is None
    # Nothing is closed by the close control of no view or note.
    later(a, a.press, "close_task", None)
    later(a, a.press, "close_note", None)


def test_controls_of_the_task_view(new=Install):
    # covers: 10.7, 3.3, 3.5, 3.7, 3.8
    a = install(new)
    t = task(a, 1, "Here", MONDAY, 1)
    other = task(a, 2, "Other", MONDAY, 1)
    listed = task(a, 3, "Listed")
    s1, s2, s3 = (step(a, n, t, "step %d" % n) for n in (1, 2, 3))
    # The steps of a card of the glance (10.8: today and tomorrow) can be
    # ticked from it; those of a task on Thursday cannot.
    far = task(a, 4, "Far", THURSDAY, 1)
    f1, f2 = step(a, 4, far, "far 1"), step(a, 5, far, "far 2")
    raw(a, f2, "done", True)
    before = count(a)

    def all_of_them(of, steps):
        later(a, a.press, "set_icon", of, "mail")
        later(a, a.press, "set_priority", of, 2)
        later(a, a.press, "set_start", of, 600)
        later(a, a.press, "clear_start", of)
        later(a, a.press, "tick_step", f1)
        later(a, a.press, "untick_step", f2)
        later(a, a.press, "move_step", steps[2], steps[0])
        later(a, a.press, "delete_step", steps[1])
        later(a, a.press, "delete_task", of)

    # Without the task view, and from the task view of another task,
    # these controls are not there.
    all_of_them(t, (s1, s2, s3))
    later(a, a.press, "open_task", other)
    all_of_them(t, (s1, s2, s3))
    assert count(a) == before and a.screen()["task"]["steps"] == []
    # In the task view.
    later(a, a.press, "open_task", t)
    shown = a.screen()["task"]
    assert [x["step"] for x in shown["steps"]] == [s1, s2, s3]
    assert (shown["has_start_control"], shown["start"]) == (True, None)
    later(a, a.press, "set_icon", t, "mail")
    assert last(a) == [(t, "icon", "mail")]
    later(a, a.press, "set_priority", t, 2)
    assert last(a) == [(t, "prio", 2)]
    later(a, a.press, "set_start", t, 800)
    assert a.value(t, "place")["start"] == 800 and a.value(t, "place")["part"] == 2
    assert a.screen()["task"]["start"] == 800
    later(a, a.press, "clear_start", t)
    assert a.value(t, "place")["start"] is None and a.value(t, "place")["part"] == 2
    later(a, a.press, "tick_step", s1)
    assert last(a) == [(s1, "done", True)]
    later(a, a.press, "untick_step", s1)
    assert last(a) == [(s1, "done", False)]
    later(a, a.press, "move_step", s3, s1)
    assert a.steps(t) == [s3, s1, s2]
    later(a, a.press, "delete_step", s1)
    assert [x["step"] for x in a.screen()["task"]["steps"]] == [s3, s2]
    assert a.screen()["task"]["card"]["texts"][-1]["text"] == "0/2"
    # The two controls of 3.6 work from the task view also when the card
    # is not in the view under it.
    later(a, a.press, "put_on_day", t, WEDNESDAY, 0)
    assert a.value(t, "place")["day"] == WEDNESDAY and on_top(a) == (t, False, None)
    later(a, a.press, "put_on_todo", t)
    assert a.value(t, "place") is None and on_top(a) == (t, False, None)
    # A task on the To-do list has no start-time control (3.7).
    assert a.screen()["task"]["has_start_control"] is False
    before = count(a)
    later(a, a.press, "set_start", t, 600)
    later(a, a.press, "clear_start", t)
    assert count(a) == before and a.value(t, "place") is None
    # Values the controls do not offer (3.3).
    for bad in (("set_icon", t, "star"), ("set_priority", t, 4), ("set_start", t, 1440),
                ("set_start", t, -1)):
        with pytest.raises(ValueError):
            a.press(*bad)
    later(a, a.press, "delete_task", t)
    assert not a.visible(t) and a.screen()["task"] is None
    # A card of the To-do list has its delete control too (10.7), in the
    # To-do view and beside the days; not in Settings, where it is not shown.
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "delete_task", listed)
    assert a.visible(listed)
    later(a, a.press, "show_view", "day")
    later(a, a.press, "delete_task", listed)
    assert last(a) == [(listed, "deleted", True)] and not a.visible(listed)


def test_undo_controls(new=Install):
    # covers: 7.5, 7.3, 10.2, U2
    a = install(new)
    t1, t2 = task(a, 1, "One", MONDAY, 1), task(a, 2, "Two", MONDAY, 1)
    gone = task(a, 3, "Gone", MONDAY, 1)
    later(a, a.set_length, t1, 30)
    later(a, a.put_on_day, t2, TUESDAY, 1)
    later(a, a.delete, gone)
    shown = a.screen()
    assert shown["day"]["parts"][1]["cards"][0]["len_undo"] == "Changed from no length · Undo"
    assert shown["day"]["moved"] == undo_line(a, t2, "Moved Two to Tuesday · Undo")
    assert shown["deleted"] == undo_line(a, gone, "Deleted Gone · Undo")
    # The `place` line is at the top of the day the task left, and of no
    # other; the `len` line is on the card; the `deleted` line is at the
    # bottom of every view.
    for go in (("show_next_day",), ("show_view", "todo"), ("show_view", "settings")):
        before = count(a)
        later(a, a.press, *go)
        shown = a.screen()
        assert (shown["day"] or shown["todo"] or {"moved": None})["moved"] is None
        assert shown["deleted"] == undo_line(a, gone, "Deleted Gone · Undo")
        later(a, a.press, "undo", t1, "len")
        later(a, a.press, "undo", t2, "place")
        assert count(a) == before
        later(a, a.press, "show_view", "day")
        later(a, a.press, "show_today")
    # No control for a line that is not shown.
    later(a, a.press, "undo", t2, "len")
    later(a, a.press, "undo", t1, "place")
    later(a, a.press, "undo", t1, "deleted")
    assert count(a) == before
    later(a, a.press, "undo", t2, "place")
    assert last(a)[0][:2] == (t2, "place") and a.value(t2, "place")["day"] == MONDAY
    later(a, a.press, "undo", t1, "len")
    assert last(a) == [(t1, "len", 0)]
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "undo", gone, "deleted")
    assert last(a) == [(gone, "deleted", False)]
    shown = a.screen()
    assert shown["deleted"] is None
    # The To-do list has a `place` line of its own.
    later(a, a.press, "show_view", "todo")
    listed = task(a, 4, "Listed")
    later(a, a.put_on_day, listed, SUNDAY, 0)
    assert a.screen()["todo"]["moved"] == undo_line(a, listed, "Moved Listed to Sunday · Undo")
    later(a, a.press, "undo", listed, "place")
    assert a.value(listed, "place") is None and a.screen()["todo"]["moved"] is None
    with pytest.raises(ValueError):
        a.press("undo", listed, "title")


# ---- section 9 ----------------------------------------------------------------

def test_midnight(new=Install):
    # covers: 9.1, 7.4, 5.3, 10.2, U4
    a, t1, t2, x = over(new)
    # Undo slots live 10 seconds (7.4): the changes are made just before
    # midnight, the length of t1 again too.
    a.clock.advance(DAY - a.now() % DAY - 5000)
    later(a, a.set_length, t1, 0)
    later(a, a.set_length, t1, 300)
    gone = task(a, 5, "Gone", MONDAY, 2)
    later(a, a.put_on_day, x, TUESDAY, 3)
    later(a, a.delete, gone)
    later(a, a.press, "open_panel")
    shown = a.screen()
    assert shown["day"]["moved"] == undo_line(a, x, "Moved Report to Tuesday · Undo")
    assert shown["deleted"] == undo_line(a, gone, "Deleted Gone · Undo")
    assert shown["day"]["parts"][1]["cards"][0]["len_undo"] == "Changed from no length · Undo"
    assert shown["day"]["line"]["tappable"] and len(shown["panel"]) == 2
    before = count(a)
    # One millisecond before midnight nothing has changed.
    a.clock.advance(DAY - a.now() % DAY - 1)
    assert a.today() == MONDAY and a.screen() == shown
    a.clock.advance(1)
    assert a.today() == TUESDAY
    after = a.screen()
    # No edit is made and the view does not change day.
    assert count(a) == before and where(a) == ("day", MONDAY)
    assert after["day"]["weekday"] == "Monday"
    # The undo slots are emptied.
    assert (after["day"]["moved"], after["deleted"]) == (None, None)
    assert after["day"]["parts"][1]["cards"][0]["len_undo"] is None
    for t, f in ((t1, "len"), (x, "place"), (gone, "deleted")):
        assert not a.undo_offered(t, f)
    # Everything shown is recomputed with the new "today": the offers on
    # a day now in the past go away, and the panel with them.
    assert after["day"]["line"] == {"text": "1 h 50 over", "colour": "amber",
                                    "tappable": False}
    assert after["panel"] is None
    later(a, a.press, "open_panel")
    assert a.screen()["panel"] is None
    # The slots stay empty when the clock goes back.
    a.clock.jump_to(a.now() - HOUR)
    assert a.today() == MONDAY and a.screen()["deleted"] is None
    assert a.screen()["day"]["line"]["tappable"]
    a.clock.advance(HOUR)
    # "Today" is the new day.
    later(a, a.press, "show_next_day")
    later(a, a.press, "show_next_day")
    later(a, a.press, "show_today")
    assert where(a) == ("day", TUESDAY)
    assert count(a) == before


def test_midnight_leaves_what_is_open(new=Install):
    # covers: 9.1, 0.7, 10.2
    a, t1, t2, x = over(new)
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x, True)
    a.field_changed(CREATE_STEP, "a step")
    a.field_changed(TITLE, "New title")
    a.clock.advance(DAY)
    assert on_top(a) == (x, False, x)
    assert a.ui.dirty == {TITLE: "New title", CREATE_STEP: "a step"}
    later(a, a.press, "show_view", "settings")
    a.field_changed(budget(3), "5")
    a.clock.advance(DAY)
    assert where(a) == ("settings", MONDAY) and a.ui.dirty == {budget(3): "5"}


def test_midnight_that_no_event_saw(new=Install):
    # covers: 9.1, 7.4
    # The local date changes while nothing happens in the app, and the
    # clock goes back before the next event.  The shell said the date
    # changed (time_passed, wp_time_passed): the slots were emptied then.
    a, t1, t2, x = over(new)
    later(a, a.put_on_day, x, TUESDAY, 3)
    assert a.undo_offered(x, "place") and a.today() == MONDAY
    gap = DAY - a.now() % DAY
    a.clock.advance(gap + 1000)
    a.time_passed()
    a.clock.jump_to(a.now() - gap - 2000)
    assert a.today() == MONDAY
    assert not a.undo_offered(x, "place") and a.screen()["day"]["moved"] is None


def test_when_the_screen_next_changes(new=Install):
    # covers: 6.5, 10.4, 7.4
    # The question of 6.5 comes by itself, and an undo slot goes 10
    # seconds after its edit (7.4); the screen says when.
    a = install(new)
    t = task(a, 1, "One", MONDAY, 1)
    later(a, a.set_length, t, 30)
    # 7.4: the undo of the length goes 10 seconds after the edit.
    expiry = a.screen()["next_change"]
    assert expiry is not None and a.undo_offered(t, "len")
    a.clock.jump_to(expiry - 1)
    assert a.undo_offered(t, "len") and a.screen()["next_change"] == expiry
    a.clock.advance(1)
    assert not a.undo_offered(t, "len") and a.screen()["next_change"] is None
    later(a, a.press, "start_timer", t)
    start = a.own_run()["start"]
    assert a.screen()["next_change"] == start + 60 * M      # T = max(2 x 30, 30 + 30)
    a.clock.jump_to(start + 60 * M - 1)
    assert a.screen()["question"] is None and a.screen()["next_change"] == start + 60 * M
    a.clock.advance(1)
    shown = a.screen()
    assert shown["question"] is not None and shown["next_change"] is None
    later(a, a.press, "still_working")                      # snoozed: 60 + 60 minutes
    assert a.screen()["question"] is None
    assert a.screen()["next_change"] == start + 120 * M
    later(a, a.press, "stop_timer", t)
    assert a.screen()["next_change"] is None


# ---- "Folder unavailable" (1.10) ------------------------------------------------

def test_controls_in_folder_unavailable_mode(new=App):
    # covers: 1.10, 10.2
    a, t1, t2, x = over(new)
    later(a, a.set_length, t1, 301)
    later(a, a.press, "start_timer", t2)
    later(a, a.press, "open_task", x)
    later(a, a.press, "open_note", x, True)
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    shown = a.screen()
    assert shown["banner"] == "Folder unavailable" and shown["can_edit"] is False
    # The cache is shown as it is.
    assert on_top(a) == (x, False, x)
    assert shown["day"]["parts"][1]["cards"][0]["len_undo"] == "Changed from 5 h · Undo"
    assert shown["day"]["parts"][1]["cards"][1]["timer"] == "stop"
    # Every control that would make an edit is disabled.
    before = (len(a.edits), dict(a.cache()))
    for press in (("use_usual",), ("keep_length",), ("tick", t1), ("untick", t1),
                  ("stop_timer",), ("start_timer", t1), ("undo", t1, "len"),
                  ("delete_task", x), ("set_icon", x, "mail"), ("set_priority", x, 1),
                  ("set_start", x, 5), ("put_on_todo", x), ("put_on_day", x, TUESDAY, 0)):
        later(a, a.press, *press)
    assert (len(a.edits), a.cache()) == before and on_top(a) == (x, False, x)
    # The others work: closing, opening, going to another view or day.
    later(a, a.press, "close_note")
    later(a, a.press, "open_note", x, True)
    later(a, a.press, "close_task")
    later(a, a.press, "open_panel")
    assert on_top(a) == (None, True, None)
    later(a, a.press, "move_to_next_day", t1)
    assert a.value(t1, "place")["day"] == MONDAY
    later(a, a.press, "open_task", t1)
    later(a, a.press, "show_next_day")
    later(a, a.press, "show_view", "settings")
    assert where(a) == ("settings", TUESDAY) and a.screen()["banner"] == "Folder unavailable"
    assert len(a.edits) == before[0]
    # The mode ends: the controls work again.
    a.disk.folders[a.folder_path].available = True
    a.thirty_seconds_passed()
    later(a, a.press, "show_view", "day")
    later(a, a.press, "show_today")
    later(a, a.press, "tick", t1)
    assert a.screen()["can_edit"] is True and a.value(t1, "done") == a.now()


def test_change_the_folder_from_settings(new=App):
    # covers: 3.10, 10.2
    a = install(new)
    a.disk.create("/new")
    # The "Change" control is in Settings.
    assert a.press("change_folder", "/new") is None and a.exit is None
    later(a, a.press, "show_view", "settings")
    shown = a.screen()["settings"]
    assert (shown["folder"], shown["folder_error"]) == ("/private/logs", None)
    # The folder in use: nothing is done (3.10 step 1).
    assert a.press("change_folder", "/private/logs") is None
    assert a.exit is None and a.screen()["settings"]["folder_error"] is None
    assert sorted(a.disk.folders) == ["/new", "/private/logs"]
    # A folder that cannot be used.
    assert a.press("change_folder", "/nowhere") == "Cannot use this folder"
    assert a.screen()["settings"] == dict(shown, folder_error="Cannot use this folder")
    # 3.10: it is shown until the user's next action, whatever that
    # action does; a read pass is not one and leaves it.
    a.read_pass()
    assert a.screen()["settings"]["folder_error"] == "Cannot use this folder"
    # What is not input is not a user action (0.7).
    a.field_changed(budget(0), "480")
    assert a.screen()["settings"]["folder_error"] == "Cannot use this folder"
    a.field_changed(budget(0), "1")
    assert a.screen()["settings"]["folder_error"] is None
    a.disk.folders["/new"].read_only = True
    assert a.press("change_folder", "/new") == "Cannot use this folder"
    later(a, a.press, "show_view", "settings")  # does nothing, but is an action
    assert a.screen()["settings"]["folder_error"] is None
    assert a.value("settings", "budget")[0] == 1    # committed before it
    # The tap on "Change" is a user action: it ends the message and
    # commits a dirty field before the picker shows.  A cancelled picker
    # is nothing more.
    assert a.press("change_folder", "/nowhere") == "Cannot use this folder"
    assert a.press("change_folder_tapped") is None
    assert a.screen()["settings"]["folder_error"] is None
    a.field_changed(budget(0), "3")
    assert a.press("change_folder_tapped") is None
    assert a.value("settings", "budget")[0] == 3 and a.exit is None
    assert a.folder_path == "/private/logs"
    later(a, a.press, "show_view", "day")
    assert a.press("change_folder_tapped") is None  # only in Settings
    later(a, a.press, "show_view", "settings")
    # It works in "Folder unavailable" mode too (1.10).
    a.disk.folders["/new"].read_only = False
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    assert a.screen()["banner"] == "Folder unavailable"
    assert a.press("change_folder", "/new") == "restart"
    assert a.screen() == {"exit": "restart"}
    # Closed: the object does nothing more.
    a.press("show_view", "day")
    a.field_changed(budget(0), "5")
    assert a.screen() == {"exit": "restart"} and a.ui.view == "settings"


class ChangeTappedIsNoUserAction(App):
    """3.10, 0.7: the tap on "Change" is taken for no action at all."""
    def press(self, name, *args):
        if name == "change_folder_tapped":
            return None
        return super().press(name, *args)


class ChangeTappedKeepsTheFolderError(App):
    """3.10: "until the user's next action": not the tap on "Change"."""
    def press(self, name, *args):
        error = self.ui.folder_error
        result = super().press(name, *args)
        if name == "change_folder_tapped":
            self.ui.folder_error = error
        return result


TESTS = [test_start, test_day_names, test_previous_day_next_day_and_today, test_views,
         test_the_four_parts_and_the_todo_groups, test_open_and_close_a_task_view,
         test_the_card_of_the_open_task_view_does_nothing,
         test_going_elsewhere_closes_what_is_open, test_the_panel,
         test_opening_a_note_closes_other_things,
         test_the_task_view_closes_when_its_task_is_not_visible, test_controls_of_a_card,
         test_the_stop_control_is_on_the_running_card, test_actions_that_had_to_wait,
         test_note_taps_that_had_to_wait, test_close_controls_that_had_to_wait,
         test_controls_of_the_task_view,
         test_undo_controls, test_midnight, test_midnight_leaves_what_is_open,
         test_midnight_that_no_event_saw, test_when_the_screen_next_changes,
         test_three_days, test_two_weeks, test_moved_lines_of_three_days, test_the_panel_of_a_day]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 10.1, 10.2, 10.7, 7.4, 5.3
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class StartsInTheTodoView(Install):
    def __init__(self, *args):
        super().__init__(*args)
        self.ui.view = "todo"


class StartsOnTheFirstDay(Install):
    def __init__(self, *args):
        super().__init__(*args)
        self.ui.day = "1970-01-01"


class StartsOnTheUtcDate(Install):
    def __init__(self, *args):
        super().__init__(*args)
        self.ui.day = items.to_day(items.FIRST_DAY + datetime.timedelta(
            days=min(max(0, self.clock.now() // DAY), 2932896)))


class StartsWhereItWasClosed(App):
    # Kept on the device's app-private storage object itself: a table keyed by
    # id() would hand a later storage, given the same id, the view of another.
    def __init__(self, clock, rng, private, disk):
        super().__init__(clock, rng, private, disk)
        left = getattr(private, "plant_view_left", None)
        if left is not None:
            self.ui.view, self.ui.day = left

    def press(self, name, *args):
        result = super().press(name, *args)
        self.private.plant_view_left = (self.ui.view, self.ui.day)
        return result


class StartsOnTheDayItLastShowed(App):
    # The day is kept on the device's app-private storage object, not in
    # a table by id(): an id is reused once its object is gone, and the
    # day of one run would then leak into another.
    def __init__(self, clock, rng, private, disk):
        super().__init__(clock, rng, private, disk)
        self.ui.day = getattr(private, "left_day", self.ui.day)

    def press(self, name, *args):
        result = super().press(name, *args)
        self.private.left_day = self.ui.day
        return result


class _Names(Install):
    """The two texts that name the day, again."""
    def names(self, day):
        return items.weekday(day), date_text(day)

    def _day_view(self, place=0):
        out = super()._day_view(place)
        out["weekday"], out["date"] = self.names(out["day"])
        return out


class DateWithALeadingZero(_Names):
    def names(self, day):
        date = items.to_date(day)
        return items.weekday(day), "%02d %s %d" % (date.day, MONTHS[date.month - 1], date.year)


class DateWithAShortMonth(_Names):
    def names(self, day):
        date = items.to_date(day)
        return items.weekday(day), "%d %s %d" % (date.day, MONTHS[date.month - 1][:3], date.year)


class DateMonthFirst(_Names):
    def names(self, day):
        date = items.to_date(day)
        return items.weekday(day), "%s %d, %d" % (MONTHS[date.month - 1], date.day, date.year)


class DateWithoutTheYear(_Names):
    def names(self, day):
        date = items.to_date(day)
        return items.weekday(day), "%d %s" % (date.day, MONTHS[date.month - 1])


class DateOfToday(_Names):
    def names(self, day):
        return items.weekday(day), date_text(self.today())


class WeekdayOfToday(_Names):
    def names(self, day):
        return items.weekday(self.today()), date_text(day)


class WeekdayShort(_Names):
    def names(self, day):
        return items.weekday(day)[:3], date_text(day)


class WeekdayFromSunday(_Names):
    def names(self, day):
        return items.WEEKDAYS[(items.to_date(day).weekday() + 1) % 7], date_text(day)


class _Go(Install):
    """_perform again for the controls that move."""
    def target(self, name, args):
        ui = self.ui
        if name == "show_view":
            return args[0], ui.day
        if name == "show_previous_day":
            return "day", day_before(ui.day) or ui.day
        if name == "show_next_day":
            return "day", items.day_after(ui.day) or ui.day
        return "day", self.today()

    def _perform(self, name, args):
        if name in ("show_view", "show_previous_day", "show_next_day", "show_today"):
            return self._go(*self.target(name, args))
        return super()._perform(name, args)


class PreviousDayBeforeTheFirstGoesToToday(_Go):
    def target(self, name, args):
        if name == "show_previous_day" and self.ui.day == "1970-01-01":
            return "day", self.today()
        return super().target(name, args)


class NextDayAfterTheLastGoesToToday(_Go):
    def target(self, name, args):
        if name == "show_next_day" and self.ui.day == "9999-12-31":
            return "day", "9999-12-30"
        return super().target(name, args)


class NextDayIsAWeekLater(_Go):
    def target(self, name, args):
        if name == "show_next_day":
            day = self.ui.day
            for _ in range(7):
                day = items.day_after(day) or day
            return "day", day
        return super().target(name, args)


class PreviousDayIsNextDay(_Go):
    def target(self, name, args):
        return super().target("show_next_day" if name == "show_previous_day" else name, args)


class TodayIsTheDayOfTheStart(_Go):
    def target(self, name, args):
        if name == "show_today":
            return "day", self.__dict__.setdefault("_started", self.today())
        return super().target(name, args)

    def refresh(self):
        self.__dict__.setdefault("_started", self.today())
        super().refresh()


class TheDayViewForgetsItsDay(_Go):
    def target(self, name, args):
        if name == "show_view" and args[0] == "day" and self.ui.view != "day":
            return "day", self.today()
        return super().target(name, args)


class OtherViewsFollowTheDayControls(Install):
    def _control(self, name, args):
        if name in ("show_previous_day", "show_next_day", "show_today"):
            return True
        return super()._control(name, args)


class DayControlsWorkUnseen(Install):
    def _control(self, name, args):
        if name in ("show_previous_day", "show_next_day"):
            return True
        return super()._control(name, args)

    def _go(self, view, day):
        super()._go(self.ui.view if view == "day" else view, day)


class TwoViewsShown(Install):
    def screen(self):
        out = super().screen()
        if out.get("view") == "settings":
            out["day"] = self._day_view()
        return out


class _Parts(Install):
    headings = PART_HEADINGS

    def _day_view(self, place=0):
        out = super()._day_view(place)
        for part, heading in zip(out["parts"], self.headings):
            part["heading"] = heading
        return out


class PartHeadingsInLowercase(_Parts):
    headings = ("anytime", "morning", "afternoon", "evening")


class PartHeadingAllDay(_Parts):
    headings = ("All day", "Morning", "Afternoon", "Evening")


class PartHeadingsMorningFirst(_Parts):
    headings = ("Morning", "Afternoon", "Evening", "Anytime")


class EmptyPartsLeftOut(Install):
    def _day_view(self, place=0):
        out = super()._day_view(place)
        out["parts"] = [p for p in out["parts"] if p["cards"]]
        return out


class EmptyTodoGroupsLeftOut(Install):
    def _todo_view(self):
        out = super()._todo_view()
        out["groups"] = [g for g in out["groups"] if g["cards"]]
        return out


class CardsOfAPartInIdOrder(Install):
    def _day_view(self, place=0):
        out = super()._day_view(place)
        for part in out["parts"]:
            part["cards"].sort(key=lambda c: c["task"])
        return out


class OpensATaskViewForAnyTask(Install):
    def _control(self, name, args):
        if name == "open_task":
            return True if self.visible(args[0]) else None
        return super()._control(name, args)


class OpensATaskViewFromSettings(Install):
    def _control(self, name, args):
        if name == "open_task" and self.ui.view == "settings":
            return True if self.visible(args[0]) else None
        return super()._control(name, args)


class TaskViewOnlyInTheDayView(Install):
    def _control(self, name, args):
        if name == "open_task" and self.ui.view != "day":
            return None
        return super()._control(name, args)


class OpeningATaskViewKeepsThePanel(Install):
    def _open_task(self, task):
        panel = self.ui.panel
        super()._open_task(task)
        self.ui.panel = panel


class OpeningATaskViewKeepsTheNote(Install):
    def _open_task(self, task):
        note = self.ui.note
        super()._open_task(task)
        self.ui.note = note


class TheOpenCardOpensItsTaskViewAgain(Install):
    def _open_task(self, task):
        self._close_task()
        super()._open_task(task)


class TheOpenCardClosesItsTaskView(Install):
    def _open_task(self, task):
        if self.ui.task == task:
            self._close_task()
        else:
            super()._open_task(task)


class TheOpenCardClosesTheNote(Install):
    def _open_task(self, task):
        if self.ui.task == task:
            self.ui.note = None
        super()._open_task(task)


class CloseTaskKeepsIt(Install):
    def _perform(self, name, args):
        return None if name == "close_task" else super()._perform(name, args)


class _Keeps(Install):
    """_go again; `keeps` says what going elsewhere leaves open."""
    def keeps(self, view, day):
        return ()

    def _go(self, view, day):
        ui = self.ui
        held = (ui.task, ui.panel, ui.note, dict(ui.dirty))
        keeps = self.keeps(view, day) if (view, day) != (ui.view, ui.day) else ()
        super()._go(view, day)
        if "task" in keeps:
            ui.task, ui.dirty = held[0], held[3]
        if "panel" in keeps:
            ui.panel = held[1]
        if "note" in keeps:
            ui.note = held[2]


class AnotherDayKeepsTheTaskView(_Keeps):
    def keeps(self, view, day):
        return ("task",) if view == self.ui.view else ()


class AnotherViewKeepsTheTaskView(_Keeps):
    def keeps(self, view, day):
        return ("task",) if view != self.ui.view else ()


class AnotherDayKeepsThePanel(_Keeps):
    def keeps(self, view, day):
        return ("panel",) if view == self.ui.view else ()

    def panel_offers(self):
        return self.offers(MONDAY) if self.ui.view == "day" else []


class AnotherViewKeepsThePanel(_Keeps):
    def keeps(self, view, day):
        return ("panel",) if view != self.ui.view else ()

    def panel_offers(self):
        return self.offers(self.ui.day)


class AnotherDayKeepsTheNote(_Keeps):
    def keeps(self, view, day):
        return ("note",) if view == self.ui.view else ()


class AnotherViewKeepsTheNote(_Keeps):
    def keeps(self, view, day):
        return ("note",) if view != self.ui.view else ()


class OnlyTheNoteOfTheTaskViewClosesWithTheView(_Keeps):
    def keeps(self, view, day):
        return ("note",) if self.ui.task is None else ()


class TheSameViewClosesWhatIsOpen(Install):
    def _go(self, view, day):
        if (view, day) == (self.ui.view, self.ui.day):
            self._close_task()
            self.ui.panel, self.ui.note = False, None
        super()._go(view, day)


class PanelOpensWithoutAnOffer(Install):
    def _control(self, name, args):
        if name == "open_panel":
            return True if self.ui.view == "day" else None
        return super()._control(name, args)

    def refresh(self):
        panel = self.ui.panel
        super().refresh()
        self.ui.panel = panel


class PanelOpensWheneverTheDayIsOver(Install):
    def _control(self, name, args):
        if name == "open_panel":
            return True if self.ui.view == "day" and self.free(self.ui.day) < 0 else None
        return super()._control(name, args)

    def refresh(self):
        panel = self.ui.panel and self.free(self.ui.day) < 0
        super().refresh()
        self.ui.panel = panel


class PanelStaysOpenWithoutAnOffer(Install):
    def refresh(self):
        panel = self.ui.panel
        super().refresh()
        self.ui.panel = panel


class PanelOpensAgainByItself(Install):
    def refresh(self):
        if self.ui.panel:
            self._had_panel = True
        super().refresh()
        if self.__dict__.get("_had_panel") and self.panel_offers() and self.ui.task is None \
                and self.ui.note is None and not self.__dict__.get("_closed"):
            self.ui.panel = True

    def _perform(self, name, args):
        if name in ("close_panel", "open_task", "open_note"):
            self._closed = True
        if name == "open_panel":
            self._closed = False
        return super()._perform(name, args)


class PanelClosesAfterAMove(Install):
    def _perform(self, name, args):
        out = super()._perform(name, args)
        if name == "move_to_next_day":
            self.ui.panel = False
        return out


class PanelClosesWhenAnOfferChanges(Install):
    def refresh(self):
        offers = [o["task"] for o in self.panel_offers()]
        if self.ui.panel and self.__dict__.setdefault("_seen_offers", offers) != offers:
            self.ui.panel = False
        if not self.ui.panel:
            self.__dict__.pop("_seen_offers", None)
        super().refresh()


class TheDayTotalClosesAnOpenPanel(Install):
    def _open_panel(self, day):
        if self.ui.panel is not None:
            self.ui.panel = None
        else:
            super()._open_panel(day)


class OpeningThePanelKeepsTheTaskView(Install):
    def _open_panel(self, day):
        task, dirty = self.ui.task, dict(self.ui.dirty)
        super()._open_panel(day)
        self.ui.task, self.ui.dirty = task, dirty


class OpeningThePanelKeepsTheNote(Install):
    def _open_panel(self, day):
        note = self.ui.note
        super()._open_panel(day)
        self.ui.note = note


class ClosePanelKeepsIt(Install):
    def _perform(self, name, args):
        return None if name == "close_panel" else super()._perform(name, args)


class MoveWithoutThePanel(Install):
    def _control(self, name, args):
        if name == "move_to_next_day":
            return True if any(o["task"] == args[0] for o in self.day_offers(self.ui.day)) \
                else None
        return super()._control(name, args)

    def _perform(self, name, args):
        if name == "move_to_next_day":
            return self.move(args[0], self.ui.day)
        return super()._perform(name, args)


class MoveOfATaskThatIsNotOffered(Install):
    def _control(self, name, args):
        if name == "move_to_next_day":
            return True if self.ui.panel else None
        return super()._control(name, args)

    def move(self, task, day):
        place = self.value(task, "place")
        self._act(self.now(), [(task, "place", dict(place, day=items.day_after(day),
                                                   start=None, at=self.now()))])


class PanelInEveryView(Install):
    def day_offers(self, day):
        return self.offers(day)


class DayTotalTappableWheneverOver(Install):
    def _day_view(self, place=0):
        out = super()._day_view(place)
        out["line"]["tappable"] = out["line"]["colour"] == "amber"
        return out


class DayTotalNeverTappable(Install):
    def _day_view(self, place=0):
        out = super()._day_view(place)
        out["line"]["tappable"] = False
        return out


class OpeningANoteKeepsThePanel(Install):
    def _open_note(self, task, in_task_view):
        panel = self.ui.panel
        super()._open_note(task, in_task_view)
        self.ui.panel = panel


class ANoteOnACardKeepsTheTaskView(Install):
    def _open_note(self, task, in_task_view):
        super()._open_note(task, True)


class ANoteOnTheCardOfTheOpenTaskKeepsItsTaskView(Install):
    def _open_note(self, task, in_task_view):
        super()._open_note(task, in_task_view or task == self.ui.task)


class ANoteInTheTaskViewClosesIt(Install):
    def _open_note(self, task, in_task_view):
        super()._open_note(task, False)


class ANoteOfAnyTaskInTheTaskView(Install):
    def _control(self, name, args):
        if name == "open_note" and args[1] and self.ui.task is not None:
            args = (args[0], False)
        return super()._control(name, args)


class TheOpenNoteClosesWhenTappedOnTheCard(Install):
    def _open_note(self, task, in_task_view):
        if self.ui.note is not None and self.ui.note[0] == task and not in_task_view:
            self._close_task()
        super()._open_note(task, in_task_view)


class TheOpenNoteClosesWhenTappedAgain(Install):
    def _open_note(self, task, in_task_view):
        if self.ui.note is not None and self.ui.note[0] == task:
            self.ui.note = None
        else:
            super()._open_note(task, in_task_view)


class ClosingTheTaskViewKeepsItsNote(Install):
    def _close_task(self):
        note = self.ui.note
        user = self.ui.task is not None and self.visible(self.ui.task)
        super()._close_task()
        if user:
            self.ui.note = note


class ANoteStaysWhenTheAppClosesItsTaskView(Install):
    def _close_task(self):
        note = self.ui.note
        app = self.ui.task is not None and not self.visible(self.ui.task)
        super()._close_task()
        if app:
            self.ui.note = note

    def _note_stays(self, task):
        return True

    def _note(self):
        return {"task": self.ui.note[0]}


class ClosingANoteClosesTheTaskView(Install):
    def _perform(self, name, args):
        if name == "close_note":
            self._close_task()
        return super()._perform(name, args)


class CloseNoteKeepsIt(Install):
    def _perform(self, name, args):
        return None if name == "close_note" else super()._perform(name, args)


class _Stays(Install):
    """refresh again for the task view; `gone` says when it closes."""
    def gone(self, task):
        return not self.visible(task)

    def refresh(self):
        if self.ui.task is not None and self.gone(self.ui.task):
            self._close_task()
        if self.ui.task is not None and not self.visible(self.ui.task):
            held, self.visible = self.visible, lambda task: True
            try:
                super().refresh()
            finally:
                self.visible = held
        else:
            super().refresh()


class TaskViewStaysForADeletedTask(_Stays):
    def gone(self, task):
        return self.value(task, "title") == ""


class TaskViewStaysForAnUntitledTask(_Stays):
    def gone(self, task):
        return self.value(task, "deleted")


class TaskViewClosesWhenItsTaskIsTicked(_Stays):
    def gone(self, task):
        return not self.visible(task) or self.value(task, "done") is not None


class TaskViewClosesWhenItsCardLeavesTheView(_Stays):
    def gone(self, task):
        return task not in self.view_tasks()


class TaskViewOpensAgainWhenItsTaskIsBack(Install):
    def refresh(self):
        if self.ui.task is not None and not self.visible(self.ui.task):
            self._lost = self.ui.task
        super().refresh()
        lost = self.__dict__.get("_lost")
        if lost is not None and self.ui.task is None and self.visible(lost):
            self.ui.task, self._lost = lost, None


class _Where(Install):
    """_control again; `also` adds controls to the screen."""
    def also(self, name, args):
        return False

    def _control(self, name, args):
        if not self.unavailable and self.also(name, args):
            return True
        return super()._control(name, args)


class TickWhateverTheControlIsNow(Install):
    """0.1: "a tick control that has become an un-tick control does not"."""
    def _control(self, name, args):
        if name in ("tick", "untick"):
            return self.exit is None and not self.unavailable and self.card_shown(args[0])
        return super()._control(name, args)


class UndoOfAnyStamp(Install):
    """0.1: "an 'Undo' control only with the same slot stamp"."""
    def _control(self, name, args):
        if name == "undo":
            return not self.unavailable and self._undo_control(args[0], args[1]) is not None
        return super()._control(name, args)


class MoveBeforeAStepThatIsGone(Install):
    """0.1: "a step move only if ... the step it was dropped before ...
    [is] still [a] visible [step] of the task"; it goes to the end."""
    def _control(self, name, args):
        if name == "move_step" and self.ui.task is not None \
                and args[1] not in self.steps(self.ui.task):
            args = (args[0], None)
        return super()._control(name, args)

    def move_step(self, step, before):
        order = self.steps(self.value(step, "task"))
        super().move_step(step, before if before in order else None)


class StopOfAnyRunningCard(Install):
    """0.1, 10.3: the Stop control of the card that was used."""
    def _control(self, name, args):
        if name == "stop_timer":
            return not self.unavailable and self.card_shown(self.running_card())
        return super()._control(name, args)


class NoteTapOfAnyNote(Install):
    """0.1, 8.5: "Use N" of the note that was used."""
    def _control(self, name, args):
        if name in ("use_usual", "keep_length"):
            return not self.unavailable and self.ui.note is not None
        return super()._control(name, args)


class TimePassedDoesNothing(Install):
    """9.1: the slots are emptied when the date changes; here only when
    the next event sees the date changed."""
    def time_passed(self):
        pass


class NextChangeIgnoresTheSnooze(Install):
    """6.5: with a snooze the question comes at its minutes; here the
    screen says it comes at T."""
    def snooze(self):
        import inspect
        if any(f.function == "next_change" for f in inspect.stack()[1:3]):
            return None
        return super().snooze()


class NextChangeIgnoresTheQuestion(Install):
    """6.5: the question comes by itself; here the screen never says when."""
    def next_change(self):
        return None


class UseOfAnyN(Install):
    """0.1: "a 'Use N' control (8.5) only with the same N"; here "Use N"
    of a note opened again with another N writes the new N."""
    def _control(self, name, args):
        if name == "use_usual" and self.ui.note is not None and self.ui.note[0] == args[0]:
            return not self.unavailable
        return super()._control(name, args)


class CloseOfAnyTaskView(Install):
    """0.1: a waited close closes a task view "only if it would close the
    same task's view"; here it closes the one open then."""
    def _control(self, name, args):
        if name == "close_task":
            return self.ui.task is not None
        return super()._control(name, args)


class CloseOfAnyNote(Install):
    """0.1: a waited close closes a note only if it is "the same task's
    note"; here it closes the one open then."""
    def _control(self, name, args):
        if name == "close_note":
            return self.ui.note is not None
        return super()._control(name, args)


class NoCommitBeforeAnActionNotCarriedOut(Install):
    """0.7: "Wherever this book says that a user action ... 'is not
    carried out', this commit before it is made all the same"."""
    def press(self, name, *args):
        args = self._complete(name, self._checked(name, args))
        self.refresh()
        if not self._control(name, args):
            return None
        return super().press(name, *args)


class TickOnACardThatIsNotShown(_Where):
    def also(self, name, args):
        return name in ("tick", "untick") and self.visible(args[0])


class StartOnACardThatIsNotShown(_Where):
    def also(self, name, args):
        return name == "start_timer" and self.timer_control(args[0]) == "start"


class DragOfACardThatIsNotShown(_Where):
    def also(self, name, args):
        return name in ("put_on_todo", "put_on_day") and self.visible(args[0])


class StopWithoutTheRunningCard(_Where):
    def also(self, name, args):
        return name == "stop_timer" and self.own_run() is not None


class StopNowWithoutTheQuestion(_Where):
    def also(self, name, args):
        return name == "stop_now" and self.own_run() is not None

    def stop_now(self):
        self.stop_timer()


class StillWorkingWithoutTheQuestion(_Where):
    def also(self, name, args):
        return name == "still_working" and self.own_run() is not None

    def still_working(self):
        self._store_snooze((self.own_run()["start"], 1))


class DeleteOnTheCard(_Where):
    def also(self, name, args):
        return name == "delete_task" and args[0] in self.view_tasks()


class DeleteOnlyInTheTaskView(Install):
    def todo_tasks_shown(self):
        return []


class DeleteOnAListedTaskNotShown(Install):
    def todo_tasks_shown(self):
        return [t for _, group in self.todo_list() for t in group]


class IconAndPriorityOnTheCard(_Where):
    def also(self, name, args):
        return name in ("set_icon", "set_priority") and args[0] in self.view_tasks()


class StartTimeOnTheCard(_Where):
    def also(self, name, args):
        return name in ("set_start", "clear_start") and args[0] in self.view_tasks() \
            and self.value(args[0], "place") is not None


class StartTimeOnTheTodoList(_Where):
    def also(self, name, args):
        return name in ("set_start", "clear_start") and args[0] == self.ui.task

    def set_start(self, task, start):
        if self.value(task, "place") is None and start is not None:
            self._act(self.now(), [(task, "place", {"day": self.today(), "start": start,
                                                    "part": items.part_of(start), "at": 1})])
        else:
            super().set_start(task, start)


class StepsWithoutTheTaskView(_Where):
    def also(self, name, args):
        return name in ("tick_step", "untick_step", "delete_step", "move_step") \
            and self.step_visible(args[0])


class NoDragFromTheCard(Install):
    def _control(self, name, args):
        if name in ("put_on_todo", "put_on_day") and args[0] != self.ui.task:
            return None
        return super()._control(name, args)


class TaskViewControlsNeedTheCardInTheView(Install):
    def _control(self, name, args):
        if name in ("put_on_todo", "put_on_day") and args[0] not in self.view_tasks():
            return None
        return super()._control(name, args)


class NoTimerControlInTheTaskView(Install):
    def _control(self, name, args):
        if name in ("start_timer", "stop_timer") and self.ui.task is not None:
            return None
        return super()._control(name, args)


class UndoOfALineThatIsNotShown(Install):
    def _undo_control(self, task, field):
        return self._slots()[task, field][2] if self.undo_offered(task, field) else None


class MovedLineOnEveryDay(Install):
    def shown_moved_lines(self):
        lines = super().shown_moved_lines()
        if self.ui.view != "day":
            return lines
        days = {before["day"] for (_, f), (before, _, _) in self._slots().items()
                if f == "place" and before is not None}
        every = [self.moved_line(day) for day in sorted(days)]
        line = next((line for line in every if line), None)
        return [line] * (len(lines) - 1) + lines[-1:]


class MovedLineOfTheDayInTheTodoView(Install):
    def shown_moved_lines(self):
        lines = super().shown_moved_lines()
        return lines[:-1] + [self.moved_line(self.ui.day)] if lines else lines


class NoMovedLineInTheTodoView(Install):
    def shown_moved_lines(self):
        lines = super().shown_moved_lines()
        return lines[:-1] + [None] if lines else lines


class DeletedLineOnlyInTheDayView(Install):
    def deleted_line(self):
        return super().deleted_line() if self.ui.view == "day" else None


class DeletedUndoOnlyInTheDayView(Install):
    def _undo_control(self, task, field):
        if field == "deleted" and self.ui.view != "day":
            return None
        return super()._undo_control(task, field)


class SlotsKeptOverMidnight(Install):
    def _slots(self):
        return self._slot


class SlotsBackWhenTheClockGoesBack(Install):
    def _slots(self):
        first = self.__dict__.setdefault("_first_day", self.today())
        return self._slot if self.today() == first else {}


class OnlyTheLenSlotsEmptiedAtMidnight(Install):
    def _slots(self):
        if self._slot_day != self.today():
            self._slot_day = self.today()
            self._slot = {k: v for k, v in self._slot.items() if k[1] != "len"}
        return self._slot


class OffersOnADayInThePast(Install):
    def today(self):
        return "1970-01-01" if self.__dict__.get("_offering") else super().today()

    def offers(self, day):
        self._offering = True
        try:
            return super().offers(day)
        finally:
            self._offering = False


class PanelStaysOpenOverMidnight(Install):
    def refresh(self):
        panel = self.ui.panel
        super().refresh()
        self.ui.panel = panel and self.free(self.ui.day) < 0

    def _panel(self):
        return super()._panel() or [None, None]


class TheViewFollowsToday(Install):
    def refresh(self):
        seen = self.__dict__.get("_seen_today")
        self._seen_today = self.today()
        if seen is not None and seen != self.today() and self.ui.day == seen:
            self.ui.day = self.today()
        super().refresh()


class MidnightMakesAnEdit(Install):
    def refresh(self):
        seen = self.__dict__.get("_seen_today")
        self._seen_today = self.today()
        if seen is not None and seen != self.today():
            self.edit(self.now(), [(tid(999), "created", self.now())])
        super().refresh()


class MidnightClosesWhatIsOpen(Install):
    def refresh(self):
        seen = self.__dict__.get("_seen_today")
        self._seen_today = self.today()
        if seen is not None and seen != self.today():
            self._close_task()
            self.ui.note = None
        super().refresh()


class MidnightDiscardsTheFields(Install):
    def refresh(self):
        seen = self.__dict__.get("_seen_today")
        self._seen_today = self.today()
        if seen is not None and seen != self.today():
            self.ui.dirty.clear()
        super().refresh()


class NothingMovesInFolderUnavailableMode(App):
    def _control(self, name, args):
        return None if self.unavailable and name != "change_folder" \
            else super()._control(name, args)


class NothingOpensInFolderUnavailableMode(App):
    def _control(self, name, args):
        return None if self.unavailable and name.startswith("open_") \
            else super()._control(name, args)


class EverythingClosesInFolderUnavailableMode(App):
    def refresh(self):
        if self.unavailable and not self.__dict__.get("_was"):
            self._close_task()
            self.ui.panel, self.ui.note = False, None
        self._was = self.unavailable
        super().refresh()


class NoBanner(App):
    def banner(self):
        return None


class BannerInLowercase(App):
    def banner(self):
        return "folder unavailable" if self.unavailable else None


class CanEditInFolderUnavailableMode(App):
    def screen(self):
        return dict(super().screen(), can_edit=True)


class UndoLinesHiddenInFolderUnavailableMode(App):
    def len_undo_line(self, task):
        return None if self.unavailable else super().len_undo_line(task)


class MoveInFolderUnavailableMode(App):
    def _control(self, name, args):
        if name == "move_to_next_day" and self.unavailable:
            return True
        return super()._control(name, args)

    def move(self, task, day):
        self.store.lines.append(parse_line(write_line(self.now(), 0, ID, [
            (task, "place", dict(self.value(task, "place"), day=items.day_after(day)))])))


class ChangeFolderFromEveryView(App):
    def _control(self, name, args):
        return True if name == "change_folder" else super()._control(name, args)


class NoFolderChangeInFolderUnavailableMode(App):
    def _control(self, name, args):
        return None if name == "change_folder" and self.unavailable \
            else super()._control(name, args)


class TheFolderInUseIsCopiedAndTheAppRestarts(App):
    def change_folder(self, path):
        if path == self.folder_path:
            self.exit = "restart"
            return "restart"
        return super().change_folder(path)


class TheFolderInUseCannotBeUsed(App):
    def change_folder(self, path):
        return "Cannot use this folder" if path == self.folder_path \
            else super().change_folder(path)


class NoFolderError(App):
    def _settings(self):
        return dict(super()._settings(), folder_error=None)


class FolderErrorInOtherWords(App):
    def _settings(self):
        out = super()._settings()
        out["folder_error"] = out["folder_error"] and "Cannot use that folder"
        return out


class FolderErrorStays(App):
    def _settings(self):
        if self.ui.folder_error:
            self._error = self.ui.folder_error
        return dict(super()._settings(), folder_error=self.__dict__.get("_error"))


class FolderErrorGoneAfterAReadPass(App):
    def read_pass(self):
        super().read_pass()
        self.ui.folder_error = None


class FolderErrorGoneWhenNothingIsInput(App):
    def field_changed(self, field, content, before=None):
        self.ui.folder_error = None
        super().field_changed(field, content, before)


class FolderErrorStaysWhenTheActionDoesNothing(App):
    def press(self, name, *args):
        held = self.ui.folder_error
        out = super().press(name, *args)
        if name == "show_view" and held and self.exit is None and out is None:
            self.ui.folder_error = self.ui.folder_error or held
        return out


class ScreenAfterTheAppHasEnded(App):
    def screen(self):
        held, self.exit = self.exit, None
        try:
            return super().screen() if held != "restart" else dict(view=self.ui.view)
        finally:
            self.exit = held


class ActsAfterTheAppHasEnded(App):
    def press(self, name, *args):
        if self.exit is not None and name == "show_view":
            self.ui.view = args[0]
        return super().press(name, *args)


class NoTodoListBesideTheDay(Install):
    def screen(self):
        out = super().screen()
        if out.get("view") == "day":
            out["todo"] = None
        return out


class TodoCardsBesideTheDayHaveNoControls(Install):
    def view_tasks(self):
        if self.ui.view == "day":
            return [t for day in self.shown_days() for part in self.day_parts(day)
                    for t in part]
        return super().view_tasks()


class AlwaysOneDay(Install):
    def shown_days(self):
        return super().shown_days()[:1]


class AtMostThreeDays(Install):
    def shown_days(self):
        return super().shown_days()[:3]


class ThreeDaysPastTheEnd(Install):
    def shown_days(self):
        days = [self.ui.day]
        while len(days) < self.ui.days:
            days.append(items.day_after(days[-1]) or days[-1])
        return days


class NextMovesByTheDaysShown(Install):
    def _perform(self, name, args):
        if name == "show_next_day":
            for _ in range(self.ui.days - 1):
                super()._perform(name, args)
        return super()._perform(name, args)


class DayCountKeepsWhatIsOpen(Install):
    def _go(self, view, day, days=None):
        if (view, day) == (self.ui.view, self.ui.day) and days is not None:
            self.ui.days = days
            return None
        return super()._go(view, day, days)


class DayCountInEveryView(Install):
    def _control(self, name, args):
        if name == "set_day_count":
            return True
        return super()._control(name, args)


class PanelOfTheFirstDayOnly(Install):
    def _open_panel(self, day):
        super()._open_panel(self.ui.day)

    def day_offers(self, day):
        return super().day_offers(self.ui.day)


class PanelOfAnyDay(Install):
    def day_offers(self, day):
        return self.offers(day) if self.ui.view == "day" else []


class MoveFromTheFirstDay(Install):
    def _perform(self, name, args):
        if name == "move_to_next_day":
            return self.move(args[0], self.ui.day)
        return super()._perform(name, args)


class TheOtherDaysTotalDoesNothing(Install):
    def _open_panel(self, day):
        if self.ui.panel is None:
            super()._open_panel(day)


class MovedLineOnlyOnTheFirstDay(Install):
    def shown_moved_lines(self):
        lines = super().shown_moved_lines()
        if self.ui.view == "day":
            return lines[:1] + [None] * (len(lines) - 2) + lines[-1:]
        return lines


class NoMovedLineOfTheTodoListBesideTheDay(Install):
    def shown_moved_lines(self):
        lines = super().shown_moved_lines()
        return lines[:-1] + [None] if self.ui.view == "day" else lines


PLANTED = [
    (NoTodoListBesideTheDay, test_start),
    (TodoCardsBesideTheDayHaveNoControls, test_open_and_close_a_task_view),
    (AlwaysOneDay, test_three_days),
    (ThreeDaysPastTheEnd, test_three_days),
    (AtMostThreeDays, test_two_weeks),
    (NextMovesByTheDaysShown, test_three_days),
    (DayCountKeepsWhatIsOpen, test_three_days),
    (DayCountInEveryView, test_three_days),
    (PanelOfTheFirstDayOnly, test_the_panel_of_a_day),
    (PanelOfAnyDay, test_the_panel_of_a_day),
    (MoveFromTheFirstDay, test_the_panel_of_a_day),
    (TheOtherDaysTotalDoesNothing, test_the_panel_of_a_day),
    (MovedLineOnlyOnTheFirstDay, test_moved_lines_of_three_days),
    (NoMovedLineOfTheTodoListBesideTheDay, test_moved_lines_of_three_days),
    (ChangeTappedIsNoUserAction, test_change_the_folder_from_settings),
    (ChangeTappedKeepsTheFolderError, test_change_the_folder_from_settings),
    (StartsInTheTodoView, test_start),
    (StartsOnTheFirstDay, test_start),
    (StartsOnTheUtcDate, test_start_on_the_local_date),
    (StartsWhereItWasClosed, test_every_start_opens_the_day_view_on_today),
    (StartsOnTheDayItLastShowed, test_every_start_opens_the_day_view_on_today),
    (DateWithALeadingZero, test_start),
    (DateWithAShortMonth, test_start),
    (DateMonthFirst, test_start),
    (DateWithoutTheYear, test_start),
    (WeekdayShort, test_start),
    (WeekdayFromSunday, test_start),
    (DateWithALeadingZero, test_day_names),
    (DateOfToday, test_day_names),
    (WeekdayOfToday, test_day_names),
    (PreviousDayBeforeTheFirstGoesToToday, test_previous_day_next_day_and_today),
    (NextDayAfterTheLastGoesToToday, test_previous_day_next_day_and_today),
    (NextDayIsAWeekLater, test_previous_day_next_day_and_today),
    (PreviousDayIsNextDay, test_previous_day_next_day_and_today),
    (TodayIsTheDayOfTheStart, test_midnight),
    (TheDayViewForgetsItsDay, test_views),
    (OtherViewsFollowTheDayControls, test_views),
    (DayControlsWorkUnseen, test_views),
    (TwoViewsShown, test_views),
    (PartHeadingsInLowercase, test_the_four_parts_and_the_todo_groups),
    (PartHeadingAllDay, test_the_four_parts_and_the_todo_groups),
    (PartHeadingsMorningFirst, test_the_four_parts_and_the_todo_groups),
    (EmptyPartsLeftOut, test_the_four_parts_and_the_todo_groups),
    (EmptyTodoGroupsLeftOut, test_the_four_parts_and_the_todo_groups),
    (CardsOfAPartInIdOrder, test_the_four_parts_and_the_todo_groups),
    (OpensATaskViewForAnyTask, test_open_and_close_a_task_view),
    (OpensATaskViewFromSettings, test_open_and_close_a_task_view),
    (TaskViewOnlyInTheDayView, test_open_and_close_a_task_view),
    (OpeningATaskViewKeepsThePanel, test_open_and_close_a_task_view),
    (OpeningATaskViewKeepsTheNote, test_open_and_close_a_task_view),
    (CloseTaskKeepsIt, test_open_and_close_a_task_view),
    (TheOpenCardOpensItsTaskViewAgain, test_the_card_of_the_open_task_view_does_nothing),
    (TheOpenCardClosesItsTaskView, test_the_card_of_the_open_task_view_does_nothing),
    (TheOpenCardClosesTheNote, test_the_card_of_the_open_task_view_does_nothing),
    (AnotherDayKeepsTheTaskView, test_going_elsewhere_closes_what_is_open),
    (AnotherViewKeepsTheTaskView, test_going_elsewhere_closes_what_is_open),
    (AnotherDayKeepsThePanel, test_going_elsewhere_closes_what_is_open),
    (AnotherViewKeepsThePanel, test_going_elsewhere_closes_what_is_open),
    (AnotherDayKeepsTheNote, test_going_elsewhere_closes_what_is_open),
    (AnotherViewKeepsTheNote, test_going_elsewhere_closes_what_is_open),
    (OnlyTheNoteOfTheTaskViewClosesWithTheView, test_going_elsewhere_closes_what_is_open),
    (TheSameViewClosesWhatIsOpen, test_going_elsewhere_closes_what_is_open),
    (PanelOpensWithoutAnOffer, test_the_panel),
    (PanelOpensWheneverTheDayIsOver, test_the_panel),
    (PanelStaysOpenWithoutAnOffer, test_the_panel),
    (PanelOpensAgainByItself, test_the_panel),
    (PanelClosesWhenAnOfferChanges, test_the_panel),
    (TheDayTotalClosesAnOpenPanel, test_the_panel),
    (OpeningThePanelKeepsTheTaskView, test_the_panel),
    (OpeningThePanelKeepsTheNote, test_the_panel),
    (ClosePanelKeepsIt, test_the_panel),
    (MoveWithoutThePanel, test_the_panel),
    (MoveOfATaskThatIsNotOffered, test_the_panel),
    (PanelInEveryView, test_the_panel),
    (DayTotalTappableWheneverOver, test_the_panel),
    (DayTotalNeverTappable, test_the_panel),
    (OpeningANoteKeepsThePanel, test_opening_a_note_closes_other_things),
    (ANoteOnACardKeepsTheTaskView, test_opening_a_note_closes_other_things),
    (ANoteOnTheCardOfTheOpenTaskKeepsItsTaskView, test_opening_a_note_closes_other_things),
    (ANoteInTheTaskViewClosesIt, test_opening_a_note_closes_other_things),
    (ANoteOfAnyTaskInTheTaskView, test_opening_a_note_closes_other_things),
    (TheOpenNoteClosesWhenTappedOnTheCard, test_opening_a_note_closes_other_things),
    (TheOpenNoteClosesWhenTappedAgain, test_opening_a_note_closes_other_things),
    (ClosingTheTaskViewKeepsItsNote, test_opening_a_note_closes_other_things),
    (ClosingANoteClosesTheTaskView, test_opening_a_note_closes_other_things),
    (CloseNoteKeepsIt, test_opening_a_note_closes_other_things),
    (TaskViewStaysForADeletedTask, test_the_task_view_closes_when_its_task_is_not_visible),
    (TaskViewStaysForAnUntitledTask, test_the_task_view_closes_when_its_task_is_not_visible),
    (TaskViewClosesWhenItsTaskIsTicked,
     test_the_task_view_closes_when_its_task_is_not_visible),
    (TaskViewClosesWhenItsCardLeavesTheView,
     test_the_task_view_closes_when_its_task_is_not_visible),
    (TaskViewOpensAgainWhenItsTaskIsBack,
     test_the_task_view_closes_when_its_task_is_not_visible),
    (ANoteStaysWhenTheAppClosesItsTaskView,
     test_the_task_view_closes_when_its_task_is_not_visible),
    (TickOnACardThatIsNotShown, test_controls_of_a_card),
    (StartOnACardThatIsNotShown, test_controls_of_a_card),
    (DragOfACardThatIsNotShown, test_controls_of_a_card),
    (NoDragFromTheCard, test_controls_of_a_card),
    (StopWithoutTheRunningCard, test_the_stop_control_is_on_the_running_card),
    (StopNowWithoutTheQuestion, test_the_stop_control_is_on_the_running_card),
    (StillWorkingWithoutTheQuestion, test_the_stop_control_is_on_the_running_card),
    (NoTimerControlInTheTaskView, test_the_stop_control_is_on_the_running_card),
    (DeleteOnTheCard, test_controls_of_the_task_view),
    (DeleteOnlyInTheTaskView, test_controls_of_the_task_view),
    (DeleteOnAListedTaskNotShown, test_controls_of_the_task_view),
    (TickWhateverTheControlIsNow, test_actions_that_had_to_wait),
    (UndoOfAnyStamp, test_actions_that_had_to_wait),
    (MoveBeforeAStepThatIsGone, test_actions_that_had_to_wait),
    (StopOfAnyRunningCard, test_actions_that_had_to_wait),
    (NoCommitBeforeAnActionNotCarriedOut, test_actions_that_had_to_wait),
    (NoteTapOfAnyNote, test_note_taps_that_had_to_wait),
    (UseOfAnyN, test_note_taps_that_had_to_wait),
    (TimePassedDoesNothing, test_midnight_that_no_event_saw),
    (NextChangeIgnoresTheSnooze, test_when_the_screen_next_changes),
    (NextChangeIgnoresTheQuestion, test_when_the_screen_next_changes),
    (CloseOfAnyTaskView, test_close_controls_that_had_to_wait),
    (CloseOfAnyNote, test_close_controls_that_had_to_wait),
    (IconAndPriorityOnTheCard, test_controls_of_the_task_view),
    (StartTimeOnTheCard, test_controls_of_the_task_view),
    (StartTimeOnTheTodoList, test_controls_of_the_task_view),
    (StepsWithoutTheTaskView, test_controls_of_the_task_view),
    (TaskViewControlsNeedTheCardInTheView, test_controls_of_the_task_view),
    (UndoOfALineThatIsNotShown, test_undo_controls),
    (MovedLineOnEveryDay, test_undo_controls),
    (MovedLineOfTheDayInTheTodoView, test_undo_controls),
    (NoMovedLineInTheTodoView, test_undo_controls),
    (DeletedLineOnlyInTheDayView, test_undo_controls),
    (DeletedUndoOnlyInTheDayView, test_undo_controls),
    (SlotsKeptOverMidnight, test_midnight),
    (SlotsBackWhenTheClockGoesBack, test_midnight),
    (OnlyTheLenSlotsEmptiedAtMidnight, test_midnight),
    (OffersOnADayInThePast, test_midnight),
    (PanelStaysOpenOverMidnight, test_midnight),
    (DayTotalTappableWheneverOver, test_midnight),
    (TheViewFollowsToday, test_midnight),
    (MidnightMakesAnEdit, test_midnight),
    (MidnightClosesWhatIsOpen, test_midnight_leaves_what_is_open),
    (MidnightDiscardsTheFields, test_midnight_leaves_what_is_open),
    (TheViewFollowsToday, test_midnight_leaves_what_is_open),
    (NothingMovesInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (NothingOpensInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (EverythingClosesInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (NoBanner, test_controls_in_folder_unavailable_mode),
    (BannerInLowercase, test_controls_in_folder_unavailable_mode),
    (CanEditInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (UndoLinesHiddenInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (MoveInFolderUnavailableMode, test_controls_in_folder_unavailable_mode),
    (ChangeFolderFromEveryView, test_change_the_folder_from_settings),
    (NoFolderChangeInFolderUnavailableMode, test_change_the_folder_from_settings),
    (TheFolderInUseIsCopiedAndTheAppRestarts, test_change_the_folder_from_settings),
    (TheFolderInUseCannotBeUsed, test_change_the_folder_from_settings),
    (NoFolderError, test_change_the_folder_from_settings),
    (FolderErrorInOtherWords, test_change_the_folder_from_settings),
    (FolderErrorStays, test_change_the_folder_from_settings),
    (FolderErrorGoneAfterAReadPass, test_change_the_folder_from_settings),
    (FolderErrorStaysWhenTheActionDoesNothing, test_change_the_folder_from_settings),
    (FolderErrorGoneWhenNothingIsInput, test_change_the_folder_from_settings),
    (ScreenAfterTheAppHasEnded, test_change_the_folder_from_settings),
    (ActsAfterTheAppHasEnded, test_change_the_folder_from_settings),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 10.1, 10.2, 10.7, 10.3, 7.4, 7.5, 5.3, 1.10, 3.10, 0.1
    with pytest.raises(AssertionError):
        test(planted)
