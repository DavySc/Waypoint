"""The Month view on the reference: SPEC.md 10.9, and its parts of 10.2
and 0.1; docs/PLAN.md "Month view and add sheet".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).  They are in
`MONTH_PLANTED`, not `PLANTED`: the random comparison's corpus does not
press the Month view's controls (as it keeps its 1/3 toggle for the
fourteen days, PLAN "Agenda shows two weeks"), so its plants are caught
here and by the vectors of the core (api_ui_ma), not by layer 3.
"""

import pytest

from harness.reference.install import Install
from harness.reference.month import month_grid, month_title
from harness.reference.storage import App
from harness.tests.lists_kit import MONDAY, TUESDAY, count, install, later, raw, task

DECEMBER = "2026-12-01"


def month(a):
    return a.screen()["month"]


def place(a, day):
    """The place of `day` in the grid shown."""
    found = [d for d in month(a)["days"] if d["day"] == day]
    assert len(found) == 1
    return found[0]


def chips(a, day):
    return [(c["task"], c["title"], c["ticked"]) for c in place(a, day)["chips"]]


# ---- 10.9: the grid -----------------------------------------------------------------------

def test_going_to_the_month_view_shows_the_month_of_the_first_day(new=Install):
    # covers: 10.9, 10.2
    a = install(new)
    a.press("show_next_day")                            # Tuesday 8 December
    a.press("show_view", "month")
    shown = a.screen()
    assert shown["view"] == "month" and shown["day"] is None and shown["next_days"] is None
    assert month(a)["month"] == "2026-12" and month(a)["title"] == "December 2026"
    days = month(a)["days"]
    # Monday 30 November to Sunday 3 January: five weeks.
    assert len(days) == 35
    assert [d["day"] for d in days[:2]] == ["2026-11-30", "2026-12-01"]
    assert days[-1]["day"] == "2027-01-03"
    assert [d["number"] for d in days[:3]] == ["30", "1", "2"]
    assert [d["in_month"] for d in (days[0], days[1], days[31], days[32])] == \
        [False, True, True, False]
    assert [d["day"] for d in days if d["today"]] == [MONDAY]
    # The To-do list is beside the month (10.2), with its inputs.
    assert shown["todo"] is not None and shown["todo"]["groups"][0]["create"]["enabled"]
    # The Day view kept its day.
    a.press("show_view", "day")
    assert a.screen()["day"]["day"] == TUESDAY


def test_four_to_six_weeks():
    # covers: 10.9
    assert len(month_grid("2021-02-01")) == 28          # Monday 1 to Sunday 28
    assert len(month_grid("2026-08-01")) == 42          # Saturday 1 to Monday 31
    assert month_title("1970-01-01") == "January 1970"
    assert all(d.weekday() == i % 7 for i, (d, _) in enumerate(month_grid("2026-12-01")))


def test_the_ends_of_the_calendar(new=Install):
    # covers: 10.9
    a = install(new, "1970-01-15")
    a.press("show_view", "month")
    days = month(a)["days"]
    # Monday 29 December 1969 to Wednesday 31: empty places.
    assert [d["day"] for d in days[:4]] == [None, None, None, "1970-01-01"]
    assert days[0] == {"day": None, "number": None, "in_month": False, "today": False,
                       "chips": []}
    a.press("show_previous_month")                      # does nothing
    assert month(a)["month"] == "1970-01"
    b = install(new, "9999-12-20")
    b.press("show_view", "month")
    days = month(b)["days"]
    assert days[-3]["day"] == "9999-12-31" and days[-2]["day"] is None and days[-1]["day"] is None
    b.press("show_next_month")
    assert month(b)["month"] == "9999-12"


def test_chips_in_the_order_of_the_parts(new=Install):
    # covers: 10.9, 4.2
    a = install(new)
    evening = task(a, 1, "Dinner", MONDAY, 3)
    anytime = task(a, 2, "Read", MONDAY, 0)
    morning = task(a, 3, "Run", MONDAY, 1)
    other = task(a, 4, "Shop", TUESDAY, 2)
    gone = task(a, 5, "Old", MONDAY, 0)
    later(a, a.tick, morning)
    later(a, a.delete, gone)
    later(a, a.set_start, evening, 1100)                # 18:20: still the evening
    a.press("show_view", "month")
    assert chips(a, MONDAY) == [(anytime, "Read", False), (morning, "Run", True),
                                (evening, "Dinner", False)]
    assert chips(a, TUESDAY) == [(other, "Shop", False)]
    assert [c["part"] for c in place(a, MONDAY)["chips"]] == [0, 1, 3]   # for a drag (10.9)
    raw(a, anytime, "icon", "book")
    assert place(a, MONDAY)["chips"][0]["icon"] == "book"


