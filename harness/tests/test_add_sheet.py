"""The add sheet on the reference: SPEC.md 3.12, and its parts of 0.7,
10.2 and 0.1; docs/PLAN.md "Month view and add sheet".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).  They are in
`ADD_PLANTED`, not `PLANTED`: the random comparison's corpus does not
press the add sheet's controls, so its plants are caught here and by the
vectors of the core (api_ui_add), not by layer 3.
"""

import pytest

from harness.reference.add import ADD_LENGTH, ADD_STEP, ADD_TITLE
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import MONDAY, TUESDAY, count, install, last, sid, task, tid


def sheet(a):
    return a.screen()["add"]


def typed(a, field, text):
    a.clock.advance(1)
    a.field_changed(field, text)


def enter(a, field):
    a.clock.advance(1)
    a.field_enter(field)


def save(a, n=0x51, steps=0):
    """Press "Save" with the ids tNN (the task) and sNN+1... (its steps) drawn."""
    a.clock.advance(1)
    for k in range(steps + 1):
        a.rng.force((n + k).to_bytes(8, "big"))
    a.press("add_save")


# ---- 10.2: opening and closing ----------------------------------------------------------

def test_open_on_a_part_and_cancel(new=Install):
    # covers: 3.12, 10.2
    a = install(new)
    a.press("open_add", TUESDAY, 2)
    shown = sheet(a)
    assert shown == {"title": {"content": "", "enabled": True}, "icon": "task", "prio": 0,
                     "day": TUESDAY, "date": "8 December 2026", "part": 2, "start": None,
                     "length": {"content": "", "enabled": True}, "steps": [],
                     "create_step": {"content": "", "enabled": True}, "can_save": False}
    typed(a, ADD_TITLE, "Walk")
    assert sheet(a)["can_save"]
    n = count(a)
    a.press("add_cancel")
    assert sheet(a) is None and count(a) == n
    assert ADD_TITLE not in a.ui.dirty
    # Opened again: a new draft, empty.
    a.press("open_add", None, 0)
    assert sheet(a)["day"] is None and sheet(a)["title"]["content"] == ""


def test_an_open_sheet_stays_as_it_is(new=Install):
    # covers: 10.2
    a = install(new)
    a.press("open_add", MONDAY, 1)
    typed(a, ADD_TITLE, "Walk")
    a.press("open_add", TUESDAY, 3)                    # does nothing
    assert (sheet(a)["day"], sheet(a)["part"], sheet(a)["title"]["content"]) == \
        (MONDAY, 1, "Walk")


def test_what_closes_the_sheet(new=Install):
    # covers: 10.2, 0.7
    a = install(new)
    t = task(a, 1, "Run", MONDAY, 0)
    for close in (("show_next_day",), ("show_view", "todo"), ("set_day_count", 3),
                  ("open_task", t)):
        a.press("show_view", "day")
        a.press("show_today")
        a.press("set_day_count", 1)
        a.press("open_add", MONDAY, 0)
        typed(a, ADD_TITLE, "Walk")
        a.press(*close)
        assert sheet(a) is None and ADD_TITLE not in a.ui.dirty, close
    # Opening the sheet closes the task view.
    a.press("open_task", t)
    a.press("open_add", MONDAY, 0)
    assert a.ui.task is None and sheet(a) is not None
    # Not in Settings.
    a.press("show_view", "settings")
    a.press("open_add", MONDAY, 0)
    assert sheet(a) is None


# ---- 3.12: the draft ------------------------------------------------------------------------

def test_the_draft_controls(new=Install):
    # covers: 3.12, 3.7
    a = install(new)
    a.press("open_add", MONDAY, 0)
    a.press("add_set_icon", "book")
    a.press("add_set_priority", 2)
    a.press("add_set_start", 570)                       # 09:30: the morning
    assert (sheet(a)["icon"], sheet(a)["prio"], sheet(a)["part"], sheet(a)["start"]) == \
        ("book", 2, 1, 570)
    a.press("add_put_on_day", TUESDAY, 1)               # the same part: the start stays
    assert (sheet(a)["day"], sheet(a)["start"]) == (TUESDAY, 570)
    a.press("add_put_on_day", TUESDAY, 3)               # another part: no start
    assert (sheet(a)["part"], sheet(a)["start"]) == (3, None)
    a.press("add_set_start", 1300)
    a.press("add_clear_start")
    assert (sheet(a)["part"], sheet(a)["start"]) == (3, None)
    a.press("add_put_on_todo")
    assert (sheet(a)["day"], sheet(a)["date"], sheet(a)["part"]) == (None, None, None)
    # On the To-do list there is no start-time control.
    a.press("add_set_start", 600)
    assert sheet(a)["start"] is None


