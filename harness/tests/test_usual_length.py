"""The usual length on the reference: a new task takes the `U` of its key
(SPEC.md 3.2, 3.11, 8.2), and the note of a task with no length (8.4,
8.5); docs/PLAN.md "Glance, next task, usual length (edge batch)".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference.fields import create_task
from harness.reference.install import Install
from harness.reference.storage import App
from harness.reference.usually import AMBER, GREY
from harness.tests.lists_kit import MONDAY, count, install, last, later, raw, step, task, tid
from harness.tests.screen_kit import M, bare, sample


def usual(colour, n="30 min"):
    return {"text": "usually " + n, "colour": colour, "tappable": True}


def three(a, title="report", minutes=(30, 31, 29)):
    """Three done tasks with the key of `title` that took these minutes."""
    for n, m in enumerate(minutes):
        sample(a, 100 + n, title, m)


# ---- 3.2: a new task with the U of its key ----------------------------------------------

def test_create_writes_the_usual_length(new=Install):
    # covers: 3.2, 8.2, 8.3, 1.12
    a = install(new)
    # No U: no length is written (two samples only).
    three(a, minutes=(30, 31))
    t = task(a, 1, "Report", MONDAY, 1)
    assert [w[1] for w in last(a)] == ["created", "title", "place"]
    assert a.value(t, "len") == 0
    # With U, in the same edit, after `place` (and `prio`).
    sample(a, 102, "report", 29)
    a.clock.advance(1)
    a.rng.force((2).to_bytes(8, "big"))
    a.create_task("  REPORT ", prio=2)
    assert last(a) == [(tid(2), "created", a.now()), (tid(2), "title", "REPORT"),
                       (tid(2), "prio", 2), (tid(2), "len", 30)]
    # The key, not the title: white space and case do not count; another
    # key has no U.
    u = task(a, 3, "report", MONDAY, 0)
    assert a.value(u, "len") == 30
    v = task(a, 4, "Reports", MONDAY, 0)
    assert a.value(v, "len") == 0
    # U as computed before the edit: the new task is not one of its samples
    # (it is not done), and an existing task keeps its length.
    assert a.value(t, "len") == 0
    # Through the input of a part, as the user creates it (0.7).
    a.clock.advance(1)
    a.rng.force((5).to_bytes(8, "big"))
    a.field_changed(create_task(2), "Report")
    a.field_enter(create_task(2))
    assert a.value(tid(5), "len") == 30 and a.value(tid(5), "place")["part"] == 2


def test_the_usual_length_fills_no_undo_slot(new=Install):
    # covers: 3.2, 7.1, 7.5
    a = install(new)
    three(a)
    t = task(a, 1, "Report", MONDAY, 1)
    assert a.value(t, "len") == 30
    assert not a.undo_offered(t, "len") and a.len_undo_line(t) is None
    shown = [c for c in a.screen()["day"]["parts"][1]["cards"] if c["task"] == t][0]
    assert shown["len_undo"] is None and shown["texts"][0]["text"] == "30 min"
    # A later change of the length fills it, from U.
    later(a, a.set_length, t, 45)
    assert a.undo_offered(t, "len")
    later(a, a.undo, t, "len")
    assert a.value(t, "len") == 30


def test_add_a_suggestion_with_the_usual_length(new=Install):
    # covers: 3.11, 4.5, 8.2
    from harness.tests.test_suggest import FRIDAY, back
    a = install(new, FRIDAY)
    # Three timed runs of it on a day in the past: not taken (4.5), made
    # before the task whose next step it is; its U is 20.
    for n, m in enumerate((20, 18, 22)):
        r = task(a, 50 + n, "run the frame tests", back(FRIDAY, 2), 1)
        later(a, a.start_timer, r)
        a.clock.advance(m * M)
        later(a, a.tick, r)
    assert a.key_usually("run the frame tests") == 20
    x = task(a, 1, "Frames", FRIDAY, 2)
    s1 = step(a, 2, x, "outline")
    step(a, 3, x, "Run the frame tests")
    later(a, a.tick_step, s1)
    # The suggestion's own length is 0 (4.5, a next step).
    assert [(s["title"], s["len"]) for s in a.shown_suggestions()] == [("Run the frame tests", 0)]
    a.clock.advance(1)
    a.rng.force((40).to_bytes(8, "big"))
    a.press("add_suggestion", "Run the frame tests", "Next step of Frames")
    assert a.value(tid(40), "len") == 20
    assert [w[1] for w in last(a)] == ["created", "title", "len"]
    assert a.screen()["deleted"] is None and not a.undo_offered(tid(40), "len")


def test_a_suggestion_without_usual_keeps_its_length(new=Install):
    # covers: 3.11, 4.5
    from harness.tests.test_suggest import FRIDAY, back
    a = install(new, FRIDAY)
    for d in (1, 2, 3, 4):
        t = task(a, 10 + d, "Walk", back(FRIDAY, d), 2)
        later(a, a.set_length, t, 25)
        later(a, a.tick, t)
    assert [s["title"] for s in a.shown_suggestions()] == ["Walk"]
    a.clock.advance(1)
    a.rng.force((40).to_bytes(8, "big"))
    a.press("add_suggestion", "Walk", "Usual in the afternoon")
    assert a.value(tid(40), "len") == 25


# ---- 8.4, 8.5: the note of a task with no length ----------------------------------------

def test_the_note_of_a_task_with_no_length(new=Install):
    # covers: 8.4, 10.7
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    # No U, no length: no note (not "guess").
    assert a.note(t) is None and a.card_texts(t) == []
    three(a)
    assert a.value(t, "len") == 0 and a.usually(t) == 30
    assert a.note(t) == usual(AMBER) and a.card_texts(t) == [usual(AMBER)]
    raw(a, t, "kept", 30)
    assert a.note(t) == usual(GREY)
    # U 5 is less than 10 from 0: no note.
    b = install(new)
    three(b, "tea", (4, 5, 6))
    u = task(b, 1, "Tea", MONDAY, 1)
    later(b, b.set_length, u, 0)
    assert b.usually(u) == 5 and b.note(u) is None and b.card_texts(u) == []
    # A done task has none.
    later(a, a.tick, t)
    assert a.note(t) is None


def test_keep_no_length(new=Install):
    # covers: 8.5, 8.6
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    three(a)
    later(a, a.press, "open_note", t)
    assert bare(a.screen()["note"]) == {"task": t, "use": "Use 30 min",
                                        "keep": "Keep no length", "minutes": 30}
    later(a, a.set_length, t, 90)
    assert a.screen()["note"]["keep"] == "Keep 1 h 30"
    later(a, a.set_length, t, 0)
    # "Keep" writes kept = N, as with a length; the note turns grey.
    n = count(a)
    later(a, a.press, "keep_length", t)
    assert last(a) == [(t, "kept", 30)] and count(a) == n + 1
    assert a.note(t) == usual(GREY) and a.screen()["note"] is None
    later(a, a.press, "open_note", t)
    later(a, a.press, "use_usual", t, 30)
    assert last(a) == [(t, "len", 30)] and a.note(t) is None


TESTS = [test_create_writes_the_usual_length, test_the_usual_length_fills_no_undo_slot,
         test_add_a_suggestion_with_the_usual_length,
         test_a_suggestion_without_usual_keeps_its_length,
         test_the_note_of_a_task_with_no_length, test_keep_no_length]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 3.2, 3.11, 8.4, 8.5
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class CreateWithoutTheUsualLength(Install):
    def key_usually(self, key, task=None):
        return None if task is None else super().key_usually(key, task)


class UsualLengthFillsASlot(Install):
    def _act(self, now, writes, creating=False, fill_slots=True):
        outcome = super()._act(now, writes, creating, fill_slots)
        if creating and fill_slots and outcome == "written":
            for item, field, value in writes:
                if field == "len":
                    self._slots()[item, "len"] = (0, value, self.entry(item, "len"))
        return outcome


class UsualLengthInItsOwnEdit(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        def no_usual(key, task=None):
            return None
        self.key_usually, usual = no_usual, self.key_usually
        try:
            task = super().create_task(text, day, part, prio)
        finally:
            del self.key_usually
        from harness.reference.items import clean_title, entered_text
        from harness.reference.usually import title_key
        u = usual(title_key(clean_title(entered_text(text))))
        if task is not None and u is not None:
            self.set_length(task, u)
        return task


class SuggestionKeepsItsOwnLength(Install):
    def add_suggestion(self, title, reason):
        real = self.key_usually
        self.key_usually = lambda key, task=None: None
        try:
            return super().add_suggestion(title, reason)
        finally:
            self.key_usually = real


class SuggestionWithoutALength(Install):
    def add_suggestion(self, title, reason):
        real = self.key_usually
        self.key_usually = lambda key, task=None: real(key, task) or 0
        try:
            return super().add_suggestion(title, reason)
        finally:
            self.key_usually = real


class NoNoteWithoutALength(Install):
    def note(self, task):
        return None if self.value(task, "len") == 0 else super().note(task)


class GuessWithoutALength(Install):
    def note(self, task):
        note = super().note(task)
        if note is None and self.visible(task) and self.value(task, "done") is None \
                and self.usually(task) is None:
            return {"text": "guess", "colour": GREY, "tappable": False}
        return note


class KeepZeroMinutes(Install):
    def _note(self):
        note = super()._note()
        note["keep"] = "Keep 0 min" if note["keep"] == "Keep no length" else note["keep"]
        return note


PLANTED = [
    (CreateWithoutTheUsualLength, test_create_writes_the_usual_length),
    (UsualLengthFillsASlot, test_the_usual_length_fills_no_undo_slot),
    (UsualLengthInItsOwnEdit, test_create_writes_the_usual_length),
    (SuggestionKeepsItsOwnLength, test_add_a_suggestion_with_the_usual_length),
    (SuggestionWithoutALength, test_a_suggestion_without_usual_keeps_its_length),
    (NoNoteWithoutALength, test_the_note_of_a_task_with_no_length),
    (GuessWithoutALength, test_the_note_of_a_task_with_no_length),
    (KeepZeroMinutes, test_keep_no_length),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 3.2, 3.11, 7.1, 8.4, 8.5
    with pytest.raises(AssertionError):
        test(planted)