# ---- 10.9: the controls -------------------------------------------------------------------

def test_previous_next_and_this_month(new=Install):
    # covers: 10.9, 10.2
    a = install(new)
    a.press("show_view", "month")
    a.press("show_previous_month")
    assert month(a)["month"] == "2026-11"
    a.press("show_next_month")
    a.press("show_next_month")
    assert month(a)["month"] == "2027-01"
    a.press("show_this_month")
    assert month(a)["month"] == "2026-12"
    # Going to the Month view again does nothing; another view forgets the month.
    a.press("show_next_month")
    a.press("show_view", "month")
    assert month(a)["month"] == "2027-01"
    a.press("show_view", "todo")
    a.press("show_view", "month")
    assert month(a)["month"] == "2026-12"
    # The day controls are not shown in the Month view, nor the month's in the Day view.
    a.press("show_next_day")
    assert month(a)["month"] == "2026-12" and a.ui.day == MONDAY
    a.press("show_view", "day")
    a.press("show_next_month")
    assert a.ui.view == "day" and a.ui.month is None


def test_a_tap_on_a_day_goes_to_the_day_view(new=Install):
    # covers: 10.9, 10.2, 0.1
    a = install(new)
    a.press("set_day_count", 3)
    a.press("show_view", "month")
    a.press("show_day", "2026-11-30")                   # a day of the week before the month
    shown = a.screen()
    assert shown["view"] == "day" and shown["day"]["day"] == "2026-11-30"
    assert len(shown["next_days"]) == 2                 # the number of days stays
    # 0.1: only while that day is shown in the Month view.
    a.press("show_view", "month")
    a.press("show_day", "2027-02-10")
    assert a.ui.view == "month"
    a.press("show_view", "day")
    a.press("show_day", "2026-12-05")
    assert a.screen()["day"]["day"] == "2026-11-30"


def test_a_chip_opens_its_task_view_and_can_be_put_elsewhere(new=Install):
    # covers: 10.9, 10.7, 3.6
    a = install(new)
    t = task(a, 1, "Run", MONDAY, 2)
    todo = task(a, 2, "Call")
    a.press("show_view", "month")
    a.press("open_task", t)
    assert a.screen()["task"]["card"]["task"] == t and a.ui.view == "month"
    a.press("close_task", t)
    a.press("put_on_day", t, "2026-12-24", 2)           # dragged onto the 24th, its own part
    assert a.value(t, "place")["day"] == "2026-12-24"
    a.press("put_on_todo", t)
    assert a.value(t, "place") is None
    a.press("put_on_day", todo, "2026-12-09", 0)        # a To-do card onto a day
    assert a.value(todo, "place")["day"] == "2026-12-09"
    # A chip counts as a card shown for nothing else (10.9): no tick, no timer.
    n = count(a)
    a.press("tick", todo)
    a.press("start_timer", todo)
    a.press("delete_task", todo)
    assert count(a) == n
    # A task on a day the month does not show has no chip.
    far = task(a, 3, "Far", "2027-03-01", 0)
    a.press("open_task", far)
    assert a.ui.task is None


def test_a_change_of_month_closes_what_is_open(new=Install):
    # covers: 10.2, 10.9
    a = install(new)
    t = task(a, 1, "Run", MONDAY, 2)
    a.press("show_view", "month")
    a.press("open_task", t)
    a.press("show_next_month")
    assert a.ui.task is None
    a.press("open_add", MONDAY, 0)
    a.press("show_previous_month")
    assert a.ui.add is None


