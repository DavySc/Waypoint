"""Creating, editing and deleting a task and changing a budget on the
reference: SPEC.md 3.2, 3.3, 3.5 and 3.9.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).  The timer
rule of 3.5 is not tested here: the timer is not in the reference yet.
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.storage import App
from harness.reference.usually import title_key
from harness.tests.lists_kit import (
    shown_groups,
    MONDAY, SUNDAY, TUESDAY, count, install, last, later, log, raw, step, task, wrote)


# ---- 3.2 -------------------------------------------------------------------

def test_create_a_task_in_the_todo_view(new=Install):
    # covers: 3.2
    a = install(new)
    a.rng.force(bytes.fromhex("0123456789abcdef"))
    now = a.now()
    t = a.create_task("  Write\tthe report \n")
    # The id: "t" and 16 hex digits from 8 random bytes (0.3).
    assert t == "t0123456789abcdef"
    # One edit: `created`, then the cleaned title; no `place`.
    assert count(a) == 1
    assert wrote(a, now, 0, [(t, "created", now), (t, "title", "Write the report")])
    assert a.value(t, "place") is None and a.visible(t)
    assert shown_groups(a.todo_list()) == [("To-do", [t])]
    # Fields it did not write have their defaults.
    assert [a.value(t, f) for f in ("icon", "prio", "len", "done", "kept", "deleted")] == \
        ["task", 0, 0, None, 0, False]
    # A second task gets another id.
    u = later(a, a.create_task, "x")
    assert u != t and items.kind_of(u) == "t" and count(a) == 2


def test_create_a_task_in_a_part_of_a_day(new=Install):
    # covers: 3.2
    a = install(new)
    for part in (0, 1, 2, 3):
        a.clock.advance(7)
        now = a.now()
        a.rng.force(bytes([part]) * 8)
        t = a.create_task("x", TUESDAY, part)
        assert t == "t" + ("%02x" % part) * 8
        place = {"day": TUESDAY, "part": part, "start": None, "at": now}
        assert wrote(a, now, 0, [(t, "created", now), (t, "title", "x"), (t, "place", place)])
        assert a.value(t, "place") == place and a.value(t, "created") == now
        assert a.day_parts(TUESDAY)[part] == [t]
        # Creating fills no undo slot (7.1).
        assert not a.undo_offered(t, "place")
        assert a.moved_line(None) is None and a.moved_line(TUESDAY) is None
    assert count(a) == 4 and shown_groups(a.todo_list()) == []


def test_create_with_an_empty_title_does_nothing(new=Install):
    # covers: 3.2
    a = install(new)
    marker = bytes(range(8))
    a.rng.force(marker)
    for text in ("", " ", " \t\n ", "　 ", "\x00\x1f\x7f\x9f"):
        assert a.create_task(text) is None
        assert a.create_task(text, MONDAY, 2) is None
    # Nothing was written and no id was generated.
    assert count(a) == 0 and log(a) == b"" and a.rng.forced == [marker]
    assert a.task_ids() == []


def test_create_cleans_the_title(new=Install):
    # covers: 3.2
    a = install(new)
    # 0.3 first (a line break becomes a space), then 3.1.
    assert a.value(task(a, 1, "a\nb\x7fc"), "title") == "a b c"
    assert a.value(task(a, 2, "  x  y  "), "title") == "x  y"
    assert a.value(task(a, 3, "a" * 250), "title") == "a" * 200
    assert a.value(task(a, 4, " " + "a" * 199 + " b", MONDAY, 1), "title") == "a" * 199
    assert a.value(task(a, 5, "a" * 199 + "　" * 5 + "b"), "title") == "a" * 199
    assert a.value(task(a, 6, " " * 300 + "x"), "title") == "x"


# ---- 3.3 -------------------------------------------------------------------

def test_edit_the_title(new=Install):
    # covers: 3.3
    a = install(new)
    t = task(a, 1, "old", MONDAY, 1)
    a.clock.advance(5)
    now = a.now()
    a.set_title(t, "  new\ttitle  ")
    assert wrote(a, now, 0, [(t, "title", "new title")]) and count(a) == 2
    for text in ("", "   ", "\n", "　"):        # empty: do nothing
        later(a, a.set_title, t, text)
    later(a, a.set_title, t, " new title ")         # the same: nothing is written
    assert count(a) == 2 and a.value(t, "title") == "new title"
    later(a, a.set_title, t, "b" * 300)
    assert a.value(t, "title") == "b" * 200
    later(a, a.set_title, t, "c" * 199 + " " + "d")
    assert a.value(t, "title") == "c" * 199


def test_edit_icon_and_priority(new=Install):
    # covers: 3.3
    a = install(new)
    t = task(a, 1)
    assert len(items.ICONS) == 12
    for icon in items.ICONS[1:] + items.ICONS[:1]:
        a.clock.advance(1)
        now, before = a.now(), count(a)
        a.set_icon(t, icon)
        assert wrote(a, now, 0, [(t, "icon", icon)]) and count(a) == before + 1
        assert a.value(t, "icon") == icon
    for prio in (3, 2, 1, 0):
        a.clock.advance(1)
        now, before = a.now(), count(a)
        a.set_priority(t, prio)
        assert wrote(a, now, 0, [(t, "prio", prio)]) and count(a) == before + 1
        assert a.value(t, "prio") == prio
    # The same value again writes nothing (1.12 step 1).
    before = count(a)
    later(a, a.set_icon, t, "task")
    later(a, a.set_priority, t, 0)
    assert count(a) == before
    # 3.3: the controls offer only the allowed values; another is not an action.
    for call, value in ((a.set_icon, "star"), (a.set_icon, ""), (a.set_icon, 3),
                        (a.set_priority, 4), (a.set_priority, -1), (a.set_priority, True),
                        (a.set_priority, "1")):
        try:
            call(t, value)
        except ValueError:
            pass
        else:
            raise AssertionError("accepted %r" % (value,))
    assert count(a) == before


def test_edit_the_length(new=Install):
    # covers: 3.3
    a = install(new)
    t = task(a, 1)
    for minutes, want in ((30, 30), (1441, 1440), (1, 1), (9999, 1440), (1439, 1439),
                          (1440, 1440), (-1, 0), (5, 5), (0, 0), (7, 7), (-9999, 0)):
        a.clock.advance(1)
        now, before = a.now(), count(a)
        a.set_length(t, minutes)
        assert a.value(t, "len") == want
        assert wrote(a, now, 0, [(t, "len", want)]) and count(a) == before + 1
    before = count(a)
    later(a, a.set_length, t, -5)                   # 0 again: nothing is written
    assert count(a) == before


def test_an_edit_writes_only_its_field(new=Install):
    # covers: 3.3
    a = install(new)
    t = task(a, 1, "x", MONDAY, 2)
    other = task(a, 2, "y", MONDAY, 2)
    fields = ("title", "created", "icon", "prio", "place", "len", "done", "kept", "deleted")

    def state(which):
        return {f: a.value(which, f) for f in fields}
    for field, act, value in (("title", a.set_title, "z"), ("icon", a.set_icon, "mail"),
                              ("prio", a.set_priority, 2), ("len", a.set_length, 45)):
        was, was_other = state(t), state(other)
        later(a, act, t, value)
        assert last(a) == [(t, field, value)]
        assert state(t) == dict(was, **{field: value}) and state(other) == was_other


# ---- 3.5 -------------------------------------------------------------------

def test_delete_a_task(new=Install):
    # covers: 3.5
    a = install(new)
    t = task(a, 1, "gone", MONDAY, 1)
    keep = task(a, 2, "stays", MONDAY, 1)
    todo = task(a, 3, "todo")
    later(a, a.set_length, t, 600)
    s = step(a, 9, t)
    assert a.free(MONDAY) == -120 and a.steps(t) == [s]
    a.clock.advance(5)
    now, before = a.now(), count(a)
    place = a.value(t, "place")
    a.delete(t)
    # One edit with one write.
    assert wrote(a, now, 0, [(t, "deleted", True)]) and count(a) == before + 1
    assert a.value(t, "deleted") is True and not a.visible(t)
    # It is gone from everything shown (2.6); nothing else of it changed.
    assert a.day_parts(MONDAY) == [[], [keep], [], []] and a.free(MONDAY) == 480
    assert a.steps(t) == [] and a.card(t) is None
    assert (a.value(t, "title"), a.value(t, "len"), a.value(t, "place")) == ("gone", 600, place)
    assert a.value(s, "deleted") is False
    # Deleting it again writes nothing.
    later(a, a.delete, t)
    assert count(a) == before + 1
    # A task on the To-do list.
    later(a, a.delete, todo)
    assert last(a) == [(todo, "deleted", True)] and shown_groups(a.todo_list()) == []
    assert a.visible(keep)


def test_edits_to_a_deleted_task_are_stored_and_stay_hidden(new=Install):
    # covers: 3.5
    a = install(new)
    t = task(a, 1, "x", MONDAY, 0)
    later(a, a.delete, t)
    later(a, a.set_title, t, "renamed")
    later(a, a.set_length, t, 50)
    later(a, a.put_on_day, t, TUESDAY, 1)
    assert (a.value(t, "title"), a.value(t, "len")) == ("renamed", 50)
    assert not a.visible(t)
    assert a.day_parts(TUESDAY) == [[], [], [], []] and a.free(TUESDAY) == 480
    # Undo of the delete (7.3) shows it again with those edits.
    assert a.undo_offered(t, "deleted")
    later(a, a.undo, t, "deleted")
    assert a.visible(t) and a.day_parts(TUESDAY) == [[], [t], [], []]
    assert a.free(TUESDAY) == 430


# ---- 3.9 -------------------------------------------------------------------

def test_change_a_budget(new=Install):
    # covers: 3.9
    a = install(new)
    assert a.value("settings", "budget") == [480] * 7
    a.clock.advance(1)
    now = a.now()
    a.change_budget(2, 300)
    # The whole array is written, one edit.
    assert wrote(a, now, 0, [("settings", "budget", [480, 480, 300, 480, 480, 480, 480])])
    assert count(a) == 1
    want = [480, 480, 300, 480, 480, 480, 480]
    for index, minutes, clamped in ((0, 0, 0), (6, 1440, 1440), (1, 1441, 1440),
                                    (3, 9999, 1440), (4, -1, 0), (5, 1, 1), (2, 1439, 1439)):
        a.clock.advance(1)
        now, before = a.now(), count(a)
        a.change_budget(index, minutes)
        want[index] = clamped
        assert a.value("settings", "budget") == want
        assert wrote(a, now, 0, [("settings", "budget", want)]) and count(a) == before + 1
    # The same value again writes nothing (1.12 step 1), clamped or not.
    before = count(a)
    later(a, a.change_budget, 5, 1)
    later(a, a.change_budget, 3, 5000)
    later(a, a.change_budget, 4, -7)
    assert count(a) == before
    # A budget has no Undo (7.1).
    assert a._slots() == {}


def test_budget_index_0_is_monday(new=Install):
    # covers: 3.9
    a = install(new)
    later(a, a.change_budget, 0, 60)
    later(a, a.change_budget, 6, 90)
    assert a.day_line(MONDAY) == ("1 h free", False)
    assert a.day_line(SUNDAY) == ("1 h 30 free", False)
    assert a.day_line(TUESDAY) == ("8 h free", False)


def test_change_a_budget_that_is_not_allowed_in_the_cache(new=Install):
    # covers: 3.9
    a = install(new)
    # The array in the cache is not allowed, so the default is what is
    # read (1.6); the edit writes the whole array from that.
    for bad in ([100] * 6, [100] * 8, [100] * 6 + [1441], "x", None):
        raw(a, "settings", "budget", bad)
        assert a.value("settings", "budget") == [480] * 7
        later(a, a.change_budget, 1, 30)
        assert last(a) == [("settings", "budget", [480, 30, 480, 480, 480, 480, 480])]
    # Step 1 of 1.12 compares with the raw value: writing the default
    # over a value that is not allowed is a real write.
    raw(a, "settings", "budget", [100] * 6)
    before = count(a)
    later(a, a.change_budget, 1, 480)
    assert count(a) == before + 1 and last(a) == [("settings", "budget", [480] * 7)]


# ---- on the reference with a folder ----------------------------------------

TESTS = [test_create_a_task_in_the_todo_view, test_create_a_task_in_a_part_of_a_day,
         test_create_with_an_empty_title_does_nothing, test_create_cleans_the_title,
         test_edit_the_title, test_edit_icon_and_priority, test_edit_the_length,
         test_an_edit_writes_only_its_field, test_delete_a_task,
         test_edits_to_a_deleted_task_are_stored_and_stay_hidden, test_change_a_budget,
         test_budget_index_0_is_monday,
         test_change_a_budget_that_is_not_allowed_in_the_cache]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 3.2, 3.3, 3.5, 3.9
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class _Create(Install):
    """create_task again, with places to plant a bug."""
    clean = staticmethod(lambda text: items.clean_title(items.entered_text(text)))
    creating = True
    make_id = staticmethod(lambda data: "t" + data.hex())

    def writes(self, task, now, title, day, part):
        out = [(task, "created", now), (task, "title", title)]
        if day is not None:
            out.append((task, "place", {"day": day, "part": part, "start": None, "at": now}))
        return out

    def create_task(self, text, day=None, part=None, prio=0):
        title = self.clean(text)
        if title == "":
            return None
        now = self.now()
        task = self.make_id(self.rng.bytes(8))
        writes = self.writes(task, now, title, day, part)
        if prio > 0:
            writes.append((task, "prio", prio))
        usual = self.key_usually(title_key(title))     # 3.2, 8.2
        if usual is not None:
            writes.append((task, "len", usual))
        self._act(now, writes, creating=self.creating)
        return task


class CreateDoesNotClean(_Create):
    clean = staticmethod(lambda text: text)


class CreateStripsOnly(_Create):
    clean = staticmethod(lambda text: items.clean_title(text))


class CreateCutsWithoutCleaningAgain(_Create):
    clean = staticmethod(lambda text: items._strip(items.entered_text(text))[:200])


class CreateCutsBeforeCleaning(_Create):
    clean = staticmethod(lambda text: items.clean_title(items.entered_text(text)[:200]))


class CreateWithAShortId(_Create):
    make_id = staticmethod(lambda data: "t" + data[:7].hex() + "00")


class CreateWithAnIdFromTheClock(_Create):
    def make_id(self, data):
        return "t%016x" % self.now()


class CreateWritesTheTitleFirst(_Create):
    def writes(self, task, now, title, day, part):
        out = super().writes(task, now, title, day, part)
        return [out[1], out[0]] + out[2:]


class CreateWithoutCreated(_Create):
    def writes(self, task, now, title, day, part):
        return super().writes(task, now, title, day, part)[1:]


class CreateInTheTodoViewPutsItOnToday(_Create):
    def writes(self, task, now, title, day, part):
        return super().writes(task, now, title, day or self.today(), part or 0)


class CreateInADayStaysOnTheTodoList(_Create):
    def writes(self, task, now, title, day, part):
        return super().writes(task, now, title, None, None)


class CreateInAnyPartGoesToAnytime(_Create):
    def writes(self, task, now, title, day, part):
        return super().writes(task, now, title, day, 0)


class CreateWithAtZero(_Create):
    def writes(self, task, now, title, day, part):
        out = super().writes(task, now, title, day, part)
        if day is not None:
            out[2][2]["at"] = 0
        return out


class CreateWithAStartTime(_Create):
    def writes(self, task, now, title, day, part):
        out = super().writes(task, now, title, day, part)
        if part:
            out[2][2]["start"] = (0, 0, 720, 1080)[part]
        return out


class CreateFillsAnUndoSlot(_Create):
    creating = False


class CreateInTwoEdits(_Create):
    def create_task(self, text, day=None, part=None, prio=0):
        task = super().create_task(text, None, None, prio=prio)
        if task is not None and day is not None:
            now = self.now()
            self._act(now, [(task, "place", {"day": day, "part": part, "start": None,
                                             "at": now})], creating=True)
        return task


class CreateMakesAnIdForNothing(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        if items.clean_title(items.entered_text(text)) == "":
            self.rng.bytes(8)
            return None
        return super().create_task(text, day, part, prio=prio)


class CreateWritesAnEmptyTitle(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        made = super().create_task(text, day, part, prio=prio)
        if made is None:
            now = self.now()
            made = "t" + "f" * 16
            self.edit(now, [(made, "created", now)])
        return made


class TitleNotCleaned(Install):
    def set_title(self, task, text):
        if items.clean_title(items.entered_text(text)) != "":
            self._act(self.now(), [(task, "title", items.entered_text(text))])


class TitleCutNotCleanedAgain(Install):
    def set_title(self, task, text):
        title = items._strip(items.entered_text(text))[:200]
        if title != "":
            self._act(self.now(), [(task, "title", title)])


class EmptyTitleDeletes(Install):
    def set_title(self, task, text):
        if items.clean_title(items.entered_text(text)) == "":
            self._act(self.now(), [(task, "deleted", True)])
        else:
            super().set_title(task, text)


class EmptyTitleIsWritten(Install):
    def set_title(self, task, text):
        self.edit(self.now(), [(task, "title", items.clean_title(items.entered_text(text)))])


class SameValueWrittenAgain(Install):
    """Without step 1 of 1.12: every write is kept."""
    @staticmethod
    def _kept(cache, writes):
        return list(writes)


class LengthNotClamped(Install):
    def set_length(self, task, minutes):
        self._act(self.now(), [(task, "len", minutes)])


class LengthClampedAt1439(Install):
    def set_length(self, task, minutes):
        self._act(self.now(), [(task, "len", min(max(minutes, 0), 1439))])


class NegativeLengthIsItsSize(Install):
    def set_length(self, task, minutes):
        super().set_length(task, abs(minutes))


class PriorityFiveLevels(Install):
    def set_priority(self, task, prio):
        if prio == 4:
            self._act(self.now(), [(task, "prio", 3)])
        else:
            super().set_priority(task, prio)


class AnyIconWritten(Install):
    def set_icon(self, task, icon):
        self._act(self.now(), [(task, "icon", icon)])


class IconAlsoWritesPriority(Install):
    def set_icon(self, task, icon):
        self._act(self.now(), [(task, "icon", icon), (task, "prio", 1)])


class PriorityTouchesCreated(Install):
    def set_priority(self, task, prio):
        now = self.now()
        self._act(now, [(task, "prio", prio), (task, "created", now)])


class LengthEditClearsKept(Install):
    def set_length(self, task, minutes):
        self._act(self.now(), [(task, "len", min(max(minutes, 0), 1440)), (task, "kept", 7)])


class TitleEditOnEveryTask(Install):
    def set_title(self, task, text):
        for each in self.task_ids():
            super().set_title(each, text)


class DeleteEmptiesTheTitle(Install):
    def delete(self, task):
        self.edit(self.now(), [(task, "title", "")])


class DeleteAlsoTakesItOffTheDay(Install):
    def delete(self, task):
        self._act(self.now(), [(task, "deleted", True), (task, "place", None)])


class DeleteAlsoDeletesTheSteps(Install):
    def delete(self, task):
        self._act(self.now(), [(task, "deleted", True)]
                  + [(s, "deleted", True) for s in self.steps(task)])


class DeleteAlsoTicks(Install):
    def delete(self, task):
        now = self.now()
        self._act(now, [(task, "deleted", True), (task, "done", now)])


class DeletedTaskStillCounts(Install):
    def tasks_on(self, day):
        return [t for t in self.task_ids() if self.value(t, "title") != ""
                and (self.value(t, "place") or {}).get("day") == day]


class EditsToADeletedTaskAreRefused(Install):
    def _act(self, now, writes, creating=False):
        if any(items.kind_of(i) == "t" and f != "deleted" and self.value(i, "deleted")
               for i, f, _ in writes):
            return "dropped"
        return super()._act(now, writes, creating)


class EditingADeletedTaskBringsItBack(Install):
    def set_title(self, task, text):
        self._act(self.now(), [(task, "title", items.clean_title(text)),
                               (task, "deleted", False)])


class BudgetSetsEveryDay(Install):
    def change_budget(self, index, minutes):
        self._act(self.now(), [("settings", "budget", [min(max(minutes, 0), 1440)] * 7)])


class BudgetNotClamped(Install):
    def change_budget(self, index, minutes):
        budget = list(self.value("settings", "budget"))
        budget[index] = minutes
        self._act(self.now(), [("settings", "budget", budget)])


class BudgetClampedToAWorkingDay(Install):
    def change_budget(self, index, minutes):
        super().change_budget(index, min(minutes, 1439))


class BudgetIndex0IsSunday(Install):
    def change_budget(self, index, minutes):
        super().change_budget((index + 1) % 7, minutes)


class BudgetFromTheRawValue(Install):
    def change_budget(self, index, minutes):
        entry = self.cache().get(("settings", "budget"))
        budget = list(entry[1].value) if entry and isinstance(entry[1].value, list) \
            else [480] * 7
        budget = (budget + [480] * 7)[:7]
        budget[index] = min(max(minutes, 0), 1440)
        self._act(self.now(), [("settings", "budget", budget)])


class BudgetDroppedWhenTheEffectiveValueIsEqual(Install):
    def change_budget(self, index, minutes):
        if self.value("settings", "budget")[index] != min(max(minutes, 0), 1440):
            super().change_budget(index, minutes)


class BudgetFillsAnUndoSlot(Install):
    def change_budget(self, index, minutes):
        super().change_budget(index, minutes)
        self._slots()["settings", "budget"] = (None, None, None)


PLANTED = [
    (CreateDoesNotClean, test_create_a_task_in_the_todo_view),
    (CreateStripsOnly, test_create_a_task_in_the_todo_view),
    (CreateWritesTheTitleFirst, test_create_a_task_in_the_todo_view),
    (CreateWithoutCreated, test_create_a_task_in_the_todo_view),
    (CreateInTheTodoViewPutsItOnToday, test_create_a_task_in_the_todo_view),
    (CreateWithAShortId, test_create_a_task_in_the_todo_view),
    (CreateWithAnIdFromTheClock, test_create_a_task_in_the_todo_view),
    (CreateInADayStaysOnTheTodoList, test_create_a_task_in_a_part_of_a_day),
    (CreateInAnyPartGoesToAnytime, test_create_a_task_in_a_part_of_a_day),
    (CreateWithAtZero, test_create_a_task_in_a_part_of_a_day),
    (CreateWithAStartTime, test_create_a_task_in_a_part_of_a_day),
    (CreateFillsAnUndoSlot, test_create_a_task_in_a_part_of_a_day),
    (CreateInTwoEdits, test_create_a_task_in_a_part_of_a_day),
    (CreateMakesAnIdForNothing, test_create_with_an_empty_title_does_nothing),
    (CreateWritesAnEmptyTitle, test_create_with_an_empty_title_does_nothing),
    (CreateDoesNotClean, test_create_with_an_empty_title_does_nothing),
    (CreateStripsOnly, test_create_with_an_empty_title_does_nothing),
    (CreateStripsOnly, test_create_cleans_the_title),
    (CreateCutsWithoutCleaningAgain, test_create_cleans_the_title),
    (CreateCutsBeforeCleaning, test_create_cleans_the_title),
    (TitleNotCleaned, test_edit_the_title),
    (TitleCutNotCleanedAgain, test_edit_the_title),
    (EmptyTitleDeletes, test_edit_the_title),
    (EmptyTitleIsWritten, test_edit_the_title),
    (SameValueWrittenAgain, test_edit_the_title),
    (SameValueWrittenAgain, test_edit_icon_and_priority),
    (SameValueWrittenAgain, test_edit_the_length),
    (SameValueWrittenAgain, test_delete_a_task),
    (SameValueWrittenAgain, test_change_a_budget),
    (PriorityFiveLevels, test_edit_icon_and_priority),
    (AnyIconWritten, test_edit_icon_and_priority),
    (IconAlsoWritesPriority, test_edit_icon_and_priority),
    (PriorityTouchesCreated, test_edit_icon_and_priority),
    (LengthNotClamped, test_edit_the_length),
    (LengthClampedAt1439, test_edit_the_length),
    (NegativeLengthIsItsSize, test_edit_the_length),
    (LengthEditClearsKept, test_an_edit_writes_only_its_field),
    (TitleEditOnEveryTask, test_an_edit_writes_only_its_field),
    (IconAlsoWritesPriority, test_an_edit_writes_only_its_field),
    (DeleteEmptiesTheTitle, test_delete_a_task),
    (DeleteAlsoTakesItOffTheDay, test_delete_a_task),
    (DeleteAlsoDeletesTheSteps, test_delete_a_task),
    (DeleteAlsoTicks, test_delete_a_task),
    (DeletedTaskStillCounts, test_delete_a_task),
    (EditsToADeletedTaskAreRefused, test_edits_to_a_deleted_task_are_stored_and_stay_hidden),
    (EditingADeletedTaskBringsItBack, test_edits_to_a_deleted_task_are_stored_and_stay_hidden),
    (BudgetSetsEveryDay, test_change_a_budget),
    (BudgetNotClamped, test_change_a_budget),
    (BudgetClampedToAWorkingDay, test_change_a_budget),
    (BudgetFillsAnUndoSlot, test_change_a_budget),
    (BudgetIndex0IsSunday, test_budget_index_0_is_monday),
    (BudgetFromTheRawValue, test_change_a_budget_that_is_not_allowed_in_the_cache),
    (BudgetDroppedWhenTheEffectiveValueIsEqual,
     test_change_a_budget_that_is_not_allowed_in_the_cache),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 3.2, 3.3, 3.5, 3.9
    with pytest.raises(AssertionError):
        test(planted)
