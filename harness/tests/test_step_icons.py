"""Step icons on the reference: SPEC.md 2.2 (the field `icon` of a step),
3.8 (edit a step's icon), 10.6 and 10.7 (the icon of each step in the task
view and on an unfolded card), 0.1 and 1.10 (the icon control of a step);
docs/PLAN.md "Step icons".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import MONDAY, count, install, last, later, raw, step, task
from harness.tests.test_card_steps import card


def in_view(a):
    """The steps of the open task view: (step, icon) in order."""
    return [(s["step"], s["icon"]) for s in a.screen()["task"]["steps"]]


def on_card(a, t):
    """The steps of the unfolded card of `t`: (step, icon) in order."""
    return [(s["step"], s["icon"]) for s in card(a, t)["steps"]]


def two(a):
    """A task on Monday morning with the steps A and B, its task view open
    and its card unfolded."""
    t = task(a, 1, "x", MONDAY, 1)
    s = [step(a, 0x30, t, "A"), step(a, 0x31, t, "B")]
    a.press("unfold_steps", t)
    a.press("open_task", t)
    return t, s


# ---- 2.2, 10.6: the field --------------------------------------------------------------

def test_a_step_shows_task_until_an_icon_is_set(new=Install):
    # covers: 2.2, 3.8, 10.6, 10.7
    a = install(new)
    t = task(a, 1, "x", MONDAY, 1)
    later(a, a.set_icon, t, "home")
    s = step(a, 0x30, t, "A")
    # 3.8 Create writes no icon: the lines of a create are what they were.
    assert [w[1] for w in last(a)] == ["task", "title", "pos"]
    a.press("unfold_steps", t)
    a.press("open_task", t)
    # Not the task's icon: the default of 2.2.
    assert in_view(a) == [(s, "task")] and on_card(a, t) == [(s, "task")]
    assert a.screen()["task"]["card"]["icon"] == "home"


def test_a_value_that_is_not_an_icon_shows_task(new=Install):
    # covers: 1.6, 2.2, 10.6
    a = install(new)
    t, s = two(a)
    raw(a, s[0], "icon", "mail")
    assert in_view(a)[0] == (s[0], "mail") and on_card(a, t)[0] == (s[0], "mail")
    for bad in ("Mail", "rocket", "", None, 3, ["mail"]):
        raw(a, s[0], "icon", bad)
        assert in_view(a)[0] == (s[0], "task") and on_card(a, t)[0] == (s[0], "task")
    # The task's own icon is not the step's, nor the other way round.
    raw(a, s[1], "icon", "book")
    assert a.value(t, "icon") == "task" and in_view(a)[1] == (s[1], "book")


# ---- 3.8: the edit ---------------------------------------------------------------------

def test_set_a_step_icon(new=Install):
    # covers: 3.8, 1.12, 10.7
    a = install(new)
    t, s = two(a)
    n = count(a)
    later(a, a.press, "set_step_icon", s[1], "run")
    assert last(a) == [(s[1], "icon", "run")] and count(a) == n + 1
    assert in_view(a) == [(s[0], "task"), (s[1], "run")]
    assert on_card(a, t) == [(s[0], "task"), (s[1], "run")]
    # Only that field: the title, tick and order of the step stay.
    assert [x["title"]["content"] for x in a.screen()["task"]["steps"]] == ["A", "B"]
    # The same icon again: 1.12 step 1 drops the write.
    later(a, a.press, "set_step_icon", s[1], "run")
    assert count(a) == n + 1
    # Back to `task`: as for a task, the way to clear it.
    later(a, a.press, "set_step_icon", s[1], "task")
    assert last(a) == [(s[1], "icon", "task")] and in_view(a)[1] == (s[1], "task")
    # Every name of 10.6 is offered.
    for name in items.ICONS:
        later(a, a.press, "set_step_icon", s[0], name)
        assert in_view(a)[0] == (s[0], name)


def test_only_the_names_of_10_6_are_offered(new=Install):
    # covers: 3.8, 10.6
    a = install(new)
    t, s = two(a)
    for bad in ("Task", "rocket", "", None, 1):
        with pytest.raises(ValueError):
            a.press("set_step_icon", s[0], bad)
        with pytest.raises(ValueError):
            a.set_step_icon(s[0], bad)
    with pytest.raises(ValueError):
        a.press("set_step_icon", s[0])


def test_the_icon_control_is_in_the_task_view(new=Install):
    # covers: 0.1, 3.8, 10.7
    a = install(new)
    t, s = two(a)
    other = task(a, 2, "y", MONDAY, 2)
    o = step(a, 0x40, other, "O")
    a.press("unfold_steps", other)
    n = count(a)
    # A step of another task: its view is not open.
    later(a, a.press, "set_step_icon", o, "mail")
    assert count(a) == n
    # The unfolded card has no icon control (10.7: only the tick).
    a.press("close_task", t)
    later(a, a.press, "set_step_icon", s[0], "mail")
    assert count(a) == n and on_card(a, t)[0] == (s[0], "task")
    # A step that is gone: its control is not shown (0.1).
    a.press("open_task", t)
    later(a, a.delete_step, s[0])
    n = count(a)
    later(a, a.press, "set_step_icon", s[0], "mail")
    assert count(a) == n
    later(a, a.press, "set_step_icon", s[1], "mail")
    assert last(a) == [(s[1], "icon", "mail")]


def test_a_dirty_step_title_is_committed_first(new=Install):
    # covers: 0.7, 3.8
    from harness.reference.fields import step_title
    a = install(new)
    t, s = two(a)
    a.field_changed(step_title(s[0]), "A2")
    later(a, a.press, "set_step_icon", s[0], "code")
    assert a.value(s[0], "title") == "A2" and a.value(s[0], "icon") == "code"
    assert last(a) == [(s[0], "icon", "code")]


def test_step_icon_in_folder_unavailable_mode(new=App):
    # covers: 1.10, 3.8
    a = install(new)
    t, s = two(a)
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    n = len(a.edits)
    a.press("set_step_icon", s[0], "mail")
    assert len(a.edits) == n and in_view(a)[0] == (s[0], "task")


TESTS = [test_a_step_shows_task_until_an_icon_is_set, test_a_value_that_is_not_an_icon_shows_task,
         test_set_a_step_icon, test_only_the_names_of_10_6_are_offered,
         test_the_icon_control_is_in_the_task_view, test_a_dirty_step_title_is_committed_first]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 2.2, 3.8, 10.7
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class StepIconIsTheTasks(Install):
    def value(self, item, field):
        if field == "icon" and items.kind_of(item) == "s":
            return super().value(super().value(item, "task"), "icon")
        return super().value(item, field)


class CreateTakesTheTasksIcon(Install):
    def _act(self, now, writes, creating=False):
        if len(writes) == 3 and writes[1][1] == "title" and items.kind_of(writes[0][0]) == "s":
            icon = self.value(writes[0][2], "icon")
            writes = writes[:2] + [(writes[0][0], "icon", icon)] + writes[2:]
        return super()._act(now, writes, creating)


class StepIconWritesTheTask(Install):
    def set_step_icon(self, step, icon):
        self._act(self.now(), [(self.value(step, "task"), "icon", icon)])


class StepIconOnTheCardToo(Install):
    def _control(self, name, args):
        if name == "set_step_icon":
            return self.step_shown(args[0], self.step_task(args[0]))
        return super()._control(name, args)


class CardStepWithoutItsIcon(Install):
    def shown_card(self, task, in_view=True):
        shown = super().shown_card(task, in_view)
        if shown is not None:
            for s in shown["steps"]:
                s["icon"] = "task"
        return shown


class TaskViewStepsWithTheTasksIcon(Install):
    def _task_view(self):
        shown = super()._task_view()
        for s in shown["steps"]:
            s["icon"] = self.value(self.ui.task, "icon")
        return shown


class IconBeforeTheCommit(Install):
    def press(self, name, *args):
        if name == "set_step_icon" and self.ui.task is not None \
                and args[0] in self.steps(self.ui.task):
            self.set_step_icon(*args)
        return super().press(name, *args)


PLANTED = [
    (StepIconIsTheTasks, test_a_step_shows_task_until_an_icon_is_set),
    (CreateTakesTheTasksIcon, test_a_step_shows_task_until_an_icon_is_set),
    (StepIconWritesTheTask, test_set_a_step_icon),
    (StepIconOnTheCardToo, test_the_icon_control_is_in_the_task_view),
    (CardStepWithoutItsIcon, test_set_a_step_icon),
    (TaskViewStepsWithTheTasksIcon, test_a_value_that_is_not_an_icon_shows_task),
    (IconBeforeTheCommit, test_a_dirty_step_title_is_committed_first),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.1, 1.10, 2.2, 3.8, 10.7
    with pytest.raises(AssertionError):
        test(planted)
