"""Steps on cards on the reference: SPEC.md 10.7 (folded and unfolded
cards, the fold controls), 3.8 (tick / un-tick from an unfolded card),
10.1 (every start shows every card folded) and 0.1 (a fold control that
had to wait); docs/PLAN.md "Steps on cards".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, THURSDAY, TUESDAY, count, install, last, later, raw, step, task)


def card(a, t):
    """The card of `t` in the view (the days shown, the To-do list)."""
    shown = a.screen()
    days = [shown["day"]] + (shown["next_days"] or []) if shown["day"] else []
    cards = [c for day in days for part in day["parts"] for c in part["cards"]]
    if shown["todo"]:
        cards += [c for group in shown["todo"]["groups"] for c in group["cards"]]
    found = [c for c in cards if c["task"] == t]
    assert len(found) <= 1
    return found[0] if found else None


def on_card(a, t):
    """The steps the card of `t` shows: (title, ticked) in order."""
    return [(s["title"], s["ticked"]) for s in card(a, t)["steps"]]


def three(a, day=MONDAY):
    """A task on Monday (or `day`) morning with the steps A, B, C (B done)."""
    t = task(a, 1, "x", day, 1)
    s = [step(a, 0x30 - n, t, name) for n, name in enumerate("ABC")]
    later(a, a.tick_step, s[1])
    return t, s


# ---- 10.7: folded, unfolded -------------------------------------------------------------

def test_a_card_with_steps_is_folded(new=Install):
    # covers: 10.1, 10.7
    a = install(new)
    bare = task(a, 9, "y", MONDAY, 2)
    t, s = three(a)
    shown = card(a, t)
    assert (shown["fold"], shown["steps"]) == ("folded", [])
    assert shown["texts"][-1]["text"] == "1/3"
    assert (card(a, bare)["fold"], card(a, bare)["steps"]) == (None, [])
    # A step that is not visible is not counted; with none left, no control.
    later(a, a.delete_step, s[0])
    later(a, a.delete_step, s[1])
    assert card(a, t)["fold"] == "folded"
    later(a, a.delete_step, s[2])
    assert card(a, t)["fold"] is None


def test_unfold_and_fold(new=Install):
    # covers: 10.7, 4.3, 0.7
    a = install(new)
    t, s = three(a)
    n = count(a)
    a.press("unfold_steps", t)
    shown = card(a, t)
    assert shown["fold"] == "unfolded"
    assert shown["steps"] == [{"step": s[0], "title": "A", "ticked": False, "icon": "task"},
                              {"step": s[1], "title": "B", "ticked": True, "icon": "task"},
                              {"step": s[2], "title": "C", "ticked": False, "icon": "task"}]
    # The step text stays; no edit is made.
    assert [x["text"] for x in shown["texts"]] == ["1/3"] and count(a) == n
    # 4.3: the order of the steps follows `pos`, the titles the stored values.
    later(a, a.move_step, s[2], s[0])
    raw(a, s[1], "title", "Bee")
    assert on_card(a, t) == [("C", False), ("A", False), ("Bee", True)]
    # The unfolded control does nothing more; fold.
    a.press("unfold_steps", t)
    assert card(a, t)["fold"] == "unfolded" and count(a) == n + 1
    a.press("fold_steps", t)
    assert (card(a, t)["fold"], card(a, t)["steps"]) == ("folded", [])
    a.press("fold_steps", t)
    assert card(a, t)["fold"] == "folded" and count(a) == n + 1


def test_the_task_view_has_no_fold_control(new=Install):
    # covers: 10.7
    a = install(new)
    t, s = three(a)
    a.press("unfold_steps", t)
    a.press("open_task", t)
    shown = a.screen()
    assert shown["task"]["card"]["fold"] is None and shown["task"]["card"]["steps"] == []
    assert [x["step"] for x in shown["task"]["steps"]] == s
    # The card in the view behind it stays unfolded, and its controls
    # open or close nothing.
    assert card(a, t)["fold"] == "unfolded"
    a.press("fold_steps", t)
    a.press("unfold_steps", t)
    assert a.screen()["task"] is not None and card(a, t)["fold"] == "unfolded"
    a.press("close_task", t)
    assert card(a, t)["fold"] == "unfolded"


def test_folding_belongs_to_the_task(new=Install):
    # covers: 10.2, 10.7
    a = install(new)
    t, s = three(a)
    other = task(a, 2, "z", MONDAY, 3)
    step(a, 0x50, other, "Z")
    a.press("unfold_steps", t)
    assert card(a, other)["fold"] == "folded"
    # Another view, another day, the number of days: it stays unfolded.
    a.press("show_view", "todo")
    a.press("show_view", "day")
    a.press("show_next_day")
    assert card(a, t) is None
    a.press("show_previous_day")
    a.press("set_day_count", 3)
    assert card(a, t)["fold"] == "unfolded"
    # On another day and on the To-do list too.
    later(a, a.put_on_day, t, TUESDAY, 0)
    assert card(a, t)["fold"] == "unfolded"
    later(a, a.put_on_todo, t)
    assert card(a, t)["fold"] == "unfolded"
    # No step for a while, then a new one: still unfolded.
    for x in s:
        later(a, a.delete_step, x)
    assert card(a, t)["fold"] is None
    new_step = step(a, 0x60, t, "D")
    assert card(a, t)["fold"] == "unfolded" and on_card(a, t) == [("D", False)]
    assert a.steps(t) == [new_step]


# ---- 3.8: tick / un-tick from the card -------------------------------------------------

def test_tick_a_step_from_the_card(new=Install):
    # covers: 3.8, 10.7, 1.12
    a = install(new)
    # On Thursday, shown in the Day view: not a day of the glance (10.8),
    # whose cards show every step.
    t, s = three(a, THURSDAY)
    for _ in range(3):
        a.press("show_next_day")
    # Folded: the card shows no step, so its tick control is not there.
    n = count(a)
    a.press("tick_step", s[0])
    a.press("untick_step", s[1])
    assert count(a) == n
    a.press("unfold_steps", t)
    later(a, a.press, "tick_step", s[0])
    # The same edit as the tick of the task view (3.8).
    assert last(a) == [(s[0], "done", True)] and count(a) == n + 1
    assert on_card(a, t) == [("A", True), ("B", True), ("C", False)]
    assert card(a, t)["texts"][-1]["text"] == "2/3"
    later(a, a.press, "untick_step", s[1])
    assert last(a) == [(s[1], "done", False)]
    # 0.1: a tick control that has become an un-tick control does not act.
    n = count(a)
    a.press("tick_step", s[0])
    a.press("untick_step", s[2])
    assert count(a) == n
    # Only while the card is in the view.
    a.press("show_view", "settings")
    a.press("untick_step", s[0])
    assert count(a) == n
    # A task view of another task: the card behind it still has them.
    a.press("show_view", "day")
    other = task(a, 2, "z", MONDAY, 3)
    a.press("open_task", other)
    later(a, a.press, "untick_step", s[0])
    assert last(a) == [(s[0], "done", False)]


def test_a_fold_control_that_waited(new=App):
    # covers: 0.1, 10.7
    a = install(new)
    t, s = three(a)
    # Pressed while it showed "unfold", carried out when it shows "fold".
    a.press("unfold_steps", t)
    a.press("unfold_steps", t)
    assert card(a, t)["fold"] == "unfolded"
    # A card that is not shown has no control.
    later(a, a.put_on_day, t, TUESDAY, 1)
    a.press("fold_steps", t)
    a.press("show_next_day")
    assert card(a, t)["fold"] == "unfolded"
    a.press("show_previous_day")
    a.press("fold_steps", t)
    a.press("show_next_day")
    assert card(a, t)["fold"] == "unfolded"
    # A card with no visible step has none either.
    for x in s:
        later(a, a.delete_step, x)
    a.press("fold_steps", t)
    step(a, 0x60, t, "D")
    assert card(a, t)["fold"] == "unfolded"


def test_fold_controls_in_folder_unavailable_mode(new=App):
    # covers: 1.10, 10.7
    a = install(new)
    t, s = three(a)
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    assert a.screen()["can_edit"] is False
    n = len(a.edits)
    a.press("unfold_steps", t)
    assert card(a, t)["fold"] == "unfolded"
    a.press("tick_step", s[0])
    assert len(a.edits) == n and on_card(a, t)[0] == ("A", False)
    a.press("fold_steps", t)
    assert card(a, t)["fold"] == "folded"


def test_a_start_shows_every_card_folded(new=App):
    # covers: 10.1
    from harness.tests.storage_kit import Device
    device = Device(new)
    a = device.start()
    t = task(a, 1, "x", a.today(), 1)
    step(a, 2, t, "A")
    a.press("unfold_steps", t)
    assert card(a, t)["fold"] == "unfolded"
    a = device.start()
    assert card(a, t)["fold"] == "folded"


TESTS = [test_a_card_with_steps_is_folded, test_unfold_and_fold,
         test_the_task_view_has_no_fold_control, test_folding_belongs_to_the_task,
         test_tick_a_step_from_the_card, test_a_fold_control_that_waited,
         test_fold_controls_in_folder_unavailable_mode, test_a_start_shows_every_card_folded]


@pytest.mark.parametrize("test", TESTS[:5], ids=[t.__name__ for t in TESTS[:5]])
def test_on_the_app(test):
    # covers: 3.8, 10.7
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class UnfoldedByDefault(Install):
    def fold(self, task):
        return None if not self.steps(task) else \
            "folded" if task in self.ui.unfolded else "unfolded"


class FoldedCardShowsItsSteps(Install):
    def shown_card(self, task, in_view=True):
        shown = super().shown_card(task, in_view)
        if shown is not None and shown["fold"] == "folded":
            shown["steps"] = [{"step": s, "title": self.value(s, "title"),
                               "ticked": self.value(s, "done"), "icon": self.value(s, "icon")}
                              for s in self.steps(task)]
        return shown


class FoldControlWithoutSteps(Install):
    def fold(self, task):
        return "unfolded" if task in self.ui.unfolded else "folded"


class TaskViewCardFolds(Install):
    def shown_card(self, task, in_view=True):
        return super().shown_card(task, True)


class CardStepsInCreationOrder(Install):
    def shown_card(self, task, in_view=True):
        shown = super().shown_card(task, in_view)
        if shown is not None:
            shown["steps"].sort(key=lambda s: s["step"])
        return shown


class StepTextGoesWhenUnfolded(Install):
    def card_texts(self, task, typed=True):
        texts = super().card_texts(task, typed)
        if self.steps(task) and task in self.ui.unfolded:
            texts = texts[:-1]
        return texts


class FoldIsAToggle(Install):
    def _control(self, name, args):
        if name in ("fold_steps", "unfold_steps"):
            return args[0] in self.view_tasks() and self.fold(args[0]) is not None
        return super()._control(name, args)

    def _perform(self, name, args):
        if name in ("fold_steps", "unfold_steps"):
            self.ui.unfolded ^= {args[0]}
            return None
        return super()._perform(name, args)


class FoldForgottenOnAnotherDay(Install):
    def _go(self, view, day, days=None):
        if day != self.ui.day:
            self.ui.unfolded.clear()
        super()._go(view, day, days)


class FoldForgottenWithoutSteps(Install):
    def refresh(self):
        super().refresh()
        if self.exit is None:
            self.ui.unfolded = {t for t in self.ui.unfolded if self.steps(t)}


class TickOnAFoldedCard(Install):
    def step_shown(self, step):
        task = self.value(step, "task")
        return super().step_shown(step) or (step in self.steps(task)
                                             and task in self.view_tasks())


class TickOnACardOffTheView(Install):
    def step_shown(self, step):
        task = self.value(step, "task")
        return super().step_shown(step) or (task in self.ui.unfolded
                                             and step in self.steps(task))


class TickFromTheCardWritesTheTask(Install):
    def tick_step(self, step):
        if self.ui.task is None:
            return self.tick(self.value(step, "task"))
        return super().tick_step(step)


class FoldIsAnEdit(App):
    def _control(self, name, args):
        if name in ("fold_steps", "unfold_steps") and self.unavailable:
            return False
        return super()._control(name, args)


class FoldClosesTheTaskView(Install):
    def _perform(self, name, args):
        if name in ("fold_steps", "unfold_steps"):
            self._close_task()
        return super()._perform(name, args)


PLANTED = [
    (UnfoldedByDefault, test_a_card_with_steps_is_folded),
    (FoldedCardShowsItsSteps, test_a_card_with_steps_is_folded),
    (FoldControlWithoutSteps, test_a_card_with_steps_is_folded),
    (TaskViewCardFolds, test_the_task_view_has_no_fold_control),
    (CardStepsInCreationOrder, test_unfold_and_fold),
    (StepTextGoesWhenUnfolded, test_unfold_and_fold),
    (FoldIsAToggle, test_unfold_and_fold),
    (FoldIsAToggle, test_a_fold_control_that_waited),
    (FoldForgottenOnAnotherDay, test_folding_belongs_to_the_task),
    (FoldForgottenWithoutSteps, test_folding_belongs_to_the_task),
    (TickOnAFoldedCard, test_tick_a_step_from_the_card),
    (TickOnACardOffTheView, test_tick_a_step_from_the_card),
    (TickFromTheCardWritesTheTask, test_tick_a_step_from_the_card),
    (FoldIsAnEdit, test_fold_controls_in_folder_unavailable_mode),
    (FoldClosesTheTaskView, test_the_task_view_has_no_fold_control),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.1, 1.10, 3.8, 10.1, 10.7
    with pytest.raises(AssertionError):
        test(planted)