def test_draft_steps(new=Install):
    # covers: 3.12, 0.7, 0.1
    a = install(new)
    a.press("open_add", MONDAY, 0)
    typed(a, ADD_STEP, "  outline ")
    enter(a, ADD_STEP)
    typed(a, ADD_STEP, "draft")
    enter(a, ADD_STEP)
    typed(a, ADD_STEP, "   ")
    enter(a, ADD_STEP)                                  # empty: nothing
    assert sheet(a)["steps"] == [{"key": 1, "title": "outline"}, {"key": 2, "title": "draft"}]
    assert sheet(a)["create_step"]["content"] == ""
    a.press("add_delete_step", 1)
    a.press("add_delete_step", 1)                       # 0.1: the same step only
    typed(a, ADD_STEP, "send")
    enter(a, ADD_STEP)
    assert sheet(a)["steps"] == [{"key": 2, "title": "draft"}, {"key": 3, "title": "send"}]
    # At most 100.
    for k in range(98):
        typed(a, ADD_STEP, "s%d" % k)
        enter(a, ADD_STEP)
    typed(a, ADD_STEP, "one more")
    enter(a, ADD_STEP)
    assert len(sheet(a)["steps"]) == 100 and sheet(a)["steps"][-1]["title"] == "s97"


def test_save_writes_one_edit(new=Install):
    # covers: 3.12, 1.12, 3.1
    a = install(new)
    a.press("open_add", TUESDAY, 1)
    typed(a, ADD_TITLE, "  Plan the   trip ")
    typed(a, ADD_LENGTH, "45m")                         # a number field: "45"
    a.press("add_set_icon", "home")
    a.press("add_set_priority", 3)
    a.press("add_set_start", 600)
    typed(a, ADD_STEP, "book")
    enter(a, ADD_STEP)
    typed(a, ADD_STEP, "pack")
    enter(a, ADD_STEP)
    n = count(a)
    save(a, 0x51, 2)
    now = a.now()
    assert count(a) == n + 1
    t, s1, s2 = tid(0x51), sid(0x52), sid(0x53)
    assert last(a) == [(t, "created", now), (t, "title", "Plan the   trip"), (t, "icon", "home"),
                       (t, "prio", 3), (t, "len", 45),
                       (t, "place", {"day": TUESDAY, "part": 1, "start": 600, "at": now}),
                       (s1, "task", t), (s1, "title", "book"), (s1, "pos", 1),
                       (s2, "task", t), (s2, "title", "pack"), (s2, "pos", 2)]
    assert sheet(a) is None and not a.ui.dirty
    # No Undo (U3): no "Changed from" line for the length.
    assert not a.undo_offered(t, "len") and not a.undo_offered(t, "place")


def test_save_on_the_to_do_list_drops_the_defaults(new=Install):
    # covers: 3.12, 1.12
    a = install(new)
    a.press("open_add", None, 0)
    typed(a, ADD_TITLE, "Call")
    typed(a, ADD_LENGTH, "99999")                       # four digits: 9999, then 1440
    save(a, 0x60)
    now = a.now()
    t = tid(0x60)
    assert last(a) == [(t, "created", now), (t, "title", "Call"), (t, "len", 1440)]
    assert a.value(t, "place") is None


def test_save_with_an_empty_title_does_nothing(new=Install):
    # covers: 3.12
    a = install(new)
    a.press("open_add", MONDAY, 0)
    typed(a, ADD_TITLE, "   ")
    n = count(a)
    save(a)
    enter(a, ADD_TITLE)
    assert count(a) == n and sheet(a) is not None and not sheet(a)["can_save"]


def test_enter_in_the_title_is_save(new=Install):
    # covers: 0.7, 3.12
    a = install(new)
    a.press("open_add", MONDAY, 2)
    typed(a, ADD_TITLE, "Walk")
    a.clock.advance(1)
    a.rng.force((0x70).to_bytes(8, "big"))
    a.field_enter(ADD_TITLE)
    assert sheet(a) is None and a.value(tid(0x70), "title") == "Walk"
    assert a.value(tid(0x70), "place")["part"] == 2
    # Enter in the length input does nothing.
    a.press("open_add", MONDAY, 2)
    typed(a, ADD_TITLE, "Walk")
    typed(a, ADD_LENGTH, "5")
    n = count(a)
    enter(a, ADD_LENGTH)
    assert count(a) == n and sheet(a)["length"]["content"] == "5"


def test_the_inputs_are_not_committed_by_other_actions(new=Install):
    # covers: 0.7
    a = install(new)
    a.press("open_add", MONDAY, 0)
    typed(a, ADD_TITLE, "Walk")
    typed(a, ADD_STEP, "shoes")
    n = count(a)
    a.press("add_set_icon", "run")
    a.press("add_put_on_day", TUESDAY, 0)
    assert count(a) == n and sheet(a) is not None
    assert (sheet(a)["title"]["content"], sheet(a)["create_step"]["content"]) == ("Walk", "shoes")


