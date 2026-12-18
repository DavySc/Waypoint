"""Repeating tasks on the reference: SPEC.md 2.7 (series, rule days,
occurrences, "this one or all"), 3.13 (set the repeat) and where they
touch 0.1, 3.3-3.8, 4.1-4.3, 5.6, 6.1, 7.5 and 10.7; docs/PLAN.md
"Repeating tasks".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import datetime

import pytest

from harness.reference import items
from harness.reference.fields import TITLE, TYPED_MINUTES, create_task
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, SUNDAY, TUESDAY, WEDNESDAY, count, install, last, later, raw, step, task, tid)
from harness.tests.test_card_steps import card
from harness.tests.test_glance_next import glance, glance_tasks, next_line

THURSDAY, FRIDAY, SATURDAY = "2026-12-10", "2026-12-11", "2026-12-12"
NEXT_MONDAY = "2026-12-14"


def occ(series, day):
    return items.occ_id(series, day)


def occ_write(series, day):
    return (occ(series, day), "occ", {"task": series, "day": day})


def routine(a, every="weekday"):
    """Monday's "Morning routine" with the steps A and B (B ticked), made
    to repeat from its task view; the view then shows 14 days."""
    t = task(a, 1, "Morning routine", MONDAY, 1)
    s = [step(a, 0x30 + n, t, name) for n, name in enumerate("AB")]
    later(a, a.tick_step, s[1])
    later(a, a.press, "open_task", t)
    later(a, a.press, "set_repeat", t, every)
    later(a, a.press, "set_day_count", 14)
    return t, s


def cards_on(a, day):
    """The task ids of the cards of `day` among the days shown."""
    shown = a.screen()
    days = [shown["day"]] + shown["next_days"]
    found = [d for d in days if d["day"] == day]
    return [c["task"] for part in found[0]["parts"] for c in part["cards"]] if found else None


# ---- 2.7: the occurrence id -------------------------------------------------------

def test_the_occurrence_id(new=Install):
    # covers: 2.7
    # FNV-1a, 64 bits, of the 27 bytes: two published vectors, then a pinned one.
    assert items.occ_id("", "a") == "taf63dc4c8601ec8c"
    assert items.occ_id("", "foobar") == "t85944171f73967e8"
    assert occ(tid(1), TUESDAY) == "tcb2b7622d744dc2d"
    assert occ(tid(1), TUESDAY) != occ(tid(1), WEDNESDAY) != occ(tid(2), WEDNESDAY)


# ---- 3.13: a task becomes a series ------------------------------------------------

def test_set_the_repeat(new=Install):
    # covers: 3.13, 2.7, 2.6, 4.2, 4.3, 10.7
    a = install(new)
    t = task(a, 1, "Morning routine", MONDAY, 1)
    s = [step(a, 0x30 + n, t, name) for n, name in enumerate("AB")]
    later(a, a.tick_step, s[1])
    later(a, a.press, "open_task", t)
    later(a, a.press, "unfold_steps", t)
    assert a.screen()["task"]["has_repeat_control"] and a.screen()["task"]["repeat"] is None
    # Never on a task that does not repeat: nothing.
    n = count(a)
    later(a, a.press, "set_repeat", t, None)
    assert count(a) == n
    later(a, a.press, "set_repeat", t, "weekday")
    first = occ(t, MONDAY)
    # One edit: the repeat, then the first occurrence (its `occ`, and the
    # ticks of the steps ticked; `done` null and `pos` 0 are dropped).
    assert last(a) == [(t, "repeat", {"every": "weekday", "until": None}),
                       occ_write(t, MONDAY), (first, s[1], True)]
    assert count(a) == n + 1
    # The series is hidden; its first occurrence shows in its place, with
    # the task view and the fold state.
    assert not a.visible(t) and a.visible(first)
    view = a.screen()["task"]
    assert view is not None and view["card"]["task"] == first and view["repeat"] == "weekday"
    assert [(x["step"], x["ticked"]) for x in view["steps"]] == [(s[0], False), (s[1], True)]
    later(a, a.press, "close_task", first)
    later(a, a.press, "set_day_count", 14)
    assert cards_on(a, MONDAY) == [first]
    assert card(a, first)["fold"] == "unfolded" and card(a, first)["repeat"] == "weekday"
    # Every weekday has one, with every step unticked, the same title,
    # part and steps; the weekend has none.
    for day in (TUESDAY, WEDNESDAY, THURSDAY, FRIDAY, NEXT_MONDAY):
        x = occ(t, day)
        assert cards_on(a, day) == [x]
        shown = card(a, x)
        assert (shown["title"], shown["fold"], shown["texts"][-1]["text"]) == \
            ("Morning routine", "folded", "0/2")
        assert a.value(x, "place") == {"day": day, "part": 1, "start": None,
                                       "at": a.value(t, "place")["at"]}
    assert cards_on(a, SATURDAY) == [] and cards_on(a, SUNDAY) == []
    assert card(a, t) is None
    # Nothing of them was written.
    assert count(a) == n + 1


def test_rule_days(new=Install):
    # covers: 2.7
    a = install(new)

    def days(first, every, until=None, count=12, step=1):
        t = task(a, 100 + len(a.task_ids()), "r", first, 0)
        later(a, a.set_repeat, t, every)
        if until is not None:
            raw(a, t, "repeat", {"every": every, "until": until})
        out, d = [], items.to_date(first)
        for _ in range(count * step):
            day = items.to_day(d)
            if a.is_rule_day(t, day):
                out.append(day[5:])
            d += datetime.timedelta(days=1)
        return out

    assert days(SATURDAY, "weekday", count=10) == [
        "12-12", "12-14", "12-15", "12-16", "12-17", "12-18", "12-21"]
    assert days(WEDNESDAY, "week", count=22) == ["12-09", "12-16", "12-23", "12-30"]
    assert days(MONDAY, "day", until=WEDNESDAY) == ["12-07", "12-08", "12-09"]
    assert days("2027-01-31", "month", count=100) == ["01-31", "02-28", "03-31", "04-30"]
    assert days("2028-01-30", "month", count=70) == ["01-30", "02-29", "03-30"]
    # A first day after `until` is no rule day either.
    assert days(MONDAY, "day", until="2026-12-06") == []
    # The last month there is (10.2: 9999-12-31 is the last day).
    assert items.rule_day({"every": "month", "until": None}, "9999-10-31", "9999-12-31")
    assert not items.rule_day({"every": "month", "until": None}, "9999-10-31", "9999-12-30")


# ---- 2.7: what an occurrence keeps of its own -------------------------------------

def test_an_occurrence_keeps_its_own(new=Install):
    # covers: 2.7, 3.4, 3.5, 3.8, 0.1, 7.5
    a = install(new)
    t, s = routine(a)
    tue, wed = occ(t, TUESDAY), occ(t, WEDNESDAY)
    later(a, a.press, "tick", tue)
    assert last(a) == [occ_write(t, TUESDAY), (tue, "done", a.now())]
    assert card(a, tue)["ticked"] and not card(a, wed)["ticked"]
    # A step's tick of one occurrence, from its card.
    later(a, a.press, "unfold_steps", tue)
    later(a, a.press, "unfold_steps", wed)
    later(a, a.press, "tick_step_of", tue, s[0])
    assert last(a) == [(tue, s[0], True)]           # `occ` is there: dropped
    assert [x["ticked"] for x in card(a, tue)["steps"]] == [True, False]
    assert [x["ticked"] for x in card(a, wed)["steps"]] == [False, False]
    # Ticked today: untimed today, so text 5 of 10.7 (6.6) follows k/n.
    assert [x["text"] for x in card(a, tue)["texts"]][-2:] == ["1/2", "how long?"]
    # 0.1: the tick control of another occurrence's card is not this one's.
    n = count(a)
    later(a, a.press, "untick_step_of", wed, s[0])
    later(a, a.press, "tick_step_of", occ(t, SATURDAY), s[0])
    assert count(a) == n
    # wp_tick_step on a card: the step's own task, the series, has none.
    later(a, a.press, "tick_step", s[0])
    assert count(a) == n
    # In the task view, the step is the open occurrence's.
    later(a, a.press, "open_task", wed)
    later(a, a.press, "tick_step", s[1])
    assert last(a) == [occ_write(t, WEDNESDAY), (wed, s[1], True)]
    # Delete deletes this one; Undo brings it back.
    later(a, a.press, "delete_task", wed)
    assert last(a) == [(wed, "deleted", True)]
    assert cards_on(a, WEDNESDAY) == [] and cards_on(a, THURSDAY) == [occ(t, THURSDAY)]
    deleted = a.screen()["deleted"]
    assert deleted["text"] == "Deleted Morning routine · Undo"
    later(a, a.press, "undo", wed, "deleted", tuple(deleted["stamp"]))
    assert cards_on(a, WEDNESDAY) == [wed]


def test_two_devices_tick_one_occurrence(new=Install):
    # covers: 2.7, 1.5, S1
    a = install(new)
    t, s = routine(a)
    b = Install("b" * 16, a.clock.clone(), a.rng.clone())
    for line in bytes(a.log if not isinstance(a, App) else a._own_log()).splitlines(True):
        b.apply_line(line)
    tue = occ(t, TUESDAY)
    later(a, a.tick, tue)
    later(b, b.tick, tue)
    later(b, b.tick_step, s[0], tue)
    for line in bytes(b.log).splitlines(True):
        a.apply_line(line)
    a.refresh()
    # One task for Tuesday, ticked, with the step ticked on the other device.
    assert cards_on(a, TUESDAY) == [tue]
    assert card(a, tue)["ticked"] and a.step_ticked(tue, s[0])


def test_a_rule_and_no_day_is_a_todo_task(new=Install):
    # covers: 2.7, 2.6, 4.1, 1.5, S1
    # docs/PLAN.md D-R-15: one device sets the repeat while another puts
    # the same task on the To-do list.  After the merge the task is shown
    # (on the To-do list), not lost; on a day again it is a series again.
    a = install(new)
    t = task(a, 1, "Morning routine", MONDAY, 1)
    s = step(a, 0x30, t, "A")
    b = Install("b" * 16, a.clock.clone(), a.rng.clone())
    for line in bytes(a.log).splitlines(True):
        b.apply_line(line)
    later(a, a.press, "open_task", t)
    later(a, a.press, "set_repeat", t, "day")
    later(b, b.put_on_todo, t)
    later(b, b.tick_step, s)
    for line in bytes(b.log).splitlines(True):
        a.apply_line(line)
    a.refresh()
    later(a, a.press, "set_day_count", 14)
    assert a.value(t, "repeat") == {"every": "day", "until": None}
    assert not a.is_series(t) and a.visible(t) and not a.visible(occ(t, MONDAY))
    assert [x for _, group in a.todo_list() for x in group] == [t]
    assert cards_on(a, MONDAY) == [] and cards_on(a, TUESDAY) == []
    # A task of the To-do list like any other: its own steps and ticks, no
    # repeat control.
    later(a, a.press, "show_view", "todo")
    later(a, a.press, "open_task", t)
    view = a.screen()["task"]
    assert view["card"]["task"] == t and not view["has_repeat_control"]
    assert view["repeat"] is None and [x["ticked"] for x in view["steps"]] == [True]
    # On Wednesday: a series from Wednesday, every step unticked.
    later(a, a.press, "put_on_day", t, WEDNESDAY, 2)
    later(a, a.press, "show_view", "day")
    assert a.is_series(t) and not a.visible(t) and not any(group for _, group in a.todo_list())
    assert cards_on(a, TUESDAY) == [] and cards_on(a, WEDNESDAY) == [occ(t, WEDNESDAY)]
    assert cards_on(a, THURSDAY) == [occ(t, THURSDAY)]
    assert not a.step_ticked(occ(t, WEDNESDAY), s)


# ---- 2.7: "this one or all" ----------------------------------------------------

def test_edits_of_the_series(new=Install):
    # covers: 2.7, 3.3, 3.8, 7.5, 8.5
    a = install(new)
    t, s = routine(a)
    tue, wed = occ(t, TUESDAY), occ(t, WEDNESDAY)
    later(a, a.press, "open_task", tue)
    later(a, a.press, "set_icon", tue, "health")
    assert last(a) == [(t, "icon", "health")]
    a.field_changed(TITLE, "Routine")
    later(a, a.field_enter, TITLE)
    assert last(a) == [(t, "title", "Routine")]
    later(a, a.set_length, tue, 45)
    assert last(a) == [(t, "len", 45)]
    later(a, a.create_step, tue, "C")
    assert a.value(last(a)[0][0], "task") == t
    later(a, a.press, "close_task", tue)
    for x in (occ(t, MONDAY), tue, wed):
        shown = card(a, x)
        assert (shown["icon"], shown["title"], shown["texts"][0]["text"],
                shown["texts"][-1]["text"]) == ("health", "Routine", "45 min", "0/3")[:3] + (
            "1/3" if x == occ(t, MONDAY) else "0/3",)
        # 7.5: the length offer is the series', on every card.
        assert shown["len_undo"] == "Changed from no length · Undo"
        assert shown["len_undo_stamp"] == list(a.entry(t, "len"))
    later(a, a.press, "undo", wed, "len", tuple(card(a, wed)["len_undo_stamp"]))
    assert last(a) == [(t, "len", 0)] and card(a, tue)["len_undo"] is None


def test_time_of_day(new=Install):
    # covers: 2.7, 3.6, 3.7
    a = install(new)
    t, s = routine(a)
    tue, wed, thu = occ(t, TUESDAY), occ(t, WEDNESDAY), occ(t, THURSDAY)
    at = a.value(t, "place")["at"]
    # The start time of an occurrence that follows its series: the series'.
    later(a, a.press, "open_task", tue)
    later(a, a.press, "set_start", tue, 7 * 60)
    assert last(a) == [(t, "place", {"day": MONDAY, "part": 1, "start": 420, "at": at})]
    for x, day in ((tue, TUESDAY), (thu, THURSDAY)):
        assert a.value(x, "place") == {"day": day, "part": 1, "start": 420, "at": at}
    # The part control with its own day: the series' place.
    later(a, a.press, "put_on_day", tue, TUESDAY, 3)
    assert last(a) == [(t, "place", {"day": MONDAY, "part": 3, "start": None, "at": at})]
    assert a.value(thu, "place")["part"] == 3
    # Another day: this occurrence, which then has its own place.
    later(a, a.press, "put_on_day", tue, WEDNESDAY, 3)
    assert last(a) == [occ_write(t, TUESDAY),
                       (tue, "place", {"day": WEDNESDAY, "part": 3, "start": None,
                                       "at": a.now()})]
    assert cards_on(a, TUESDAY) == [] and set(cards_on(a, WEDNESDAY)) == {tue, wed}
    later(a, a.press, "set_start", tue, 19 * 60)
    assert last(a)[0][0] == tue and a.value(wed, "place")["start"] is None


def test_never_on_the_todo_list(new=Install):
    # covers: 2.7, 3.6, 4.1
    a = install(new)
    t, s = routine(a)
    tue = occ(t, TUESDAY)
    n = count(a)
    later(a, a.press, "drop_on_todo", tue, None)
    later(a, a.put_on_todo, tue)
    later(a, a.press, "open_task", tue)
    later(a, a.press, "put_on_todo", tue)
    assert count(a) == n and not any(group for _, group in a.todo_list())
    # A drop onto another day of the view moves it.
    later(a, a.press, "close_task", tue)
    later(a, a.press, "drop_on_day", tue, SATURDAY, 2, None)
    assert cards_on(a, SATURDAY) == [tue] and cards_on(a, TUESDAY) == []


def test_stop_and_change_the_repeat(new=Install):
    # covers: 3.13, 2.7
    a = install(new)
    t, s = routine(a)
    wed = occ(t, WEDNESDAY)
    later(a, a.tick, occ(t, FRIDAY))
    later(a, a.press, "open_task", wed)
    later(a, a.press, "set_repeat", wed, None)
    assert last(a) == [(t, "repeat", {"every": "weekday", "until": WEDNESDAY})]
    assert a.screen()["task"]["repeat"] is None
    assert cards_on(a, THURSDAY) == [] and cards_on(a, FRIDAY) == []
    assert card(a, occ(t, TUESDAY))["repeat"] == "weekday"
    # Again from Wednesday: a rule starts it again, the tick of Friday is back.
    later(a, a.press, "set_repeat", wed, "day")
    assert last(a) == [(t, "repeat", {"every": "day", "until": None})]
    assert cards_on(a, SATURDAY) == [occ(t, SATURDAY)] and card(a, occ(t, FRIDAY))["ticked"]
    # Every week from the first day: Wednesday is not one; its view closes.
    later(a, a.press, "set_repeat", wed, "week")
    assert a.screen()["task"] is None
    assert cards_on(a, NEXT_MONDAY) == [occ(t, NEXT_MONDAY)] and cards_on(a, TUESDAY) == []


def test_move_to_next_day(new=Install):
    # covers: 5.3, 5.6, 2.7, 7.5
    a = install(new)
    t, s = routine(a, "day")
    later(a, a.press, "close_task", occ(t, MONDAY))
    later(a, a.press, "open_task", occ(t, MONDAY))
    later(a, a.set_length, occ(t, MONDAY), 600)
    later(a, a.press, "close_task", occ(t, MONDAY))
    tue = occ(t, TUESDAY)
    later(a, a.press, "open_panel", TUESDAY)
    assert [o["task"] for o in a.screen()["panel"]] == [tue]
    later(a, a.press, "move_to_next_day", tue)
    assert last(a) == [occ_write(t, TUESDAY),
                       (tue, "place", {"day": WEDNESDAY, "part": 1, "start": None,
                                       "at": a.now()})]
    assert set(cards_on(a, WEDNESDAY)) == {tue, occ(t, WEDNESDAY)}
    assert a.screen()["day"]["moved"] is None
    assert a.screen()["next_days"][0]["moved"]["text"] == \
        "Moved Morning routine to Wednesday · Undo"


def test_timer_and_usually(new=Install):
    # covers: 6.1, 8.2, 2.7
    a = install(new)
    t, s = routine(a, "day")
    later(a, a.press, "close_task", occ(t, MONDAY))
    tue = occ(t, TUESDAY)
    later(a, a.press, "start_timer", tue)
    assert last(a) == [occ_write(t, TUESDAY), ("r" + a.id, "run",
                                               {"task": tue, "start": a.now()})]
    assert card(a, tue)["timer"] == "stop"
    for day in (MONDAY, TUESDAY, WEDNESDAY):
        x = occ(t, day)
        later(a, a.start_timer, x)
        a.clock.advance(20 * 60_000)
        later(a, a.tick, x)
    later(a, a.set_length, occ(t, THURSDAY), 60)
    # The three past occurrences share the title: "usually 20 min".
    assert a.usually(occ(t, THURSDAY)) == 20


def test_timer_glance_and_next_task(new=Install):
    # covers: 6.1, 6.4, 10.8, 10.10, 3.13, 2.7
    a = install(new)
    t, s = routine(a)
    later(a, a.press, "close_task", occ(t, MONDAY))
    mon, tue = occ(t, MONDAY), occ(t, TUESDAY)
    # The glance (today and tomorrow) and the next task show the occurrences of their days.
    assert [c[0] for c in glance_tasks(a)] == [mon]
    assert [c[0] for c in glance_tasks(a, 1)] == [tue]
    assert glance(a)["next"] == mon
    assert next_line(a) == {"task": mon, "text": "Next: Morning routine"}
    # A timer on tomorrow's occurrence, started from the glance: its `occ`, then the run.
    later(a, a.press, "start_timer", tue)
    assert last(a) == [occ_write(t, TUESDAY), ("r" + a.id, "run",
                                               {"task": tue, "start": a.now()})]
    assert glance(a)["running"]["task"] == tue and glance(a)["next"] is None
    a.clock.advance(25 * 60_000)
    later(a, a.press, "stop_timer")
    # Measured minutes are the occurrence's own (6.4), not the series' or another day's.
    assert [a.measured_minutes(x) for x in (tue, mon, t)] == [25, 0, 0]
    later(a, a.press, "start_timer", mon)       # the first occurrence has its `occ`
    assert last(a) == [("r" + a.id, "run", {"task": mon, "start": a.now()})]
    a.clock.advance(5 * 60_000)
    later(a, a.tick, mon)
    assert a.measured_minutes(mon) == 5 and a.own_run() is None
    assert glance(a)["next"] is None            # tomorrow's is no next task of today
    # Setting a repeat on a plain task whose timer runs stops the timer (3.13, timer rule).
    other = task(a, 2, "Read", MONDAY, 2)
    later(a, a.press, "start_timer", other)
    a.clock.advance(10 * 60_000)
    later(a, a.press, "open_task", other)
    later(a, a.press, "set_repeat", other, "day")
    assert a.own_run() is None and last(a)[-1] == ("r" + a.id, "run", None)
    assert a.measured_minutes(other) == 10 and a.measured_minutes(occ(other, MONDAY)) == 0
    assert glance(a)["next"] == occ(other, MONDAY)


def test_time_entered_after_the_fact(new=Install):
    # covers: 6.6, 7.5, 8.2, 10.10, 2.7
    a = install(new)                            # Monday 09:00
    t, s = routine(a, "day")
    later(a, a.press, "close_task", occ(t, MONDAY))
    mon, tue, wed = occ(t, MONDAY), occ(t, TUESDAY), occ(t, WEDNESDAY)
    # 10.10: an occurrence whose start (the series' time of day) is after now is skipped.
    other = task(a, 2, "Other", MONDAY, 2)
    assert next_line(a)["task"] == mon
    later(a, a.set_start, mon, 600)             # the series': every occurrence at 10:00
    assert next_line(a)["task"] == other
    later(a, a.set_start, mon, 540)
    assert next_line(a)["task"] == mon
    # 6.6: tomorrow's occurrence ticked now is untimed today; the series and the others not.
    later(a, a.tick, tue)
    assert a.untimed_today(tue)
    assert not any(a.untimed_today(x) for x in (t, mon, wed))
    later(a, a.press, "open_task", tue)
    a.field_changed(TYPED_MINUTES, "30")
    later(a, a.press, "save_typed_minutes", tue, a.value(tue, "done"))
    item, field, value = last(a)[-1]
    done = a.value(tue, "done")
    assert field == "seg" and value == {"task": tue, "by": a.id, "start": done - 30 * 60_000,
                                        "end": done, "typed": True}
    assert not a.untimed_today(tue) and a.screen()["task"]["typed"] is None
    # Its Undo is on the cards of that occurrence only (7.5).
    assert card(a, tue)["typed_undo"]["item"] == item
    assert card(a, wed)["typed_undo"] is None and card(a, mon)["typed_undo"] is None
    # 8.2: the typed minutes of two occurrences are two samples of the series' title.
    later(a, a.press, "close_task", tue)
    later(a, a.tick, wed)
    later(a, a.press, "open_task", wed)
    a.field_changed(TYPED_MINUTES, "52")
    later(a, a.press, "save_typed_minutes", wed, a.value(wed, "done"))
    assert a.usually(occ(t, THURSDAY)) == 50


def test_the_glance_on_rule_days(new=Install):
    # covers: 10.8, 2.7
    a = install(new, FRIDAY)
    t = task(a, 1, "Stretch", FRIDAY, 1)
    later(a, a.press, "open_task", t)
    later(a, a.press, "set_repeat", t, "weekday")
    assert [c[0] for c in glance_tasks(a)] == [occ(t, FRIDAY)]
    assert glance_tasks(a, 1) == []             # Saturday is no rule day of "weekday"
    later(a, a.press, "set_repeat", occ(t, FRIDAY), "day")
    assert [c[0] for c in glance_tasks(a, 1)] == [occ(t, SATURDAY)]
    later(a, a.press, "set_repeat", occ(t, FRIDAY), None)   # Never: Friday's is the last
    assert [c[0] for c in glance_tasks(a)] == [occ(t, FRIDAY)] and glance_tasks(a, 1) == []


# ---- 4.5: a task that repeats is not suggested (docs/PLAN.md D-R-17) ---------------

def suggested(a):
    return [(s["title"], s["reason"]) for s in a.screen()["todo"]["suggested"]]


def test_a_repeating_task_is_not_suggested(new=Install):
    # covers: 4.5, 2.7
    a = install(new)                            # Monday 2026-12-07
    later(a, a.press, "show_view", "todo")
    # A task made before the series whose next step has the routine's key.
    x = task(a, 5, "Frames", MONDAY, 2)
    s1 = step(a, 0x40, x, "outline")
    step(a, 0x41, x, "morning  ROUTINE")
    later(a, a.tick_step, s1)
    assert suggested(a) == [("morning  ROUTINE", "Next step of Frames")]
    # The routine of every Monday since 9 November, done on three of them.
    t = task(a, 1, "Morning routine", "2026-11-09", 1)
    later(a, a.set_repeat, t, "week")
    for day in ("2026-11-09", "2026-11-16", "2026-11-23"):
        later(a, a.tick, occ(t, day))
    # Its key is taken: no "Usual on Mondays" from its own past days, and no
    # next step with its key.
    assert a.value(t, "repeat") == {"every": "week", "until": None}
    assert suggested(a) == []
    # Whatever is done to today's occurrence.
    later(a, a.delete, occ(t, MONDAY))
    assert suggested(a) == []
    # Stopped after 30 November (Never on that occurrence): from then on it
    # is history like any other.  The series still counts for its
    # occurrences in the test of the next steps: it was created after x.
    later(a, a.set_repeat, occ(t, "2026-11-30"), None)
    assert a.value(t, "repeat") == {"every": "week", "until": "2026-11-30"}
    assert suggested(a) == [("Morning routine", "Usual on Mondays")]
    # Stopped today: today is still a day of it.
    later(a, a.set_repeat, occ(t, "2026-11-30"), "week")
    later(a, a.set_repeat, occ(t, MONDAY), None)
    assert a.value(t, "repeat") == {"every": "week", "until": MONDAY}
    assert suggested(a) == []
    # A series that starts later takes its key from now on (its first day).
    later(a, a.set_repeat, occ(t, "2026-11-30"), None)
    u = task(a, 2, "morning routine", NEXT_MONDAY, 1)
    assert suggested(a) == []                   # u itself is ahead (4.5)
    later(a, a.set_repeat, u, "day")
    assert suggested(a) == []
    raw(a, u, "repeat", {"every": "day", "until": SUNDAY})
    assert suggested(a) == []                   # an `until` before its first day
    # A series with no title or deleted takes nothing.
    later(a, a.delete, occ(u, NEXT_MONDAY))
    assert suggested(a) == []
    raw(a, u, "deleted", True)
    assert suggested(a) == [("Morning routine", "Usual on Mondays")]
    # The occurrences nothing was written to are visible tasks too (2.7), made
    # when their series was: a stopped series whose only written occurrence
    # is deleted still leaves out the next step of an older task.
    y = task(a, 6, "Deck", MONDAY, 2)
    s2 = step(a, 0x42, y, "slides")
    step(a, 0x43, y, "Pack bag")
    later(a, a.tick_step, s2)
    assert suggested(a) == [("Pack bag", "Next step of Deck"),
                            ("Morning routine", "Usual on Mondays")]
    v = task(a, 3, "pack bag", "2026-11-10", 1)
    later(a, a.set_repeat, v, "day")
    assert suggested(a) == [("Morning routine", "Usual on Mondays")]
    later(a, a.set_repeat, occ(v, "2026-11-12"), None)
    later(a, a.delete, occ(v, "2026-11-10"))
    assert a.visible(occ(v, "2026-11-11")) and not a.visible(occ(v, "2026-11-10"))
    assert suggested(a) == [("Morning routine", "Usual on Mondays")]


def test_the_next_step_of_an_occurrence(new=Install):
    # covers: 4.5, 4.3, 2.7
    a = install(new)
    t, s = routine(a)                           # B is ticked on Monday's
    later(a, a.press, "close_task", occ(t, MONDAY))
    later(a, a.press, "show_view", "todo")
    assert suggested(a) == [("A", "Next step of Morning routine")]
    # The ticks are the occurrence's (4.3), not the `done` of the series' steps.
    later(a, a.tick_step, s[0], occ(t, MONDAY))
    assert suggested(a) == []
    later(a, a.untick_step, s[1], occ(t, MONDAY))
    assert suggested(a) == [("B", "Next step of Morning routine")]
    later(a, a.untick_step, s[0], occ(t, MONDAY))
    assert suggested(a) == []                   # none ticked on it


# ---- planted bugs (TEST-5) -----------------------------------------------------

class SeriesShown(Install):
    def visible(self, task):
        if self.is_series(task):
            return self._own(task, "title") != ""
        return super().visible(task)


class WeekdayIncludesSaturday(Install):
    def is_rule_day(self, series, day):
        return super().is_rule_day(series, day) or (
            self._own(series, "place") is not None and day > self._own(series, "place")["day"]
            and items.to_date(day).weekday() == 5)


class MonthSkipsShortMonths(Install):
    def is_rule_day(self, series, day):
        first = self._own(series, "place")["day"]
        return super().is_rule_day(series, day) and (
            self._own(series, "repeat")["every"] != "month" or day[8:] == first[8:])


class NoOccWrite(Install):
    def with_occ(self, writes):
        return list(writes)


class StepTicksShared(Install):
    def step_ticked(self, task, step):
        return self.value(step, "done")


class EditsWriteTheOccurrence(Install):
    def series_of(self, task):
        return task


class OnTheTodoList(Install):
    def occurrence(self, task):
        if getattr(self, "_todo", False):
            return None
        return super().occurrence(task)

    def _put(self, task, day, part, positioned, before):
        self._todo = day is None
        try:
            return super()._put(task, day, part, positioned, before)
        finally:
            self._todo = False


class NeverForgetsTheRule(Install):
    def set_repeat(self, task, every):
        occ = self.occurrence(task)
        if occ is not None and every is None:
            self._act(self.now(), [(occ[0], "repeat", None)])
            return
        super().set_repeat(task, every)


class StartOfThisOneOnly(Install):
    def follows(self, task):
        return False


class TaskViewClosesOnRepeat(Install):
    def _set_repeat(self, task, every):
        self.set_repeat(task, every)


class FirstOccurrenceForgetsTicks(Install):
    _making = False

    def set_repeat(self, task, every):
        self._making = self.occurrence(task) is None
        try:
            return super().set_repeat(task, every)
        finally:
            self._making = False

    def _act(self, now, writes, creating=False):
        if self._making:
            writes = [w for w in writes if not (items.kind_of(w[1]) == "s" and w[2] is True)]
        return super()._act(now, writes, creating)


class LenUndoOnFirstOnly(Install):
    def len_undo_line(self, task):
        if self.occurrence(task) is not None and self.occurrence(task)[1] != MONDAY:
            return None
        return super().len_undo_line(task)


class SeriesWithoutADay(Install):
    def is_series(self, task):
        return (items.kind_of(task) == "t" and self.occurrence(task) is None
                and self._own(task, "repeat") is not None)

    def is_rule_day(self, series, day):
        return self._own(series, "place") is not None and super().is_rule_day(series, day)


class OccurrenceIdOfTheDayOnly(Install):
    def occurrences_on(self, day):
        return [t for t in super().occurrences_on(day) if items.to_date(day).weekday() != 5]


class RepeatingTaskSuggested(Install):
    def still_repeats(self, series, today):
        return False


class SeriesForgottenByTheNextSteps(Install):
    def series_created(self):
        return []


class NextStepByTheSeriesSteps(Install):
    def open_steps(self, task):
        return [s for s in self.steps(task) if not self.value(s, "done")]


class TimerGoesOnOnTheSeries(Install):
    def _timer_rule(self, task, now):
        if self.occurrence(task) is None and self.value(task, "place") is not None:
            return []
        return super()._timer_rule(task, now)


class TimerOnTheSeries(Install):
    def start_timer(self, task):
        occ = self.occurrence(task)
        return super().start_timer(task if occ is None else occ[0])


class TypedOnTheSeries(Install):
    def save_typed(self, task, m):
        occ = self.occurrence(task)
        return super().save_typed(task if occ is None else occ[0], m)


class StoppedSeriesKeepsItsKey(Install):
    def still_repeats(self, series, today):
        return True


PLANTED = [
    (RepeatingTaskSuggested, test_a_repeating_task_is_not_suggested),
    (SeriesForgottenByTheNextSteps, test_a_repeating_task_is_not_suggested),
    (StoppedSeriesKeepsItsKey, test_a_repeating_task_is_not_suggested),
    (NextStepByTheSeriesSteps, test_the_next_step_of_an_occurrence),
    (SeriesShown, test_set_the_repeat),
    (WeekdayIncludesSaturday, test_set_the_repeat),
    (WeekdayIncludesSaturday, test_rule_days),
    (MonthSkipsShortMonths, test_rule_days),
    (NoOccWrite, test_an_occurrence_keeps_its_own),
    (NoOccWrite, test_move_to_next_day),
    (StepTicksShared, test_an_occurrence_keeps_its_own),
    (EditsWriteTheOccurrence, test_edits_of_the_series),
    (OnTheTodoList, test_never_on_the_todo_list),
    (NeverForgetsTheRule, test_stop_and_change_the_repeat),
    (StartOfThisOneOnly, test_time_of_day),
    (TaskViewClosesOnRepeat, test_set_the_repeat),
    (FirstOccurrenceForgetsTicks, test_set_the_repeat),
    (LenUndoOnFirstOnly, test_edits_of_the_series),
    (OccurrenceIdOfTheDayOnly, test_stop_and_change_the_repeat),
    (SeriesWithoutADay, test_a_rule_and_no_day_is_a_todo_task),
    (TimerGoesOnOnTheSeries, test_timer_glance_and_next_task),
    (TimerOnTheSeries, test_timer_glance_and_next_task),
    (WeekdayIncludesSaturday, test_the_glance_on_rule_days),
    (TypedOnTheSeries, test_time_entered_after_the_fact),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 2.7, 3.13
    with pytest.raises(AssertionError):
        test(planted)


@pytest.mark.parametrize("test", [test_set_the_repeat, test_an_occurrence_keeps_its_own,
                                  test_edits_of_the_series, test_time_of_day,
                                  test_stop_and_change_the_repeat, test_move_to_next_day,
                                  test_a_repeating_task_is_not_suggested,
                                  test_the_next_step_of_an_occurrence,
                                  test_timer_glance_and_next_task,
                                  test_the_glance_on_rule_days,
                                  test_time_entered_after_the_fact])
def test_on_the_app(test):
    # covers: 2.7, 3.13
    test(App)
