"""The glance and the next task on the reference: SPEC.md 10.8, 10.10 and
0.1 (their controls, also when an action had to wait); docs/PLAN.md
"Glance, next task, usual length (edge batch)".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, THURSDAY, TUESDAY, count, install, last, later, raw, step, task, tid)
from harness.tests.screen_kit import M

VIEWS = ("day", "todo", "settings")


def glance(a):
    return a.screen()["glance"]


def glance_tasks(a, day=0):
    """The tasks of the cards of a day of the glance, with part, start, len."""
    return [(c["card"]["task"], c["part"], c["start"], c["len"])
            for c in glance(a)["days"][day]["cards"]]


def glance_card(a, t):
    """The card of `t` on the glance's days, or None."""
    found = [c["card"] for d in glance(a)["days"] for c in d["cards"] if c["card"]["task"] == t]
    return found[0] if found else None


def view_card(a, t):
    shown = a.screen()
    days = [shown["day"]] + (shown["next_days"] or []) if shown["day"] else []
    found = [c for day in days for part in day["parts"] for c in part["cards"]
             if c["task"] == t]
    return found[0] if found else None


def week(a):
    """Tasks on Monday (today), Tuesday and Thursday, and on the To-do list."""
    late = task(a, 1, "Late", MONDAY, 3)
    morning = task(a, 2, "Morning", MONDAY, 1)
    timed = task(a, 3, "Timed", MONDAY, 1)
    later(a, a.set_start, timed, 480)
    anytime = task(a, 4, "Anytime", MONDAY, 0)
    tuesday = task(a, 5, "Tuesday", TUESDAY, 2)
    thursday = task(a, 6, "Thursday", THURSDAY, 1)
    listed = task(a, 7, "Listed")
    return late, morning, timed, anytime, tuesday, thursday, listed


# ---- 10.8: what the glance holds --------------------------------------------------------

def test_the_glance(new=Install):
    # covers: 10.8, 4.2, 10.2, 5.2
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    later(a, a.set_length, morning, 45)
    later(a, a.tick, anytime)
    s1, s2 = step(a, 8, morning, "first"), step(a, 9, morning, "second")
    later(a, a.tick_step, s2)
    n = count(a)
    for view in VIEWS:
        later(a, a.press, "show_view", view)
        g = glance(a)
        assert [(d["day"], d["weekday"], d["date"]) for d in g["days"]] == [
            (MONDAY, "Monday", "7 December 2026"), (TUESDAY, "Tuesday", "8 December 2026")]
        # The order of the Day view, through the parts; done cards too.
        assert glance_tasks(a) == [(anytime, 0, None, 0), (timed, 1, 480, 0),
                                   (morning, 1, None, 45), (late, 3, None, 0)]
        assert glance_tasks(a, 1) == [(tuesday, 2, None, 0)]
        # 5.2, never tappable here (the panel is the Day view's).
        assert g["days"][0]["line"] == {"text": "7 h 15 free", "colour": "plain",
                                        "tappable": False}
        # Folding does not apply: every visible step, no fold control.
        card = glance_card(a, morning)
        assert card["fold"] is None
        assert [(s["step"], s["title"], s["ticked"]) for s in card["steps"]] == [
            (s1, "first", False), (s2, "second", True)]
        assert card["texts"][-1]["text"] == "1/2" and card["timer"] == "start"
        assert glance_card(a, anytime)["ticked"] is True
        assert (g["running"], g["run_start"]) == (None, None)
    # Over, with an offer: amber, still not tappable.
    later(a, a.set_length, late, 600)
    assert a.offers(MONDAY) and glance(a)["days"][0]["line"] == {
        "text": "2 h 45 over", "colour": "amber", "tappable": False}
    n = count(a)
    # The cards are those of the view, but for the steps and the fold.
    later(a, a.press, "show_view", "day")
    later(a, a.press, "unfold_steps", morning)
    assert view_card(a, morning)["fold"] == "unfolded"
    assert dict(view_card(a, morning), fold=None) == glance_card(a, morning)
    later(a, a.press, "fold_steps", morning)
    assert glance_card(a, morning)["steps"] != [] and view_card(a, morning)["steps"] == []
    # The Day view on another day, or a task view: the glance is the same.
    g = glance(a)
    later(a, a.press, "show_next_day")
    later(a, a.press, "set_day_count", 3)
    later(a, a.press, "open_task", tuesday)
    assert glance(a) == g
    # Reading it changes nothing.
    assert count(a) == n


