"""Tasks put in order by hand on the reference: SPEC.md 3.6 (a drop at a
position), 4.1 and 4.2 (`pos`), 5.6 (`pos = 0`), 0.1 (a drop that had to
wait) and U3 (no Undo for the hand order); docs/PLAN.md "Hand order".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import Number
from harness.reference.storage import App
from harness.tests.lists_kit import (
    shown_groups,
    MONDAY, TUESDAY, count, install, last, later, raw, task)


def place(day, part, start, at):
    return {"day": day, "part": part, "start": start, "at": at}


def poses(a, tasks):
    return [a.value(t, "pos") for t in tasks]


# ---- 4.1, 4.2: the order with `pos` ------------------------------------------

def test_pos_orders_the_todo_groups(new=Install):
    # covers: 2.1, 4.1
    a = install(new)
    t1, t2, t3, t4, t5 = (task(a, n) for n in (1, 2, 3, 4, 5))
    assert shown_groups(a.todo_list()) == [("No priority", [t1, t2, t3, t4, t5])]
    # First `pos` > 0 by `pos`, then `created`, then id; then `pos` 0 by `created`.
    raw(a, t4, "pos", 2)
    raw(a, t2, "pos", 7)
    raw(a, t5, "pos", 2)
    assert shown_groups(a.todo_list()) == [("No priority", [t4, t5, t2, t1, t3])]
    raw(a, t5, "created", 1)
    assert shown_groups(a.todo_list()) == [("No priority", [t5, t4, t2, t1, t3])]
    # A `pos` that is not allowed is 0 (1.6).
    for bad in (-1, 2 ** 53, "1", None, Number("1.0")):
        raw(a, t4, "pos", bad)
        assert shown_groups(a.todo_list()) == [("No priority", [t5, t2, t1, t3, t4])]
    # Each group on its own.
    later(a, a.set_priority, t2, 3)
    assert shown_groups(a.todo_list()) == [("High", [t2]), ("No priority", [t5, t1, t3, t4])]


def test_pos_orders_tasks_without_a_start(new=Install):
    # covers: 2.1, 4.2
    a = install(new)
    t1, t2, t3, t4, t5, t6 = (task(a, n) for n in range(1, 7))
    for t, start, at in ((t1, None, 50), (t2, None, 20), (t3, None, 30),
                         (t4, 600, 90), (t5, 540, 95), (t6, None, 10)):
        raw(a, t, "place", place(MONDAY, 1, start, at))
    assert a.day_parts(MONDAY)[1] == [t5, t4, t6, t2, t3, t1]
    raw(a, t1, "pos", 1)
    raw(a, t3, "pos", 1)
    raw(a, t6, "pos", 5)
    # `pos` 1 by `at` (t3 30, t1 50), then `pos` 5, then `pos` 0 by `at`.
    assert a.day_parts(MONDAY)[1] == [t5, t4, t3, t1, t6, t2]
    # A task with a start keeps its place by `start`, whatever its `pos`.
    raw(a, t5, "pos", 9)
    raw(a, t4, "pos", 1)
    assert a.day_parts(MONDAY)[1] == [t5, t4, t3, t1, t6, t2]
    # 3.7 leaves `pos` as it is: back where it was without the start.
    later(a, a.set_start, t3, 700)
    assert a.day_parts(MONDAY)[1] == [t5, t4, t3, t1, t6, t2]
    later(a, a.set_start, t5, None)
    assert a.day_parts(MONDAY)[1] == [t4, t3, t1, t6, t5, t2]
    assert a.value(t5, "pos") == 9


# ---- 3.6: a drop at a position -----------------------------------------------

def test_drop_inside_a_part(new=Install):
    # covers: 3.6, 1.12
    a = install(new)
    t1, t2, t3, t4 = (task(a, n, "x", MONDAY, 1) for n in (1, 2, 3, 4))
    timed = task(a, 5, "x", MONDAY, 1)
    later(a, a.set_start, timed, 600)
    assert a.day_parts(MONDAY)[1] == [timed, t1, t2, t3, t4]
    n = count(a)
    # t4 before t2: one edit, `pos` 1, 2, 3, ... to the new hand list.
    later(a, a.drop_on_day, t4, MONDAY, 1, t2)
    assert a.day_parts(MONDAY)[1] == [timed, t1, t4, t2, t3]
    assert last(a) == [(t1, "pos", 1), (t4, "pos", 2), (t2, "pos", 3), (t3, "pos", 4)]
    assert count(a) == n + 1
    # The place is not written again (the task is already there), `at` stays.
    assert a.value(t4, "place")["at"] == a.value(t1, "place")["at"] + 3
    # Unchanged values are dropped (1.12 step 1): t1 to the end.
    later(a, a.drop_on_day, t1, MONDAY, 1, None)
    assert last(a) == [(t4, "pos", 1), (t2, "pos", 2), (t3, "pos", 3), (t1, "pos", 4)]
    assert a.day_parts(MONDAY)[1] == [timed, t4, t2, t3, t1]
    # The place it has: before itself, before the next, at the end when last.
    n = count(a)
    later(a, a.drop_on_day, t2, MONDAY, 1, t2)
    later(a, a.drop_on_day, t2, MONDAY, 1, t3)
    later(a, a.drop_on_day, t1, MONDAY, 1, None)
    assert count(a) == n
    # Before a task with a start: the nearest end of the hand list, the first.
    later(a, a.drop_on_day, t3, MONDAY, 1, timed)
    assert a.day_parts(MONDAY)[1] == [timed, t3, t4, t2, t1]
    # A task with a start keeps its place: the drop does nothing.
    n = count(a)
    later(a, a.drop_on_day, timed, MONDAY, 1, None)
    later(a, a.drop_on_day, timed, MONDAY, 1, t1)
    assert count(a) == n


def test_drop_onto_another_part_or_day(new=Install):
    # covers: 3.6
    a = install(new)
    t1, t2 = (task(a, n, "x", MONDAY, 0) for n in (1, 2))
    mover = task(a, 3, "x", TUESDAY, 2)
    later(a, a.set_start, mover, 800)
    a.clock.advance(1)
    now = a.now()
    # From another day, before t2: the new place (start dropped: another
    # part), then the hand list.
    a.drop_on_day(mover, MONDAY, 0, t2)
    assert last(a) == [(mover, "place", place(MONDAY, 0, None, now)),
                       (t1, "pos", 1), (mover, "pos", 2), (t2, "pos", 3)]
    assert a.day_parts(MONDAY)[0] == [t1, mover, t2]
    # Onto its own day, into another part, at the end.
    later(a, a.drop_on_day, t1, MONDAY, 3, None)
    # Its `pos` 1 is already the value: only the place is written.
    assert [w[:2] for w in last(a)] == [(t1, "place")] and a.value(t1, "pos") == 1
    # With a start time of that part: as with no position, `pos = 0`.
    later(a, a.set_start, t1, 1300)
    a.clock.advance(1)
    now = a.now()
    a.drop_on_day(t1, TUESDAY, 3, None)
    assert last(a) == [(t1, "place", place(TUESDAY, 3, 1300, now)), (t1, "pos", 0)]
    assert a.value(t1, "pos") == 0


def test_drop_on_the_todo_list(new=Install):
    # covers: 3.6, 4.1
    a = install(new)
    h1, h2, h3 = (task(a, n) for n in (1, 2, 3))
    l1, l2 = (task(a, n) for n in (4, 5))
    for t in (h1, h2, h3):
        later(a, a.set_priority, t, 3)
    for t in (l1, l2):
        later(a, a.set_priority, t, 1)
    assert shown_groups(a.todo_list()) == [("High", [h1, h2, h3]), ("Low", [l1, l2])]
    later(a, a.drop_on_todo, h3, h1)
    assert shown_groups(a.todo_list()) == [("High", [h3, h1, h2]), ("Low", [l1, l2])]
    assert last(a) == [(h3, "pos", 1), (h1, "pos", 2), (h2, "pos", 3)]
    # Before a card of a lower group: the end of its own; of a higher: the start.
    later(a, a.drop_on_todo, h3, l1)
    assert shown_groups(a.todo_list()) == [("High", [h1, h2, h3]), ("Low", [l1, l2])]
    later(a, a.drop_on_todo, l2, h2)
    assert shown_groups(a.todo_list()) == [("High", [h1, h2, h3]), ("Low", [l2, l1])]
    assert a.value(l2, "prio") == 1
    # From a day: `place = null`, then the hand list of its own group.
    day = task(a, 6, "x", MONDAY, 1)
    later(a, a.set_priority, day, 1)
    later(a, a.drop_on_todo, day, l1)
    assert last(a) == [(day, "place", None), (day, "pos", 2), (l1, "pos", 3)]
    assert shown_groups(a.todo_list()) == [("High", [h1, h2, h3]), ("Low", [l2, day, l1])]
    none = task(a, 7, "x", MONDAY, 1)
    later(a, a.drop_on_todo, none, l1)
    assert last(a) == [(none, "place", None), (none, "pos", 1)]


def test_put_with_no_position_and_move_reset_pos(new=Install):
    # covers: 3.6, 5.6
    a = install(new)
    t1, t2, t3 = (task(a, n, "x", MONDAY, 1) for n in (1, 2, 3))
    later(a, a.drop_on_day, t3, MONDAY, 1, t1)
    assert a.day_parts(MONDAY)[1] == [t3, t1, t2]
    # The task view's control: `place`, then `pos = 0`.
    a.clock.advance(1)
    now = a.now()
    a.put_on_day(t3, TUESDAY, 1)
    assert last(a) == [(t3, "place", place(TUESDAY, 1, None, now)), (t3, "pos", 0)]
    later(a, a.put_on_day, t3, MONDAY, 1)
    assert a.day_parts(MONDAY)[1] == [t1, t2, t3]
    # Already there: nothing, `pos` stays (the To-do list too).
    n = count(a)
    later(a, a.put_on_day, t1, MONDAY, 1)
    assert count(a) == n and a.value(t1, "pos") == 2
    later(a, a.put_on_todo, t1)
    assert last(a) == [(t1, "place", None), (t1, "pos", 0)]
    raw(a, t1, "pos", 4)
    n = count(a)
    later(a, a.put_on_todo, t1)
    assert count(a) == n and a.value(t1, "pos") == 4
    # A task with `pos` 0: the one write of `place`, as before hand order.
    t4 = task(a, 4)
    a.clock.advance(1)
    now = a.now()
    a.put_on_day(t4, TUESDAY, 2)
    assert last(a) == [(t4, "place", place(TUESDAY, 2, None, now))]


def test_move_to_the_next_day_resets_pos(new=App):
    # covers: 5.6
    a = install(new, MONDAY)
    t1, t2 = (task(a, n, "x", MONDAY, 0) for n in (1, 2))
    later(a, a.set_length, t2, 500)
    later(a, a.drop_on_day, t2, MONDAY, 0, t1)
    assert a.value(t2, "pos") == 1
    a.clock.advance(1)
    now = a.now()
    a.move(t2, MONDAY)
    assert last(a) == [(t2, "place", place(TUESDAY, 0, None, now)), (t2, "pos", 0)]


def test_no_undo_for_the_hand_order(new=Install):
    # covers: 7.1, 7.5
    a = install(new)
    t1, t2 = (task(a, n, "x", MONDAY, 1) for n in (1, 2))
    mover = task(a, 3, "x", TUESDAY, 1)
    later(a, a.drop_on_day, t2, MONDAY, 1, t1)
    assert not a.undo_offered(t2, "place")
    # A drop from another day fills the slot of `place` (7.1); its Undo
    # writes `place` back and leaves `pos` (7.3).
    later(a, a.drop_on_day, mover, MONDAY, 1, t1)
    assert a.undo_offered(mover, "place")
    later(a, a.undo, mover, "place")
    assert a.value(mover, "place")["day"] == TUESDAY and a.value(mover, "pos") == 2
    # Reordering another task leaves an offer of the moved one alone.
    later(a, a.drop_on_day, mover, MONDAY, 1, None)
    assert a.undo_offered(mover, "place")
    later(a, a.drop_on_day, t1, MONDAY, 1, None)
    assert a.undo_offered(mover, "place")


def test_a_drop_that_waited(new=App):
    # covers: 0.1
    a = install(new)
    t1, t2, t3 = (task(a, n, "x", MONDAY, 1) for n in (1, 2, 3))
    # Dropped before a task that is no longer on the target: not carried out.
    later(a, a.put_on_day, t2, TUESDAY, 1)
    n = count(a)
    a.press("drop_on_day", t3, MONDAY, 1, t2)
    assert count(a) == n
    later(a, a.delete, t1)
    n = count(a)
    a.press("drop_on_day", t3, MONDAY, 1, t1)
    assert count(a) == n
    a.press("drop_on_todo", t3, t2)
    assert count(a) == n
    a.press("drop_on_day", t3, MONDAY, 0, None)
    assert [w[:2] for w in last(a)] == [(t3, "place"), (t3, "pos")]


TESTS = [test_pos_orders_the_todo_groups, test_pos_orders_tasks_without_a_start,
         test_drop_inside_a_part, test_drop_onto_another_part_or_day,
         test_drop_on_the_todo_list, test_put_with_no_position_and_move_reset_pos,
         test_move_to_the_next_day_resets_pos, test_no_undo_for_the_hand_order,
         test_a_drop_that_waited]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 3.6, 4.1, 4.2
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class PosIgnored(Install):
    def _hand_key(self, task, then):
        return (then, task.encode())


class WithoutPosFirst(Install):
    def _hand_key(self, task, then):
        pos = self.value(task, "pos")
        return (pos != 0, pos, then, task.encode())


class PosThenId(Install):
    def _hand_key(self, task, then):
        pos = self.value(task, "pos")
        return (pos == 0, pos, task.encode()) if pos else (True, 0, then, task.encode())


class PosOrdersTasksWithAStart(Install):
    def day_parts(self, day):
        parts = [[], [], [], []]
        for task in self.tasks_on(day):
            parts[self.value(task, "place")["part"]].append(task)

        def order(task):
            place = self.value(task, "place")
            return (place["start"] is None,) + self._hand_key(
                task, (place["start"] or 0, place["at"]))
        return [sorted(part, key=order) for part in parts]


class DropIgnoresThePosition(Install):
    def _put(self, task, day, part, positioned, before):
        super()._put(task, day, part, False, before)


class DropWritesTheDroppedTaskOnly(Install):
    def _act(self, now, writes, creating=False):
        moved = [w for w in writes if w[1] == "place"]
        if any(w[1] == "pos" for w in writes) and len(writes) > 1 + len(moved):
            task = moved[0][0] if moved else None
            if task is None:
                # The task whose `pos` changes the most is the dropped one.
                task = max((w for w in writes if w[1] == "pos"),
                           key=lambda w: abs(w[2] - self.value(w[0], "pos")))[0]
            writes = moved + [w for w in writes if w[1] == "pos" and w[0] == task]
        return super()._act(now, writes, creating)


class HandListHasTasksWithAStart(Install):
    def _put(self, task, day, part, positioned, before):
        if not positioned or day is None:
            return super()._put(task, day, part, positioned, before)
        shown = self.target_list(day, part)
        order = [t for t in shown if t != task]
        k = len(order) if before is None or before not in shown else \
            len([t for t in shown[:shown.index(before)] if t != task])
        order.insert(k, task)
        place = self.value(task, "place")
        there = place is not None and place["day"] == day and place["part"] == part
        if there and order == shown:
            return
        now = self.now()
        writes = [] if there else [(task, "place", {"day": day, "part": part,
                                                    "start": None, "at": now})]
        self._act(now, writes + [(t, "pos", n + 1) for n, t in enumerate(order)])


class HandListIsTheWholeTodoList(Install):
    def _put(self, task, day, part, positioned, before):
        if day is not None or not positioned:
            return super()._put(task, day, part, positioned, before)
        prio = self.value
        try:
            self.value = lambda t, f: 0 if f == "prio" else prio(t, f)
            return super()._put(task, day, part, positioned, before)
        finally:
            del self.value


class DropInPlaceRenumbersAnyway(Install):
    def _put(self, task, day, part, positioned, before):
        n = len(self.edits)
        super()._put(task, day, part, positioned, before)
        if positioned and len(self.edits) == n:
            shown = self.target_list(day, part)
            if task in shown:
                self._act(self.now(), [(t, "pos", k + 1) for k, t in enumerate(shown)])


class PutKeepsPos(Install):
    def _act(self, now, writes, creating=False):
        if len(writes) == 2 and writes[1][1:] == ("pos", 0):
            writes = writes[:1]
        return super()._act(now, writes, creating)


class PutWritesPosFirst(Install):
    def _act(self, now, writes, creating=False):
        if len(writes) == 2 and writes[1][1:] == ("pos", 0):
            writes = writes[::-1]
        return super()._act(now, writes, creating)


class PutOnTheTodoListAgainResetsPos(Install):
    def _put(self, task, day, part, positioned, before):
        if day is None and not positioned and self.value(task, "place") is None:
            return self._act(self.now(), [(task, "place", None), (task, "pos", 0)])
        return super()._put(task, day, part, positioned, before)


class DropRefreshesAt(Install):
    def _act(self, now, writes, creating=False):
        if writes and writes[0][1] == "pos" and len(writes) > 1:
            place = self.value(writes[0][0], "place")
            if place is not None:
                task = [w[0] for w in writes if w[1] == "pos"]
                writes = [(t, "place", dict(self.value(t, "place"), at=now))
                          for t in task[:1]] + writes
        return super()._act(now, writes, creating)


class ReorderHasUndo(Install):
    def _act(self, now, writes, creating=False):
        outcome = super()._act(now, writes, creating)
        for item, field, value in writes:
            if field == "pos" and outcome == "written" and self.entry(item, "place"):
                self._slots()[item, "place"] = (self.value(item, "place"),
                                                self.value(item, "place"),
                                                self.entry(item, "place"))
        return outcome


class UndoOfPlaceAlsoResetsPos(Install):
    def undo(self, task, field):
        super().undo(task, field)
        if field == "place":
            self._act(self.now(), [(task, "pos", 0)])


class WaitedDropBeforeAMissingTaskGoesToTheEnd(App):
    def _control(self, name, args):
        if name in ("drop_on_todo", "drop_on_day"):
            return self.card_shown(args[0])
        return super()._control(name, args)

    def _put(self, task, day, part, positioned, before):
        if before is not None and before not in self.target_list(day, part):
            before = None
        super()._put(task, day, part, positioned, before)


PLANTED = [
    (PosIgnored, test_pos_orders_the_todo_groups),
    (PosIgnored, test_pos_orders_tasks_without_a_start),
    (WithoutPosFirst, test_pos_orders_the_todo_groups),
    (WithoutPosFirst, test_pos_orders_tasks_without_a_start),
    (PosThenId, test_pos_orders_the_todo_groups),
    (PosThenId, test_pos_orders_tasks_without_a_start),
    (PosOrdersTasksWithAStart, test_pos_orders_tasks_without_a_start),
    (DropIgnoresThePosition, test_drop_inside_a_part),
    (DropIgnoresThePosition, test_drop_on_the_todo_list),
    (DropWritesTheDroppedTaskOnly, test_drop_inside_a_part),
    (HandListHasTasksWithAStart, test_drop_inside_a_part),
    (HandListIsTheWholeTodoList, test_drop_on_the_todo_list),
    (DropInPlaceRenumbersAnyway, test_drop_inside_a_part),
    (PutKeepsPos, test_put_with_no_position_and_move_reset_pos),
    (PutKeepsPos, test_move_to_the_next_day_resets_pos),
    (PutWritesPosFirst, test_put_with_no_position_and_move_reset_pos),
    (PutOnTheTodoListAgainResetsPos, test_put_with_no_position_and_move_reset_pos),
    (DropRefreshesAt, test_drop_inside_a_part),
    (ReorderHasUndo, test_no_undo_for_the_hand_order),
    (UndoOfPlaceAlsoResetsPos, test_no_undo_for_the_hand_order),
    (WaitedDropBeforeAMissingTaskGoesToTheEnd, test_a_drop_that_waited),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.1, 3.6, 4.1, 4.2, 5.6, 7.1
    with pytest.raises(AssertionError):
        test(planted)