def test_the_todo_list_is_beside_the_month(new=Install):
    # covers: 10.2, 4.1, 0.7
    a = install(new)
    a.press("show_view", "month")
    assert a.screen()["todo"] is not None
    a.field_changed(("create_task", "todo2"), "Call mum")
    a.field_enter(("create_task", "todo2"))
    assert [g["cards"][0]["title"] for g in a.screen()["todo"]["groups"] if g["cards"]] \
        == ["Call mum"]


def test_on_the_app(test=None):
    for each in (test_going_to_the_month_view_shows_the_month_of_the_first_day,
                 test_the_ends_of_the_calendar, test_chips_in_the_order_of_the_parts,
                 test_previous_next_and_this_month, test_a_tap_on_a_day_goes_to_the_day_view,
                 test_a_chip_opens_its_task_view_and_can_be_put_elsewhere,
                 test_a_change_of_month_closes_what_is_open,
                 test_the_todo_list_is_beside_the_month):
        each(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class SundayFirst(Install):
    """10.9: "Monday to Sunday"."""
    def month_days(self):
        days = super().month_days()
        return days[-1:] + days[:-1]


class ChipsByTitle(Install):
    """10.9: "in the order of the parts ... and of 4.2"."""
    def month_days(self):
        days = super().month_days()
        for d in days:
            d["tasks"] = sorted(d["tasks"], key=lambda t: self.value(t, "title"))
        return days


class DoneTasksLeftOut(Install):
    """10.9: "every visible task on that day"."""
    def month_days(self):
        days = super().month_days()
        for d in days:
            d["tasks"] = [t for t in d["tasks"] if self.value(t, "done") is None]
        return days


class MonthKeptWhenLeaving(Install):
    """10.9: "the Month view keeps no month"."""
    def _go(self, view, day, days=None, month=None):
        if view == "month" and month is None and self.ui.month is None:
            month = getattr(self, "_kept_month", None)
        if self.ui.month is not None:
            self._kept_month = self.ui.month
        return super()._go(view, day, days, month)


class DayTapKeepsMonth(Install):
    """10.9: a tap on a day "goes to the Day view"."""
    def _perform(self, name, args):
        if name == "show_day":
            self.ui.day = args[0]
            return None
        return super()._perform(name, args)


class AnyDayTapped(Install):
    """0.1: "a day of the Month view only while that day is shown in it"."""
    def _control(self, name, args):
        if name == "show_day":
            return True
        return super()._control(name, args)


class ChipsCountForEverything(Install):
    """10.9: a chip counts as a card shown "for nothing else"."""
    def card_shown(self, task):
        return super().card_shown(task) or self.chip_shown(task)


class NoEmptyPlaces(Install):
    """10.9: a place before 1970-01-01 "is empty"."""
    def month_days(self):
        return [d for d in super().month_days() if d["day"] is not None]


class ChipPartAnytime(Install):
    """10.9: a chip carries its own part."""
    def _month(self):
        out = super()._month()
        for d in out["days"]:
            for chip in d["chips"]:
                chip["part"] = 0
        return out


class NoTodoInputBesideTheMonth(Install):
    """10.2: the To-do list, with its inputs, is beside the month."""
    def field_shown(self, field):
        if self.ui.view == "month" and field[0] == "create_task":
            return False
        return super().field_shown(field)


MONTH_PLANTED = [
    (ChipPartAnytime, test_chips_in_the_order_of_the_parts),
    (NoTodoInputBesideTheMonth, test_the_todo_list_is_beside_the_month),
    (SundayFirst, test_going_to_the_month_view_shows_the_month_of_the_first_day),
    (ChipsByTitle, test_chips_in_the_order_of_the_parts),
    (DoneTasksLeftOut, test_chips_in_the_order_of_the_parts),
    (MonthKeptWhenLeaving, test_previous_next_and_this_month),
    (DayTapKeepsMonth, test_a_tap_on_a_day_goes_to_the_day_view),
    (AnyDayTapped, test_a_tap_on_a_day_goes_to_the_day_view),
    (ChipsCountForEverything, test_a_chip_opens_its_task_view_and_can_be_put_elsewhere),
    (NoEmptyPlaces, test_the_ends_of_the_calendar),
]


@pytest.mark.parametrize(
    "planted, test", MONTH_PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in MONTH_PLANTED])
def test_planted_bugs_are_caught(planted, test):
    with pytest.raises(AssertionError):
        test(planted)