def test_the_glance_follows_today(new=Install):
    # covers: 10.8, 9.1
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    a.clock.advance(24 * 3_600_000)
    a.time_passed()
    assert [d["day"] for d in glance(a)["days"]] == [TUESDAY, "2026-12-09"]
    assert glance_tasks(a) == [(tuesday, 2, None, 0)] and glance_tasks(a, 1) == []
    # The last day of the calendar has no day after it.
    b = install(new, "9999-12-31")
    t = task(b, 1, "Last", "9999-12-31", 0)
    assert [d["day"] for d in glance(b)["days"]] == ["9999-12-31"]
    assert glance_tasks(b) == [(t, 0, None, 0)]


def test_the_running_card_on_the_glance(new=Install):
    # covers: 10.8, 10.3, 10.4
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    for t in (thursday, listed, morning):
        later(a, a.press, "show_view", "day")
        later(a, a.press, "show_today")
        if t == thursday:
            for _ in range(3):
                later(a, a.press, "show_next_day")
        if t == listed:
            later(a, a.press, "show_view", "todo")
        later(a, a.press, "start_timer", t)
        start = a.now()
        a.clock.advance(2 * M)
        for view in VIEWS:
            later(a, a.press, "show_view", view)
            g = glance(a)
            assert g["running"] is not None and g["running"]["task"] == t
            assert g["run_start"] == start
            assert g["running"]["timer"] == "stop" and g["running"]["timer_display"] == "2:00"
            assert g["running"]["fold"] is None
        # Wherever its task is, it is there; on today's or tomorrow's
        # cards too when its task is there.
        assert (glance_card(a, t) is not None) == (t == morning)
        if t == morning:
            assert glance_card(a, t) == g["running"]
    # Its task done elsewhere, or no run: none.
    raw(a, morning, "done", a.now())
    assert (glance(a)["running"], glance(a)["run_start"]) == (None, None)


# ---- 10.10: the next task ---------------------------------------------------------------

def next_line(a, place=0):
    shown = a.screen()
    days = [shown["day"]] + shown["next_days"]
    return days[place]["next"]


def test_the_next_task(new=Install):
    # covers: 10.10, 4.2
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    # Parts 0 to 3, in the order of 4.2.
    assert glance(a)["next"] == anytime
    assert next_line(a) == {"task": anytime, "text": "Next: Anytime"}
    later(a, a.tick, anytime)
    assert glance(a)["next"] == timed
    later(a, a.tick, timed)
    later(a, a.tick, morning)
    assert next_line(a) == {"task": late, "text": "Next: Late"}
    raw(a, late, "title", "Later")
    assert next_line(a)["text"] == "Next: Later"
    later(a, a.tick, late)
    assert glance(a)["next"] is None and next_line(a) is None
    later(a, a.untick, morning)
    assert glance(a)["next"] == morning
    # A visible task only.
    later(a, a.delete, morning)
    assert glance(a)["next"] is None
    later(a, a.untick, timed)
    # Only on today, wherever the Day view shows it.
    later(a, a.press, "set_day_count", 3)
    assert [next_line(a, i) for i in range(3)] == [
        {"task": timed, "text": "Next: Timed"}, None, None]
    later(a, a.press, "show_previous_day")
    assert [next_line(a, i) for i in range(3)] == [
        None, {"task": timed, "text": "Next: Timed"}, None]
    later(a, a.press, "show_next_day")
    later(a, a.press, "show_next_day")
    assert [next_line(a, i) for i in range(3)] == [None, None, None]
    assert glance(a)["next"] == timed
    # None while there is a running card, wherever its task is.
    later(a, a.press, "show_today")
    later(a, a.press, "start_timer", listed)
    assert glance(a)["next"] is None and next_line(a) is None
    later(a, a.press, "stop_timer")
    assert glance(a)["next"] == timed
    # A run whose task is done is no running card.
    later(a, a.press, "start_timer", tuesday)
    raw(a, tuesday, "done", a.now())
    assert glance(a)["next"] == timed


