"""Steps on the reference: SPEC.md 3.8 and 4.3, and which steps are
visible (2.6).

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import LIMIT
from harness.reference.storage import App
from harness.tests.lists_kit import (
    count, install, last, later, log, raw, sid, step, task, tid, wrote)


def four(a):
    """A task with the steps A, B, C, D at `pos` 1 to 4.  Their ids are
    in the opposite order."""
    t = task(a, 1)
    return [t] + [step(a, 0x40 - n, t, name) for n, name in enumerate("ABCD")]


def poses(a, steps):
    return [a.value(s, "pos") for s in steps]


# ---- 3.8: create -----------------------------------------------------------

def test_create_a_step(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    a.clock.advance(3)
    now = a.now()
    a.rng.force(bytes.fromhex("0123456789abcdef"))
    s = a.create_step(t, "  Buy\tmilk \n")
    # The id: "s" and 16 hex digits from 8 random bytes (0.3).
    assert s == "s0123456789abcdef"
    # One edit: `task`, the cleaned title, `pos`; the first step has pos 1.
    assert wrote(a, now, 0, [(s, "task", t), (s, "title", "Buy milk"), (s, "pos", 1)])
    assert count(a) == 2 and a.steps(t) == [s]
    assert (a.value(s, "done"), a.value(s, "deleted")) == (False, False)
    s2 = step(a, 2, t, "b")
    s3 = step(a, 3, t, "c")
    assert poses(a, [s, s2, s3]) == [1, 2, 3] and a.steps(t) == [s, s2, s3]
    assert last(a) == [(s3, "task", t), (s3, "title", "c"), (s3, "pos", 3)]
    # The title is cleaned as 3.1 says.
    assert a.value(step(a, 4, t, "x" * 250), "title") == "x" * 200
    assert a.value(step(a, 5, t, "y" * 199 + " z"), "title") == "y" * 199


def test_create_a_step_with_an_empty_title_does_nothing(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    marker = bytes(range(8))
    a.rng.force(marker)
    size = log(a)
    for text in ("", " ", "\t\n", "　 ", "\x00\x7f"):
        assert later(a, a.create_step, t, text) is None
    assert log(a) == size and a.rng.forced == [marker]
    assert a.steps(t) == [] and a.step_ids() == []


def test_new_pos_is_one_more_than_the_largest_visible(new=Install):
    # covers: 3.8
    a = install(new)
    t, other = task(a, 1), task(a, 2)
    s1, s2, s3 = (step(a, n, t) for n in (1, 2, 3))
    # Steps of another task do not count.
    o1, o2 = step(a, 11, other), step(a, 12, other)
    assert poses(a, [o1, o2]) == [1, 2]
    assert a.value(step(a, 4, t), "pos") == 4
    # Not the number of steps: the largest `pos`.
    raw(a, s2, "pos", 40)
    assert a.value(step(a, 5, t), "pos") == 41
    # A deleted step, a step without a title and a step whose `pos` is
    # not allowed do not count.
    later(a, a.delete_step, sid(5))
    later(a, a.delete_step, s2)
    assert a.value(step(a, 6, t), "pos") == 5
    raw(a, sid(7), "task", t)
    raw(a, sid(7), "pos", 500)
    assert a.value(step(a, 8, t), "pos") == 6
    raw(a, s3, "pos", LIMIT)
    assert a.value(s3, "pos") == 0
    assert a.value(step(a, 9, t), "pos") == 7
    # When every step is gone the next one has pos 1 again.
    for s in a.steps(t):
        later(a, a.delete_step, s)
    assert a.steps(t) == [] and a.value(step(a, 10, t), "pos") == 1
    # A step with pos 0 only: 1 + 0.
    raw(a, sid(10), "pos", 0)
    assert a.value(step(a, 13, t), "pos") == 1


def test_new_pos_is_at_most_2_to_53_minus_1(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    s1 = step(a, 5, t)
    raw(a, s1, "pos", LIMIT - 2)
    s2 = step(a, 4, t)
    assert a.value(s2, "pos") == LIMIT - 1 == 2 ** 53 - 1
    s3 = step(a, 3, t)
    assert last(a) == [(s3, "task", t), (s3, "title", "s"), (s3, "pos", 2 ** 53 - 1)]
    assert a.value(s3, "pos") == 2 ** 53 - 1
    # The tie is ordered by id (4.3).
    assert a.steps(t) == [s1, s3, s2]


def test_create_a_step_on_a_task_that_is_not_visible(new=Install):
    # covers: 3.8
    # SPEC? pinned: the step is written, with pos 1, and is not visible.
    a = install(new)
    t = task(a, 1)
    step(a, 1, t)
    step(a, 2, t)
    later(a, a.delete, t)
    s = step(a, 3, t)
    assert last(a) == [(s, "task", t), (s, "title", "s"), (s, "pos", 1)]
    assert a.steps(t) == [] and not a.step_visible(s)
    ghost = tid(99)
    s = step(a, 4, ghost)
    assert last(a) == [(s, "task", ghost), (s, "title", "s"), (s, "pos", 1)]


# ---- 3.8: title, tick, delete ----------------------------------------------

def test_edit_the_title_of_a_step(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    s, other = step(a, 1, t, "old"), step(a, 2, t, "other")
    a.clock.advance(1)
    now, before = a.now(), count(a)
    a.rename_step(s, "  new\tname ")
    assert wrote(a, now, 0, [(s, "title", "new name")]) and count(a) == before + 1
    for text in ("", "  ", "\n", " "):         # empty: do nothing
        later(a, a.rename_step, s, text)
    later(a, a.rename_step, s, "new name ")         # the same: nothing is written
    assert count(a) == before + 1 and a.value(s, "title") == "new name"
    later(a, a.rename_step, s, "z" * 199 + " " + "zz")
    assert a.value(s, "title") == "z" * 199
    assert a.value(other, "title") == "other" and a.value(t, "title") == "x"
    assert poses(a, [s, other]) == [1, 2]


def test_tick_and_untick_a_step(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    s, other = step(a, 1, t), step(a, 2, t)
    a.clock.advance(1)
    now, before = a.now(), count(a)
    a.tick_step(s)
    assert wrote(a, now, 0, [(s, "done", True)]) and a.value(s, "done") is True
    later(a, a.tick_step, s)                        # already ticked: nothing
    assert count(a) == before + 1
    # The step stays where it is, the task is not ticked.
    assert a.steps(t) == [s, other] and a.value(other, "done") is False
    assert a.value(t, "done") is None
    a.clock.advance(1)
    now = a.now()
    a.untick_step(s)
    assert wrote(a, now, 0, [(s, "done", False)]) and a.value(s, "done") is False
    later(a, a.untick_step, s)
    assert count(a) == before + 2
    # Ticking every step does not tick the task either.
    later(a, a.tick_step, s)
    later(a, a.tick_step, other)
    assert a.value(t, "done") is None


def test_delete_a_step(new=Install):
    # covers: 3.8
    a = install(new)
    t = task(a, 1)
    s1, s2, s3 = (step(a, n, t) for n in (1, 2, 3))
    a.clock.advance(1)
    now, before = a.now(), count(a)
    a.delete_step(s2)
    assert wrote(a, now, 0, [(s2, "deleted", True)]) and count(a) == before + 1
    assert a.steps(t) == [s1, s3] and not a.step_visible(s2)
    # The others keep their `pos`; the task is untouched.
    assert poses(a, [s1, s2, s3]) == [1, 2, 3] and a.visible(t)
    later(a, a.delete_step, s2)
    assert count(a) == before + 1


def test_steps_have_no_undo(new=Install):
    # covers: 3.8
    a = install(new)
    t, s1, s2, s3, s4 = four(a)
    later(a, a.rename_step, s1, "renamed")
    later(a, a.tick_step, s1)
    later(a, a.move_step, s4, s1)
    later(a, a.delete_step, s2)
    assert a._slots() == {}
    for s in (s1, s2, s3, s4):
        for field in ("task", "title", "pos", "done", "deleted"):
            assert not a.undo_offered(s, field)
    assert a.deleted_line() is None
    # Asking for one changes nothing.
    before = count(a)
    later(a, a.undo, s2, "deleted")
    assert count(a) == before and a.value(s2, "deleted") is True


# ---- 3.8: move -------------------------------------------------------------

def test_move_a_step(new=Install):
    # covers: 3.8
    a = install(new)
    t, sa, sb, sc, sd = four(a)
    assert a.steps(t) == [sa, sb, sc, sd]
    a.clock.advance(1)
    now, before = a.now(), count(a)
    a.move_step(sd, sa)                         # "before step s"
    # One edit: pos 1, 2, 3, ... in the new order from first to last.
    assert wrote(a, now, 0, [(sd, "pos", 1), (sa, "pos", 2), (sb, "pos", 3), (sc, "pos", 4)])
    assert count(a) == before + 1 and a.steps(t) == [sd, sa, sb, sc]
    # Unchanged ones are dropped (1.12 step 1).
    later(a, a.move_step, sa, sc)
    assert last(a) == [(sb, "pos", 2), (sa, "pos", 3)]
    assert a.steps(t) == [sd, sb, sa, sc] and count(a) == before + 2
    later(a, a.move_step, sd, None)             # "at the end"
    assert last(a) == [(sb, "pos", 1), (sa, "pos", 2), (sc, "pos", 3), (sd, "pos", 4)]
    assert a.steps(t) == [sb, sa, sc, sd]
    later(a, a.move_step, sc, sa)
    assert last(a) == [(sc, "pos", 2), (sa, "pos", 3)]
    assert a.steps(t) == [sb, sc, sa, sd]
    # Nothing else of a step changes.
    assert [a.value(s, "title") for s in a.steps(t)] == ["B", "C", "A", "D"]


def test_move_writes_1_2_3_to_the_visible_steps_only(new=Install):
    # covers: 3.8
    a = install(new)
    t, sa, sb, sc, sd = four(a)
    other = task(a, 2)
    o1, o2 = step(a, 0x51, other), step(a, 0x52, other)
    raw(a, sa, "pos", 10)
    raw(a, sb, "pos", 20)
    raw(a, sc, "pos", 20)
    raw(a, sd, "pos", 7)
    untitled = sid(0x60)
    raw(a, untitled, "task", t)
    raw(a, untitled, "pos", 15)
    extra = step(a, 0x61, t, "E")                  # pos 21
    later(a, a.delete_step, extra)
    assert a.steps(t) == [sd, sa, sc, sb]           # 7, 10, then 20 and 20 by id
    later(a, a.move_step, sb, sc)
    assert last(a) == [(sd, "pos", 1), (sa, "pos", 2), (sb, "pos", 3), (sc, "pos", 4)]
    assert a.steps(t) == [sd, sa, sb, sc]
    # Steps that are not visible and steps of other tasks keep their pos.
    assert poses(a, [untitled, extra, o1, o2]) == [15, 21, 1, 2]


def test_a_move_that_is_not_one_writes_nothing(new=Install):
    # covers: 3.8
    a = install(new)
    t, sa, sb, sc, sd = four(a)
    raw(a, sa, "pos", 10)
    raw(a, sb, "pos", 20)
    raw(a, sc, "pos", 30)
    raw(a, sd, "pos", 40)
    other = task(a, 2)
    o1 = step(a, 0x51, other)
    before, lines = log(a), count(a)
    # 3.8: moving a step to the place it already has does nothing;
    # the steps are not renumbered.
    for s, place in ((sa, sb), (sb, sc), (sc, sd), (sd, None)):
        later(a, a.move_step, s, place)
    # "Before step s", s another visible step of the task: not before
    # itself, a step of another task or a step there is not.
    for place in (sa, o1, sid(0x77), t):
        later(a, a.move_step, sa, place)
    later(a, a.move_step, o1, sa)
    assert count(a) == lines
    # A step that is not in a list of 4.3, moved or dropped before.
    later(a, a.delete_step, sd)
    size = count(a)
    later(a, a.move_step, sd, sa)
    later(a, a.move_step, sid(0x77), sa)
    later(a, a.move_step, sid(0x77), None)
    later(a, a.move_step, sa, sd)
    assert count(a) == size and log(a)[:len(before)] == before
    assert poses(a, [sa, sb, sc, sd]) == [10, 20, 30, 40]
    later(a, a.delete, t)
    later(a, a.move_step, sa, sc)
    later(a, a.move_step, sa, None)
    assert poses(a, [sa, sb, sc, sd]) == [10, 20, 30, 40]


# ---- 4.3 and 2.6 -----------------------------------------------------------

def test_steps_are_in_order_of_pos_then_id(new=Install):
    # covers: 4.3
    a = install(new)
    t = task(a, 1)
    # Created in the order 5, 4, 3, 2, 1; pos 1 to 5.
    s5, s4, s3, s2, s1 = (step(a, n, t) for n in (5, 4, 3, 2, 1))
    assert a.steps(t) == [s5, s4, s3, s2, s1]
    raw(a, s1, "pos", 2)
    raw(a, s3, "pos", 2)
    assert a.steps(t) == [s5, s1, s3, s4, s2]       # pos 1; 2, 2, 2 by id; 4
    raw(a, s5, "pos", LIMIT - 1)
    assert a.steps(t) == [s1, s3, s4, s2, s5]
    # A `pos` that is not allowed is 0 (1.6).
    raw(a, s2, "pos", -3)
    assert a.steps(t) == [s2, s1, s3, s4, s5]
    raw(a, s4, "pos", 0)
    assert a.steps(t) == [s2, s4, s1, s3, s5]
    raw(a, s3, "pos", LIMIT)
    assert a.steps(t) == [s2, s3, s4, s1, s5]
    # Ticked steps keep their place.
    later(a, a.tick_step, s2)
    later(a, a.tick_step, s4)
    assert a.steps(t) == [s2, s3, s4, s1, s5]
    # By number, not by text: 10 comes after 9.
    u = task(a, 2)
    made = [step(a, 0x100 - n, u) for n in range(12)]
    assert a.steps(u) == made and poses(a, made) == list(range(1, 13))


def test_which_steps_are_visible(new=Install):
    # covers: 4.3, 2.6
    a = install(new)
    t, other = task(a, 1), task(a, 2)
    s1, s2 = step(a, 1, t), step(a, 2, t)
    o1 = step(a, 3, other)
    assert a.steps(t) == [s1, s2] and a.steps(other) == [o1]
    # No title: not visible.
    raw(a, sid(4), "task", t)
    raw(a, sid(4), "pos", 1)
    raw(a, s2, "title", " not allowed")
    assert a.steps(t) == [s1] and not a.step_visible(s2) and not a.step_visible(sid(4))
    raw(a, s2, "title", "fine")
    # Deleted: not visible.
    later(a, a.delete_step, s1)
    assert a.steps(t) == [s2]
    raw(a, s1, "deleted", False)
    assert a.steps(t) == [s1, s2]
    # A step belongs to the task its `task` names.
    raw(a, s2, "task", other)
    assert a.steps(t) == [s1] and a.steps(other) == [o1, s2]
    raw(a, s2, "task", t)
    # A step of a task that is not visible is not visible.
    raw(a, sid(5), "task", tid(77))
    raw(a, sid(5), "title", "orphan")
    raw(a, sid(6), "title", "no task")
    assert not a.step_visible(sid(5)) and a.steps(tid(77)) == []
    assert not a.step_visible(sid(6)) and a.steps("") == []
    later(a, a.delete, t)
    assert a.steps(t) == [] and not a.step_visible(s1) and a.steps(other) == [o1]
    later(a, a.undo, t, "deleted")
    assert a.steps(t) == [s1, s2]
    raw(a, t, "title", "")
    assert a.steps(t) == [] and not a.step_visible(s1)
    assert a.step_visible(o1)


# ---- on the reference with a folder ----------------------------------------

TESTS = [test_create_a_step, test_create_a_step_with_an_empty_title_does_nothing,
         test_new_pos_is_one_more_than_the_largest_visible,
         test_new_pos_is_at_most_2_to_53_minus_1,
         test_create_a_step_on_a_task_that_is_not_visible, test_edit_the_title_of_a_step,
         test_tick_and_untick_a_step, test_delete_a_step, test_steps_have_no_undo,
         test_move_a_step, test_move_writes_1_2_3_to_the_visible_steps_only,
         test_a_move_that_is_not_one_writes_nothing, test_steps_are_in_order_of_pos_then_id,
         test_which_steps_are_visible]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 3.8, 4.3
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class _Create(Install):
    """create_step again, with places to plant a bug."""
    clean = staticmethod(lambda text: items.clean_title(items.entered_text(text)))

    def counted(self, task):
        return self.steps(task)

    def pos(self, there):
        return min(1 + max(there), LIMIT - 1) if there else 1

    def writes(self, step, task, title, pos):
        return [(step, "task", task), (step, "title", title), (step, "pos", pos)]

    def create_step(self, task, text):
        title = self.clean(text)
        if title == "":
            return None
        pos = self.pos([self.value(s, "pos") for s in self.counted(task)])
        step = "s" + self.rng.bytes(8).hex()
        self._act(self.now(), self.writes(step, task, title, pos))
        return step


class StepTitleNotCleaned(_Create):
    clean = staticmethod(lambda text: text or "")


class StepTitleCutNotCleanedAgain(_Create):
    clean = staticmethod(lambda text: items._strip(items.entered_text(text))[:200])


class StepWritesPosFirst(_Create):
    def writes(self, step, task, title, pos):
        return super().writes(step, task, title, pos)[::-1]


class StepWithoutPos(_Create):
    def writes(self, step, task, title, pos):
        return super().writes(step, task, title, pos)[:2]


class StepStartsDone(_Create):
    def writes(self, step, task, title, pos):
        return super().writes(step, task, title, pos) + [(step, "done", True)]


class FirstPosIsZero(_Create):
    def pos(self, there):
        return min(1 + max(there), LIMIT - 1) if there else 0


class PosIsTheNumberOfSteps(_Create):
    def pos(self, there):
        return len(there) + 1


class PosNotCapped(_Create):
    def pos(self, there):
        return 1 + max(there) if there else 1


class PosCappedTooLow(_Create):
    def pos(self, there):
        return min(1 + max(there), LIMIT - 2) if there else 1


class PosCountsDeletedSteps(_Create):
    def counted(self, task):
        return [s for s in self.step_ids() if self.value(s, "task") == task
                and self.value(s, "title") != ""]


class PosCountsUntitledSteps(_Create):
    def counted(self, task):
        return [s for s in self.step_ids() if self.value(s, "task") == task
                and not self.value(s, "deleted")]


class PosCountsEveryTask(_Create):
    def counted(self, task):
        return [s for s in self.step_ids() if self.step_visible(s)]


class PosFromTheRawValue(_Create):
    def pos(self, there):
        raws = [e[1].value for (i, f), e in self.cache().items()
                if f == "pos" and isinstance(e[1].value, int) and e[1].value >= LIMIT]
        return LIMIT - 1 if raws else super().pos(there)


class StepOnAHiddenTaskRefused(_Create):
    def create_step(self, task, text):
        return super().create_step(task, text) if self.visible(task) else \
            "s" + self.rng.bytes(8).hex()


class StepOnAHiddenTaskCountsItsSteps(_Create):
    def counted(self, task):
        return [s for s in self.step_ids() if self.value(s, "task") == task]


class StepMakesAnIdForNothing(Install):
    def create_step(self, task, text):
        made = super().create_step(task, text)
        if made is None:
            self.rng.bytes(8)
        return made


class EmptyStepIsWritten(Install):
    def create_step(self, task, text):
        made = super().create_step(task, text)
        if made is None:
            made = "s" + "e" * 16
            self.edit(self.now(), [(made, "task", task)])
        return made


class RenameNotCleaned(Install):
    def rename_step(self, step, text):
        if items._strip(text) != "":
            self._act(self.now(), [(step, "title", items.entered_text(text))])


class RenameCutNotCleanedAgain(Install):
    def rename_step(self, step, text):
        title = items._strip(items.entered_text(text))[:200]
        if title != "":
            self._act(self.now(), [(step, "title", title)])


class EmptyRenameDeletesTheStep(Install):
    def rename_step(self, step, text):
        if items.clean_title(items.entered_text(text)) == "":
            self.delete_step(step)
        else:
            super().rename_step(step, text)


class RenameRenamesTheTask(Install):
    def rename_step(self, step, text):
        super().rename_step(step, text)
        self.set_title(self.value(step, "task"), text)


class StepTickWritesATime(Install):
    def tick_step(self, step):
        self.edit(self.now(), [(step, "done", self.now())])


class StepTickToggles(Install):
    def tick_step(self, step):
        self._act(self.now(), [(step, "done", not self.value(step, "done"))])


class UntickDeletesDone(Install):
    def untick_step(self, step):
        self.edit(self.now(), [(step, "done", None)])


class LastStepTickTicksTheTask(Install):
    def tick_step(self, step):
        super().tick_step(step)
        task = self.value(step, "task")
        if all(self.value(s, "done") for s in self.steps(task)):
            self.tick(task)


class TickedStepsGoLast(Install):
    def steps(self, task):
        return sorted(super().steps(task), key=lambda s: self.value(s, "done"))


class StepDeleteRenumbers(Install):
    def delete_step(self, step):
        task = self.value(step, "task")
        rest = [s for s in self.steps(task) if s != step]
        self._act(self.now(), [(step, "deleted", True)]
                  + [(s, "pos", n + 1) for n, s in enumerate(rest)])


class StepDeleteEmptiesTheTitle(Install):
    def delete_step(self, step):
        self.edit(self.now(), [(step, "title", "")])


class StepDeleteHasUndo(Install):
    def _act(self, now, writes, creating=False):
        outcome = super()._act(now, writes, creating)
        for item, field, value in writes:
            if items.kind_of(item) == "s" and field == "deleted":
                self._slots()[item, field] = (False, value, self.entry(item, field))
        return outcome


class StepMoveHasUndo(Install):
    def _act(self, now, writes, creating=False):
        outcome = super()._act(now, writes, creating)
        for item, field, value in writes:
            if items.kind_of(item) == "s" and field == "pos" and len(writes) > 1:
                self._slots()[item, field] = (0, value, self.entry(item, field))
        return outcome


class _Move(Install):
    """move_step again, with places to plant a bug."""
    first = 1
    same_place_writes = False

    def listed(self, step):
        return self.steps(self.value(step, "task"))

    def numbered(self, order, step):
        return [(s, "pos", n + self.first) for n, s in enumerate(order)]

    def send(self, writes):
        self._act(self.now(), writes)

    def place(self, order, step, before):
        """The index `before` stands for in the list without `step`, or
        None when there is no such place."""
        rest = [s for s in order if s != step]
        if step not in order or before == step \
                or (before is not None and before not in rest):
            return None
        return len(rest) if before is None else rest.index(before)

    def move_step(self, step, before):
        order = self.listed(step)
        index = self.place(order, step, before)
        if index is None:
            return
        if order.index(step) == index and not self.same_place_writes:
            return
        order.remove(step)
        order.insert(index, step)
        self.send(self.numbered(order, step))


class MoveNumbersFromZero(_Move):
    first = 0


class MoveToTheSamePlaceRenumbers(_Move):
    same_place_writes = True


class MoveWritesOnlyTheMovedStep(_Move):
    def numbered(self, order, step):
        return [w for w in super().numbered(order, step) if w[0] == step]


class MoveWritesInIdOrder(_Move):
    def numbered(self, order, step):
        return sorted(super().numbered(order, step))


class MoveWritesTheMovedStepFirst(_Move):
    def numbered(self, order, step):
        writes = super().numbered(order, step)
        return sorted(writes, key=lambda w: w[0] != step)


class MoveInOneEditPerStep(_Move):
    def send(self, writes):
        for write in writes:
            self._act(self.now(), [write])


class MoveSwaps(_Move):
    def move_step(self, step, before):
        order = self.listed(step)
        index = self.place(order, step, before)
        if index is not None:
            was = order.index(step)
            order[was], order[index] = order[index], order[was]
            if was != index:
                self.send(self.numbered(order, step))


class MoveKeepsThePosValues(_Move):
    def numbered(self, order, step):
        values = sorted(self.value(s, "pos") for s in order)
        return [(s, "pos", p) for s, p in zip(order, values)]


class MoveNumbersDeletedStepsToo(_Move):
    def listed(self, step):
        task = self.value(step, "task")
        found = [s for s in self.step_ids() if self.value(s, "task") == task
                 and self.value(s, "title") != ""]
        return sorted(found, key=lambda s: (self.value(s, "pos"), s.encode()))


class MoveNumbersUntitledStepsToo(_Move):
    def listed(self, step):
        task = self.value(step, "task")
        found = [s for s in self.step_ids() if self.value(s, "task") == task
                 and not self.value(s, "deleted") and self.visible(task)]
        return sorted(found, key=lambda s: (self.value(s, "pos"), s.encode()))


class MoveNumbersEveryTask(_Move):
    def listed(self, step):
        found = [s for s in self.step_ids() if self.step_visible(s)]
        mine = self.steps(self.value(step, "task"))
        return mine + [s for s in found if s not in mine] if step in mine else []


class MoveBeforeAStepThatIsNotThereGoesToTheEnd(_Move):
    def move_step(self, step, before):
        super().move_step(step, before if before in self.listed(step) else None)


class MoveBeforeItselfGoesToTheEnd(_Move):
    def move_step(self, step, before):
        super().move_step(step, None if before == step else before)


class MoveBeforeIsAnIndex(_Move):
    """`before` taken as the place in the list with the step still in it."""
    def move_step(self, step, before):
        order = self.listed(step)
        if self.place(order, step, before) is None:
            return
        index = len(order) - 1 if before is None else order.index(before)
        order.remove(step)
        order.insert(index, step)
        self.send(self.numbered(order, step))


class MoveOnAHiddenTask(_Move):
    def listed(self, step):
        task = self.value(step, "task")
        found = [s for s in self.step_ids() if self.value(s, "task") == task
                 and self.value(s, "title") != "" and not self.value(s, "deleted")]
        return sorted(found, key=lambda s: (self.value(s, "pos"), s.encode()))


def ordered(key):
    class Ordered(Install):
        def steps(self, task):
            return sorted(super().steps(task), key=lambda s: key(self, s))
    return Ordered


StepsByIdOnly = ordered(lambda a, s: s)
StepsByPosThenIdDescending = ordered(
    lambda a, s: (a.value(s, "pos"), [-b for b in s.encode()]))
StepsByPosDescending = ordered(lambda a, s: (-a.value(s, "pos"), s))
StepsByPosAsText = ordered(lambda a, s: (str(a.value(s, "pos")), s))
StepsByRawPos = ordered(
    lambda a, s: (a.cache()[s, "pos"][1].value if isinstance(
        a.cache()[s, "pos"][1].value, int) else 0, s))


class StepsShownWithoutATitle(Install):
    def step_visible(self, step):
        return not self.value(step, "deleted") and self.visible(self.value(step, "task")) \
            if items.kind_of(self.value(step, "task")) == "t" else False


class DeletedStepsShown(Install):
    def step_visible(self, step):
        task = self.value(step, "task")
        return self.value(step, "title") != "" and items.kind_of(task) == "t" \
            and self.visible(task)


class StepsOfAHiddenTaskShown(Install):
    def step_visible(self, step):
        return self.value(step, "title") != "" and not self.value(step, "deleted")


class StepsOfADeletedTaskShown(Install):
    def step_visible(self, step):
        task = self.value(step, "task")
        return (self.value(step, "title") != "" and not self.value(step, "deleted")
                and items.kind_of(task) == "t" and self.value(task, "title") != "")


class StepKeepsItsFirstTask(Install):
    def steps(self, task):
        firsts = {}
        for edit in self.edits:
            for w in edit.writes:
                if w.field == "task":
                    firsts.setdefault(w.item, w.value)
        return [s for s in self.step_ids() if firsts.get(s) == task and self.step_visible(s)]


for _name, _made in list(globals().items()):
    if isinstance(_made, type) and _made.__name__ == "Ordered":
        _made.__name__ = _name

PLANTED = [
    (StepTitleNotCleaned, test_create_a_step),
    (StepTitleCutNotCleanedAgain, test_create_a_step),
    (StepWritesPosFirst, test_create_a_step),
    (StepWithoutPos, test_create_a_step),
    (StepStartsDone, test_create_a_step),
    (FirstPosIsZero, test_create_a_step),
    (StepMakesAnIdForNothing, test_create_a_step_with_an_empty_title_does_nothing),
    (EmptyStepIsWritten, test_create_a_step_with_an_empty_title_does_nothing),
    (StepTitleNotCleaned, test_create_a_step_with_an_empty_title_does_nothing),
    (PosIsTheNumberOfSteps, test_new_pos_is_one_more_than_the_largest_visible),
    (PosCountsDeletedSteps, test_new_pos_is_one_more_than_the_largest_visible),
    (PosCountsUntitledSteps, test_new_pos_is_one_more_than_the_largest_visible),
    (PosCountsEveryTask, test_new_pos_is_one_more_than_the_largest_visible),
    (PosFromTheRawValue, test_new_pos_is_one_more_than_the_largest_visible),
    (FirstPosIsZero, test_new_pos_is_one_more_than_the_largest_visible),
    (PosNotCapped, test_new_pos_is_at_most_2_to_53_minus_1),
    (PosCappedTooLow, test_new_pos_is_at_most_2_to_53_minus_1),
    (StepsByIdOnly, test_new_pos_is_at_most_2_to_53_minus_1),
    (StepOnAHiddenTaskRefused, test_create_a_step_on_a_task_that_is_not_visible),
    (StepOnAHiddenTaskCountsItsSteps, test_create_a_step_on_a_task_that_is_not_visible),
    (RenameNotCleaned, test_edit_the_title_of_a_step),
    (RenameCutNotCleanedAgain, test_edit_the_title_of_a_step),
    (EmptyRenameDeletesTheStep, test_edit_the_title_of_a_step),
    (RenameRenamesTheTask, test_edit_the_title_of_a_step),
    (StepTickWritesATime, test_tick_and_untick_a_step),
    (StepTickToggles, test_tick_and_untick_a_step),
    (UntickDeletesDone, test_tick_and_untick_a_step),
    (LastStepTickTicksTheTask, test_tick_and_untick_a_step),
    (TickedStepsGoLast, test_tick_and_untick_a_step),
    (StepDeleteRenumbers, test_delete_a_step),
    (StepDeleteEmptiesTheTitle, test_delete_a_step),
    (StepDeleteHasUndo, test_steps_have_no_undo),
    (StepMoveHasUndo, test_steps_have_no_undo),
    (MoveNumbersFromZero, test_move_a_step),
    (MoveWritesOnlyTheMovedStep, test_move_a_step),
    (MoveWritesInIdOrder, test_move_a_step),
    (MoveWritesTheMovedStepFirst, test_move_a_step),
    (MoveInOneEditPerStep, test_move_a_step),
    (MoveSwaps, test_move_a_step),
    (MoveKeepsThePosValues, test_move_writes_1_2_3_to_the_visible_steps_only),
    (MoveNumbersDeletedStepsToo, test_move_writes_1_2_3_to_the_visible_steps_only),
    (MoveNumbersUntitledStepsToo, test_move_writes_1_2_3_to_the_visible_steps_only),
    (MoveNumbersEveryTask, test_move_writes_1_2_3_to_the_visible_steps_only),
    (MoveToTheSamePlaceRenumbers, test_a_move_that_is_not_one_writes_nothing),
    (MoveBeforeAStepThatIsNotThereGoesToTheEnd, test_a_move_that_is_not_one_writes_nothing),
    (MoveBeforeItselfGoesToTheEnd, test_a_move_that_is_not_one_writes_nothing),
    (MoveBeforeIsAnIndex, test_move_a_step),
    (MoveOnAHiddenTask, test_a_move_that_is_not_one_writes_nothing),
    (StepsByIdOnly, test_steps_are_in_order_of_pos_then_id),
    (StepsByPosThenIdDescending, test_steps_are_in_order_of_pos_then_id),
    (StepsByPosDescending, test_steps_are_in_order_of_pos_then_id),
    (StepsByPosAsText, test_steps_are_in_order_of_pos_then_id),
    (StepsByRawPos, test_steps_are_in_order_of_pos_then_id),
    (TickedStepsGoLast, test_steps_are_in_order_of_pos_then_id),
    (StepsShownWithoutATitle, test_which_steps_are_visible),
    (DeletedStepsShown, test_which_steps_are_visible),
    (StepsOfAHiddenTaskShown, test_which_steps_are_visible),
    (StepsOfADeletedTaskShown, test_which_steps_are_visible),
    (StepKeepsItsFirstTask, test_which_steps_are_visible),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 3.8, 4.3, 2.6
    with pytest.raises(AssertionError):
        test(planted)
