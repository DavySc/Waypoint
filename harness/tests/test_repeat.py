"""Repeating tasks on the reference: SPEC.md 2.7 (series, rule days,
occurrences, "this one or all"), 3.11 (set the repeat) and where they
touch 0.1, 3.3-3.8, 4.1-4.3, 5.6, 6.1, 7.5 and 10.7; docs/PLAN.md
"Repeating tasks".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import datetime

import pytest

from harness.reference import items
from harness.reference.fields import TITLE, create_task
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, SUNDAY, TUESDAY, WEDNESDAY, count, install, last, later, raw, step, task, tid)
from harness.tests.test_card_steps import card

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


# ---- 3.11: a task becomes a series ------------------------------------------------

def test_set_the_repeat(new=Install):
    # covers: 3.11, 2.7, 2.6, 4.2, 4.3, 10.7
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
    assert card(a, tue)["texts"][-1]["text"] == "1/2"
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
    # covers: 3.11, 2.7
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


PLANTED = [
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
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 2.7, 3.11
    with pytest.raises(AssertionError):
        test(planted)


@pytest.mark.parametrize("test", [test_set_the_repeat, test_an_occurrence_keeps_its_own,
                                  test_edits_of_the_series, test_time_of_day,
                                  test_stop_and_change_the_repeat, test_move_to_next_day])
def test_on_the_app(test):
    # covers: 2.7, 3.11
    test(App)