def test_start_the_next_task(new=Install):
    # covers: 10.10, 6.1, 10.8
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    for view in ("settings", "day"):
        later(a, a.press, "show_view", view)
        a.clock.advance(1)
        a.press("start_timer", glance(a)["next"])
        assert last(a) == [("r" + a.id, "run", {"task": anytime, "start": a.now()})]
        assert glance(a)["running"]["task"] == anytime
        later(a, a.press, "stop_timer")


# ---- 10.8, 0.1: the controls of the glance ---------------------------------------------

def test_the_controls_of_the_glance(new=Install):
    # covers: 10.8, 0.1, 3.4, 3.8, 6.1, 6.2, 10.7
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    s1 = step(a, 8, tuesday, "first")
    f1 = step(a, 9, thursday, "far")
    later(a, a.press, "show_view", "settings")
    # Tick and un-tick.
    later(a, a.press, "tick", tuesday)
    assert last(a) == [(tuesday, "done", a.now())]
    later(a, a.press, "tick", tuesday)           # an un-tick control now
    later(a, a.press, "untick", tuesday)
    assert last(a) == [(tuesday, "done", None)]
    # A step of a folded card.
    assert glance_card(a, tuesday)["fold"] is None
    later(a, a.press, "tick_step", s1)
    assert last(a) == [(s1, "done", True)]
    later(a, a.press, "untick_step", s1)
    assert last(a) == [(s1, "done", False)]
    # Start, Stop.
    later(a, a.press, "start_timer", late)
    assert last(a)[0][1] == "run" and a.own_run()["task"] == late
    later(a, a.press, "stop_timer", late)
    assert a.own_run() is None
    # Open the task view.
    later(a, a.press, "open_task", tuesday)
    assert a.screen()["task"] is not None and a.screen()["task"]["card"]["task"] == tuesday
    later(a, a.press, "close_task")
    # A task that is not on the glance: none of them.
    n = count(a)
    later(a, a.press, "tick", thursday)
    later(a, a.press, "tick_step", f1)
    later(a, a.press, "start_timer", thursday)
    later(a, a.press, "open_task", thursday)
    later(a, a.press, "open_task", listed)
    assert count(a) == n and a.screen()["task"] is None
    # No other control of a card (3.5, 3.6, 3.7, 10.7: the fold).
    later(a, a.press, "delete_task", tuesday)
    later(a, a.press, "put_on_todo", tuesday)
    later(a, a.press, "unfold_steps", tuesday)
    assert count(a) == n and a.ui.unfolded == set()
    # The Stop control of the running card is on the glance wherever its task is.
    later(a, a.press, "show_view", "day")
    for _ in range(3):
        later(a, a.press, "show_next_day")
    later(a, a.press, "start_timer", thursday)
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "stop_timer", thursday)
    assert a.own_run() is None
    # And its tick (3.4 with the timer rule), steps and task view.
    later(a, a.press, "show_view", "day")
    later(a, a.press, "start_timer", thursday)
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "tick_step", f1)
    assert last(a) == [(f1, "done", True)]
    later(a, a.press, "open_task", thursday)
    assert a.screen()["task"]["card"]["task"] == thursday
    later(a, a.press, "close_task")
    later(a, a.press, "tick", thursday)
    assert [w[1] for w in last(a)] == ["done", "seg", "run"]


def test_glance_controls_in_folder_unavailable_mode(new=App):
    # covers: 10.8, 1.10
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    later(a, a.press, "show_view", "settings")
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    n = len(a.edits)
    for press in (("tick", late), ("start_timer", late)):
        later(a, a.press, *press)
    assert len(a.edits) == n
    # Opening a task view makes no edit.
    later(a, a.press, "open_task", late)
    assert a.screen()["task"]["card"]["task"] == late
    assert glance(a)["next"] == anytime