def test_save_in_folder_unavailable_mode(new=App):
    # covers: 3.12, 1.10
    a = install(new)
    a.press("open_add", MONDAY, 0)
    typed(a, ADD_TITLE, "Walk")
    a.disk.folders[a.folder_path].available = False
    a.read_pass()
    assert a.unavailable
    shown = sheet(a)
    assert shown is not None and not shown["can_save"]
    assert not shown["title"]["enabled"] and shown["title"]["content"] == ""
    n = len(a.edits)
    save(a)
    assert sheet(a) is not None and len(a.edits) == n


def test_on_the_app():
    for each in (test_open_on_a_part_and_cancel, test_an_open_sheet_stays_as_it_is,
                 test_what_closes_the_sheet, test_the_draft_controls, test_draft_steps,
                 test_save_writes_one_edit, test_save_on_the_to_do_list_drops_the_defaults,
                 test_save_with_an_empty_title_does_nothing, test_enter_in_the_title_is_save,
                 test_the_inputs_are_not_committed_by_other_actions):
        each(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class SaveKeepsTheSheetOpen(Install):
    """3.12: "the add sheet closes"."""
    def _close_add(self):
        if self.ui.add is not None and self.last_outcome == "written" \
                and getattr(self, "_saving", False):
            return
        super()._close_add()

    def add_save(self):
        self._saving = True
        try:
            return super().add_save()
        finally:
            self._saving = False


class StepsWithoutPos(Install):
    """3.12: "`pos` = 1, 2, 3, ..."."""
    def _act(self, now, writes, creating=False, fill_slots=True):
        writes = [w for w in writes if w[1] != "pos"]
        return super()._act(now, writes, creating, fill_slots)


class LengthNotCapped(Install):
    """3.12: "above 1440 becomes 1440"."""
    def _act(self, now, writes, creating=False, fill_slots=True):
        writes = [(i, f, 9999 if f == "len" and v == 1440 else v) for i, f, v in writes]
        return super()._act(now, writes, creating, fill_slots)


class SaveFillsUndo(Install):
    """3.12: "no Undo".  (Not `creating`: a create's `len` write fills no
    slot and its `place` write empties one (7.1, 3.2), so the plant fills
    them as an edit of an existing task would.)"""
    def _act(self, now, writes, creating=False, fill_slots=True):
        return super()._act(now, writes, False, True)


class StartKeptOnAnotherPart(Install):
    """3.12: the start time "stays only if ... `partOf(start)` is that part"."""
    def add_put_on_day(self, day, part):
        start = self.ui.add["start"]
        super().add_put_on_day(day, part)
        self.ui.add["start"] = start


class OpenReplacesTheDraft(Install):
    """10.2: "an 'Add task' control does nothing"."""
    def _open_add(self, day, part):
        self._close_add()
        super()._open_add(day, part)


class InputsCommittedBeforeOtherActions(Install):
    """0.7: they "are not inputs that edit an existing value"."""
    def _commit_before(self, field=None):
        for dirty in list(self.ui.dirty):
            if dirty[0] == "add_title" and dirty != field:
                self._commit(dirty)
        return super()._commit_before(field)


class EmptyStepsAdded(Install):
    """3.12: "if empty ... do nothing"."""
    def _add_step(self, content):
        draft = self.ui.add
        if content.strip() == "":
            draft["steps"].append((draft["next_key"], ""))
            draft["next_key"] += 1
            return True
        return super()._add_step(content)


class KeysReused(Install):
    """3.12: a key is "never reused while the sheet is open"."""
    def add_delete_step(self, key):
        super().add_delete_step(key)
        self.ui.add["next_key"] = len(self.ui.add["steps"]) + 1


ADD_PLANTED = [
    (SaveKeepsTheSheetOpen, test_save_writes_one_edit),
    (StepsWithoutPos, test_save_writes_one_edit),
    (LengthNotCapped, test_save_on_the_to_do_list_drops_the_defaults),
    (SaveFillsUndo, test_save_writes_one_edit),
    (StartKeptOnAnotherPart, test_the_draft_controls),
    (OpenReplacesTheDraft, test_an_open_sheet_stays_as_it_is),
    (InputsCommittedBeforeOtherActions, test_the_inputs_are_not_committed_by_other_actions),
    (EmptyStepsAdded, test_draft_steps),
    (KeysReused, test_draft_steps),
]


@pytest.mark.parametrize(
    "planted, test", ADD_PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in ADD_PLANTED])
def test_planted_bugs_are_caught(planted, test):
    with pytest.raises(AssertionError):
        test(planted)