def test_glance_controls_that_waited(new=App):
    # covers: 0.1, 10.8, 10.10
    a = install(new)
    late, morning, timed, anytime, tuesday, thursday, listed = week(a)
    s1 = step(a, 8, tuesday, "first")
    later(a, a.press, "show_view", "settings")
    # Chosen on the glance; the card has gone from it when the turn comes.
    tick = a.chosen("tick", tuesday)
    tick_step = a.chosen("tick_step", s1)
    start = a.chosen("start_timer", glance(a)["next"])
    opened = a.chosen("open_task", tuesday)
    later(a, a.put_on_day, tuesday, THURSDAY, 2)
    later(a, a.put_on_day, anytime, THURSDAY, 2)
    n = count(a)
    for press in (tick, tick_step, start, opened):
        later(a, a.press, *press)
    assert count(a) == n and a.own_run() is None and a.screen()["task"] is None
    # Back on tomorrow: carried out.
    later(a, a.put_on_day, tuesday, TUESDAY, 0)
    later(a, a.press, *tick)
    assert last(a) == [(tuesday, "done", a.now())]
    # A tick control that has become an un-tick control: not carried out.
    later(a, a.press, *tick)
    assert last(a) == [(tuesday, "done", a.now() - 1)]
    # The Start of the next line, while the task is done: not carried out.
    start = a.chosen("start_timer", glance(a)["next"])
    assert start == ("start_timer", timed)
    later(a, a.tick, timed)
    later(a, a.press, *start)
    assert a.own_run() is None


TESTS = [test_the_glance, test_the_glance_follows_today, test_the_running_card_on_the_glance,
         test_the_next_task, test_start_the_next_task, test_the_controls_of_the_glance,
         test_glance_controls_in_folder_unavailable_mode, test_glance_controls_that_waited]


@pytest.mark.parametrize("test", TESTS[:6], ids=[t.__name__ for t in TESTS[:6]])
def test_on_the_app(test):
    # covers: 10.8, 10.10
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class GlanceOfTodayOnly(Install):
    def glance_days(self):
        return super().glance_days()[:1]


class GlanceOfTheDaysShown(Install):
    def glance_days(self):
        return self.shown_days()[:2]


class GlanceWithoutDoneCards(Install):
    def _glance(self):
        g = super()._glance()
        for d in g["days"]:
            d["cards"] = [c for c in d["cards"] if not c["card"]["ticked"]]
        return g


class GlanceCardsByCreation(Install):
    def _glance(self):
        g = super()._glance()
        for d in g["days"]:
            d["cards"].sort(key=lambda c: c["card"]["task"])
        return g


class GlanceStepsOnlyWhenUnfolded(Install):
    def glance_card(self, task):
        shown = super().glance_card(task)
        if task not in self.ui.unfolded:
            shown["steps"] = []
        return shown


class GlanceCardFolds(Install):
    def glance_card(self, task):
        return dict(super().glance_card(task), fold=self.fold(task))


class GlanceDayLineTappable(Install):
    def _glance(self):
        g = super()._glance()
        for d in g["days"]:
            d["line"]["tappable"] = bool(self.offers(d["day"]))
        return g


class GlanceRunningOnlyOnItsDays(Install):
    def _glance(self):
        g = super()._glance()
        if g["running"] is not None and self.running_card() not in [
                c["card"]["task"] for d in g["days"] for c in d["cards"]]:
            g["running"], g["run_start"] = None, None
        return g


class GlanceRunStartIsNow(Install):
    def _glance(self):
        g = super()._glance()
        if g["run_start"] is not None:
            g["run_start"] = self.now()
        return g


class GlanceOnlyInTheDayView(Install):
    def glance_shown(self, task):
        return self.ui.view == "day" and super().glance_shown(task)


class GlanceTickOfAnyTask(Install):
    def glance_shown(self, task):
        return task is not None and self.visible(task)


class GlanceStepTickOnlyUnfolded(Install):
    def _control(self, name, args):
        if name in ("tick_step", "untick_step"):
            return self.step_shown(args[0], self.value(args[0], "task")) \
                and self.value(args[0], "done") == (name == "untick_step")
        return super()._control(name, args)


class GlanceOpensNoTaskView(Install):
    def _control(self, name, args):
        if name == "open_task":
            return self.card_shown(args[0])
        return super()._control(name, args)


class GlanceStartOnlyInTheView(Install):
    def _control(self, name, args):
        if name == "start_timer":
            return self.card_shown(args[0]) and self.timer_control(args[0]) == "start"
        return super()._control(name, args)


class GlanceHasEveryControl(Install):
    def _control(self, name, args):
        if name in ("delete_task", "put_on_todo", "put_on_day", "unfold_steps") \
                and self.glance_shown(args[0]):
            return True
        return super()._control(name, args)


class NextOfDoneTasksToo(Install):
    def next_task(self):
        if self.running_card() is not None:
            return None
        tasks = [t for part in self.day_parts(self.today()) for t in part]
        return tasks[0] if tasks else None


class NextWhileRunning(Install):
    def next_task(self):
        for part in self.day_parts(self.today()):
            for t in part:
                if self.value(t, "done") is None:
                    return t
        return None


class NextOfTheFirstDayShown(Install):
    def next_task(self):
        if self.running_card() is not None:
            return None
        for part in self.day_parts(self.ui.day):
            for t in part:
                if self.value(t, "done") is None:
                    return t
        return None


class NextBeforeTheTimedTasks(Install):
    def next_task(self):
        if self.running_card() is not None:
            return None
        parts = self.day_parts(self.today())
        for part in parts:
            part.sort(key=lambda t: self.value(t, "place")["start"] is not None)
            for t in part:
                if self.value(t, "done") is None:
                    return t
        return None


class NextLineOnEveryDay(Install):
    def _next_line(self, day):
        task = self.next_task()
        return None if task is None else {"task": task,
                                          "text": "Next: " + self.value(task, "title")}


class NextLineWithoutItsWord(Install):
    def _next_line(self, day):
        line = super()._next_line(day)
        return None if line is None else dict(line, text=self.value(line["task"], "title"))


class NextOfARunOnADoneTask(Install):
    def next_task(self):
        run = self.own_run()
        return None if run is not None else super().next_task()


PLANTED = [
    (GlanceOfTodayOnly, test_the_glance),
    (GlanceOfTheDaysShown, test_the_glance),
    (GlanceWithoutDoneCards, test_the_glance),
    (GlanceCardsByCreation, test_the_glance),
    (GlanceStepsOnlyWhenUnfolded, test_the_glance),
    (GlanceCardFolds, test_the_glance),
    (GlanceDayLineTappable, test_the_glance),
    (GlanceOfTodayOnly, test_the_glance_follows_today),
    (GlanceRunningOnlyOnItsDays, test_the_running_card_on_the_glance),
    (GlanceRunStartIsNow, test_the_running_card_on_the_glance),
    (GlanceOnlyInTheDayView, test_the_controls_of_the_glance),
    (GlanceTickOfAnyTask, test_the_controls_of_the_glance),
    (GlanceStepTickOnlyUnfolded, test_the_controls_of_the_glance),
    (GlanceOpensNoTaskView, test_the_controls_of_the_glance),
    (GlanceStartOnlyInTheView, test_start_the_next_task),
    (GlanceHasEveryControl, test_the_controls_of_the_glance),
    (GlanceTickOfAnyTask, test_glance_controls_that_waited),
    (NextOfDoneTasksToo, test_the_next_task),
    (NextWhileRunning, test_the_next_task),
    (NextOfTheFirstDayShown, test_the_next_task),
    (NextBeforeTheTimedTasks, test_the_next_task),
    (NextLineOnEveryDay, test_the_next_task),
    (NextLineWithoutItsWord, test_the_next_task),
    (NextOfARunOnADoneTask, test_the_next_task),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.1, 10.8, 10.10
    with pytest.raises(AssertionError):
        test(planted)
