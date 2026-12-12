"""Fields on the reference: SPEC.md 0.7, with the field of 6.5 and what
1.10 says about fields.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference.fields import (
    CREATE_STEP, EXISTING, LENGTH, MINUTES_SPENT, TITLE, budget, create_task,
    number_content, number_value, step_title)
from harness.reference.fields import NUMBER as NUMBER_FIELDS
from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import write_line
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, TUESDAY, WEDNESDAY, count, install, last, later, log, raw, sid, step,
    task, tid)
from harness.tests.screen_kit import M, fall_behind, sample, stop_edits
from harness.tests.storage_kit import ID, OTHER, valid_lines


def field(content, enabled=True):
    return {"content": content, "enabled": enabled}


def opened(new, length=30):
    """An install with the task view open on a task of Monday morning."""
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    if length:
        later(a, a.set_length, t, length)
    later(a, a.press, "open_task", t)
    assert a.screen()["task"]["card"]["task"] == t
    return a, t


def edits(a, n):
    """The newest `n` edits of the own log as (stamp, writes)."""
    return [(e.stamp, [(w.item, w.field, w.value) for w in e.writes])
            for e in valid_lines(log(a))[-n:]]


def dirty_existing(a):
    return [f for f in a.ui.dirty if f[0] in EXISTING]


def folder(a):
    return a.disk.folders[a.folder_path]


# ---- number fields and text fields -----------------------------------------

def test_number_field(new=Install):
    # covers: 0.7
    assert [number_content(c) for c in ("12a 3\n45", "٣۳4", "", "00012", "-5",
                                        "1.5e3", "99999", "abc", "１２")] == \
        ["1234", "4", "", "0001", "5", "153", "9999", "", ""]
    assert number_value("") is None and number_value("0007") == 7
    a, t = opened(new, 90)
    later(a, a.press, "show_view", "settings")
    # A field that edits an existing number of minutes shows it in plain
    # decimal digits.
    assert a.screen()["settings"]["budgets"] == [field("480")] * 7
    for typed, held in (("4801", "4801"), ("12a 3\n45", "1234"), ("x", ""),
                        ("00012", "0001"), ("7٣", "7")):
        a.field_changed(budget(2), typed)
        assert a.screen()["settings"]["budgets"][2] == field(held), typed
        assert a.field_content(budget(2)) == held
    assert count(a) == 2                        # typing makes no edit
    # Its value is that decimal number.
    a.field_changed(budget(2), "0075")
    later(a, a.field_enter, budget(2))
    assert last(a) == [("settings", "budget", [480, 480, 75, 480, 480, 480, 480])]
    assert a.screen()["settings"]["budgets"][2] == field("75")
    # An empty field has no value: the action does nothing.
    before = count(a)
    a.field_changed(budget(2), "minutes")
    assert a.field_content(budget(2)) == "" and a.field_dirty(budget(2))
    later(a, a.field_enter, budget(2))
    assert count(a) == before and not a.field_dirty(budget(2))
    assert a.screen()["settings"]["budgets"][2] == field("75")
    # Four digits can be more than a budget or a length holds (3.9, 3.3).
    a.field_changed(budget(6), "9999")
    later(a, a.field_enter, budget(6))
    assert a.value("settings", "budget") == [480, 480, 75, 480, 480, 480, 1440]
    assert a.screen()["settings"]["budgets"][6] == field("1440")
    # The length of the task view.
    later(a, a.press, "show_view", "day")
    later(a, a.press, "open_task", t)
    assert a.screen()["task"]["length"] == field("90")
    a.field_changed(LENGTH, "1 h 30")
    assert a.screen()["task"]["length"] == field("130")
    later(a, a.field_enter, LENGTH)
    assert last(a) == [(t, "len", 130)] and a.screen()["task"]["length"] == field("130")
    a.field_changed(LENGTH, "2000")
    later(a, a.field_enter, LENGTH)
    assert last(a) == [(t, "len", 1440)] and a.screen()["task"]["length"] == field("1440")
    a.field_changed(LENGTH, "000")
    later(a, a.field_enter, LENGTH)
    assert last(a) == [(t, "len", 0)]
    # 0.7: "a length of 0 shows '0'".
    assert a.screen()["task"]["length"] == field("0")


def test_text_field(new=Install):
    # covers: 0.7, 0.3
    a, t = opened(new)
    assert a.screen()["task"]["title"] == field("Report")
    # Text that enters the app: an unpaired surrogate is dropped, control
    # characters become spaces.  Nothing else is done while it is typed.
    a.field_changed(TITLE, "  Annual\treport\ud800 2026\x7f\u0085 \n")
    assert a.screen()["task"]["title"] == field("  Annual report 2026    ")
    assert count(a) == 2                        # typing makes no edit
    later(a, a.field_enter, TITLE)
    assert last(a) == [(t, "title", "Annual report 2026")]      # cleaned (3.1)
    assert a.screen()["task"]["title"] == field("Annual report 2026")
    # Digits are nothing special in a text field.
    a.field_changed(TITLE, "12345 x")
    assert a.field_content(TITLE) == "12345 x"
    # An empty title does nothing; the field shows the value again.
    a.field_changed(TITLE, " 　 ")
    before = count(a)
    later(a, a.field_enter, TITLE)
    assert count(a) == before and a.screen()["task"]["title"] == field("Annual report 2026")
    # A character past U+FFFF as UTF-16 (and JNI) carry it, a high and a
    # low surrogate, is that character; the other order is two unpaired.
    a.field_changed(TITLE, "Pair \ud83d\ude00 \ude00\ud83d\ud83d")
    assert a.screen()["task"]["title"] == field("Pair \U0001f600 ")
    later(a, a.field_enter, TITLE)
    assert last(a) == [(t, "title", "Pair \U0001f600")]


def test_what_is_input(new=Install):
    # covers: 0.7, 0.3, 0.1
    a, t = opened(new)
    a.field_changed(TITLE, "Renamed")
    # Input in a number field whose characters are all dropped is input:
    # it commits the dirty title first, though its own content stays.
    before = count(a)
    later(a, a.field_changed, LENGTH, "30 min")
    assert count(a) == before + 1 and last(a) == [(t, "title", "Renamed")]
    assert a.field_content(LENGTH) == "30" and not a.field_dirty(LENGTH)
    # What gives the same text is not input and not a user action: the
    # dirty field stays dirty.  0.3 cleans the whole text first.
    a.field_changed(TITLE, "Re\tnamed again")
    assert a.field_content(TITLE) == "Re named again"
    later(a, a.field_changed, create_task(1), "a\tb")       # input in another field
    assert count(a) == before + 2 and last(a) == [(t, "title", "Re named again")]
    a.field_changed(TITLE, "Third")
    for f, same in ((LENGTH, "30"), (create_task(1), "a b"), (create_task(1), "a\tb"),
                    (create_task(1), "a\x85b"), (CREATE_STEP, ""), (TITLE, "Third")):
        later(a, a.field_changed, f, same)
        assert count(a) == before + 2, same
        assert a.ui.dirty == {create_task(1): "a b", TITLE: "Third"}, same
    # Enter is a user action, also where it makes nothing.
    later(a, a.field_enter, CREATE_STEP)
    assert count(a) == before + 3 and last(a) == [(t, "title", "Third")]

    # Input that had to wait (0.1) is input by the test as made when the
    # user made it: against the text the field had then.
    a.field_changed(LENGTH, "45")
    raw(a, t, "title", "Theirs")
    before = count(a)
    later(a, a.field_changed, ("title", t), "Third", "Third")
    assert count(a) == before and a.ui.dirty == {LENGTH: "45", create_task(1): "a b"}
    later(a, a.field_changed, ("title", t), "Theirs", "Third")
    assert count(a) == before + 1 and last(a) == [(t, "len", 45)]
    # 0.7: it "makes the field dirty when that content differs from the
    # text the field showed when the user made it", though the field
    # shows that content now.
    assert a.ui.dirty == {create_task(1): "a b", TITLE: "Theirs"}
    later(a, a.field_enter, TITLE)              # the commit drops the write (1.12 step 1)
    assert count(a) == before + 1 and a.ui.dirty == {create_task(1): "a b"}
    # Dirty, it keeps what the user typed when the value changes again.
    a.field_changed(LENGTH, "45")
    later(a, a.field_enter, LENGTH)
    raw(a, t, "len", 30)
    before = count(a)
    later(a, a.field_changed, ("length", t), "30", "45")
    assert a.ui.dirty == {create_task(1): "a b", LENGTH: "30"} and count(a) == before
    raw(a, t, "len", 50)
    assert a.field_content(LENGTH) == "30"
    later(a, a.field_enter, LENGTH)
    assert a.value(t, "len") == 30 and last(a) == [(t, "len", 30)]
    # Input in the task view of another task than the one open now: the
    # commit first, then it is not carried out (the field is not shown).
    u = task(a, 2, "Other", MONDAY, 1)
    later(a, a.press, "open_task", u)
    a.field_changed(LENGTH, "50")
    before = count(a)
    later(a, a.field_changed, ("title", t), "Not for this one", "Theirs")
    later(a, a.field_enter, ("title", t))
    assert count(a) == before + 1 and last(a) == [(u, "len", 50)]
    assert a.ui.dirty == {create_task(1): "a b"} and a.value(u, "title") == "Other"
    later(a, a.field_changed, ("title", u), "For this one", "Other")
    later(a, a.field_enter, ("title", u))
    assert a.value(u, "title") == "For this one"


# ---- dirty ------------------------------------------------------------------

def test_dirty(new=Install):
    # covers: 0.7
    a, t = opened(new)
    s = step(a, 1, t, "first")
    # Not dirty: the field shows the value as it is at every refresh.
    raw(a, t, "title", "Renamed elsewhere")
    raw(a, t, "len", 45)
    raw(a, s, "title", "renamed too")
    shown = a.screen()["task"]
    assert (shown["title"], shown["length"]) == (field("Renamed elsewhere"), field("45"))
    assert shown["steps"] == [{"step": s, "title": field("renamed too"), "ticked": False,
                               "icon": "task"}]
    assert shown["create_step"] == field("")
    # Input that leaves the content as it was does not make it dirty.
    a.field_changed(LENGTH, "45 min")
    a.field_changed(TITLE, "Renamed elsewhere")
    a.field_changed(CREATE_STEP, "")
    assert a.ui.dirty == {}
    raw(a, t, "len", 50)
    assert a.screen()["task"]["length"] == field("50")
    # Dirty from the moment the user changes the content: it keeps its
    # content, whatever a read pass brings.
    a.field_changed(step_title(s), "my step")
    assert a.field_dirty(step_title(s)) and not a.field_dirty(TITLE)
    raw(a, s, "title", "theirs")
    raw(a, t, "title", "Theirs")
    shown = a.screen()["task"]
    assert shown["steps"][0]["title"] == field("my step") and shown["title"] == field("Theirs")
    assert a.value(s, "title") == "theirs"
    # It stays dirty when the user puts the old content back: Enter then
    # commits it (1.12 step 1 drops the write).
    a.field_changed(step_title(s), "theirs")
    assert a.field_dirty(step_title(s))
    raw(a, s, "title", "theirs again")
    assert a.screen()["task"]["steps"][0]["title"] == field("theirs")
    before = count(a)
    later(a, a.field_enter, step_title(s))
    assert last(a) == [(s, "title", "theirs")] and count(a) == before + 1
    assert not a.field_dirty(step_title(s))
    raw(a, s, "title", "theirs at last")
    assert a.screen()["task"]["steps"][0]["title"] == field("theirs at last")


def test_enter_commits(new=Install):
    # covers: 0.7, 3.2, 3.3, 3.8, 3.9
    a, t = opened(new)
    s = step(a, 1, t, "first")
    before = count(a)
    # Enter in a field that is not dirty does nothing.
    for f in (TITLE, LENGTH, CREATE_STEP, step_title(s), create_task(0)):
        later(a, a.field_enter, f)
    assert count(a) == before
    # Each field makes its action, once, with its content.
    a.field_changed(TITLE, " New title ")
    later(a, a.field_enter, TITLE)
    assert edits(a, 1) == [((a.now(), 0, ID), [(t, "title", "New title")])]
    later(a, a.field_enter, TITLE)
    a.field_changed(LENGTH, "75")
    later(a, a.field_enter, LENGTH)
    assert edits(a, 1) == [((a.now(), 0, ID), [(t, "len", 75)])]
    assert a.len_undo_line(t) == "Changed from 30 min · Undo"       # 7.1
    a.field_changed(step_title(s), "first, renamed")
    later(a, a.field_enter, step_title(s))
    assert edits(a, 1) == [((a.now(), 0, ID), [(s, "title", "first, renamed")])]
    a.field_changed(CREATE_STEP, " second ")
    a.rng.force((2).to_bytes(8, "big"))
    later(a, a.field_enter, CREATE_STEP)
    assert edits(a, 1) == [((a.now(), 0, ID), [(sid(2), "task", t), (sid(2), "title", "second"),
                                               (sid(2), "pos", 2)])]
    assert count(a) == before + 4 and a.ui.dirty == {}
    shown = a.screen()["task"]
    assert shown["create_step"] == field("") and shown["title"] == field("New title")
    assert [x["title"] for x in shown["steps"]] == [field("first, renamed"), field("second")]
    later(a, a.field_enter, CREATE_STEP)        # empty again: nothing
    a.field_changed(CREATE_STEP, "  ")          # white space only: nothing
    later(a, a.field_enter, CREATE_STEP)
    assert count(a) == before + 4 and a.screen()["task"]["create_step"] == field("")
    # A budget.
    later(a, a.press, "show_view", "settings")
    a.field_changed(budget(0), "60")
    later(a, a.field_enter, budget(0))
    assert last(a) == [("settings", "budget", [60, 480, 480, 480, 480, 480, 480])]
    assert count(a) == before + 5 and a.ui.dirty == {}


# ---- the commit before any other user action --------------------------------

OTHER_ACTIONS = ("tick", "start_timer", "create input", "Enter elsewhere", "type elsewhere",
                 "another day", "another view", "close", "does nothing", "open the same")


def test_commit_before_any_other_action(new=Install):
    # covers: 0.7, 10.2
    for other in OTHER_ACTIONS:
        a, t = opened(new)
        a.field_changed(create_task(2), "left alone")
        a.field_changed(TITLE, "New title")
        a.clock.advance(1)
        now, before = a.now(), count(a)
        a.rng.force((7).to_bytes(8, "big"))
        if other == "tick":
            a.press("tick", t)
            second = [(t, "done", now)]
        elif other == "start_timer":
            a.press("start_timer", t)
            second = [("r" + ID, "run", {"task": t, "start": now})]
        elif other == "create input":
            a.field_enter(create_task(2))
            second = [(tid(7), "created", now), (tid(7), "title", "left alone"),
                      (tid(7), "place", {"day": MONDAY, "part": 2, "start": None, "at": now})]
        elif other == "Enter elsewhere":
            a.field_enter(LENGTH)
            second = None
        elif other == "type elsewhere":
            a.field_changed(LENGTH, "55")
            second = None
            assert a.field_content(LENGTH) == "55"
        elif other == "another day":
            a.press("show_next_day")
            second = None
            assert a.screen()["day"]["day"] == TUESDAY and a.screen()["task"] is None
        elif other == "another view":
            a.press("show_view", "todo")
            second = None
            assert a.screen()["view"] == "todo" and a.screen()["task"] is None
        elif other == "close":
            a.press("close_task")
            second = None
            assert a.screen()["task"] is None
        elif other == "does nothing":
            a.press("show_view", "day")         # the view already shown
            second = None
            assert a.screen()["task"] is not None
        else:
            a.press("open_task", t)             # its task view is open
            second = None
        # The commit is an action of its own, with its own edit; then the
        # other action.
        made = [((now, 0, ID), [(t, "title", "New title")])]
        if second is not None:
            made.append(((now, 1, ID), second))
        assert edits(a, len(made)) == made and count(a) == before + len(made), other
        assert not a.field_dirty(TITLE) and a.value(t, "title") == "New title", other
        # A dirty create input is left alone by other user actions.
        if other != "create input":
            assert a.ui.dirty.get(create_task(2)) == "left alone", other

    # Changing the field itself, or Enter in it, is not another action.
    a, t = opened(new)
    before = count(a)
    a.field_changed(TITLE, "N")
    a.field_changed(TITLE, "Ne")
    assert count(a) == before and a.field_content(TITLE) == "Ne"
    later(a, a.field_enter, TITLE)
    assert count(a) == before + 1
    # So at most one field that edits an existing value is dirty.
    s = step(a, 1, t, "first")
    before = count(a)
    for f, typed in ((TITLE, "A"), (LENGTH, "1"), (step_title(s), "B"), (TITLE, "C"),
                     (CREATE_STEP, "new step"), (LENGTH, "2")):
        later(a, a.field_changed, f, typed)
        assert dirty_existing(a) == [f] or f == CREATE_STEP
    assert count(a) == before + 4
    assert a.ui.dirty == {CREATE_STEP: "new step", LENGTH: "2"}
    # A budget is committed before the user leaves Settings.
    later(a, a.press, "show_view", "settings")
    a.field_changed(budget(1), "100")
    later(a, a.press, "show_view", "todo")
    assert a.value("settings", "budget")[1] == 100 and a.screen()["view"] == "todo"


def test_a_commit_that_stops_keeps_the_field_and_cancels_the_action(new=Install):
    # covers: 0.7, 1.12
    for other in ("close", "another view", "another day", "type elsewhere",
                  "Enter elsewhere", "Enter"):
        a, t = opened(new)
        a.field_changed(create_task(0), "new task")
        a.field_changed(TITLE, "New title")
        stop_edits(a)                           # 1.12 stops at step 3
        before = count(a)
        if other == "close":
            later(a, a.press, "close_task")
        elif other == "another view":
            later(a, a.press, "show_view", "settings")
        elif other == "another day":
            later(a, a.press, "show_today")
            later(a, a.press, "show_previous_day")
        elif other == "type elsewhere":
            later(a, a.field_changed, create_task(0), "new task, longer")
            later(a, a.field_changed, LENGTH, "99")
        elif other == "Enter elsewhere":
            later(a, a.field_enter, create_task(0))
        else:
            later(a, a.field_enter, TITLE)
        # Nothing was written; the field stays dirty with its content and
        # the other action is not carried out at all.
        shown = a.screen()
        assert count(a) == before and a.value(t, "title") == "Report", other
        assert shown["view"] == "day" and shown["day"]["day"] == MONDAY, other
        assert shown["task"] is not None, other
        assert shown["task"]["title"] == field("New title"), other
        assert shown["task"]["length"] == field("30"), other
        assert shown["day"]["parts"][0]["create"] == field("new task"), other
        assert a.ui.dirty == {create_task(0): "new task", TITLE: "New title"}, other
    # A create input stays dirty too.
    a = install(new)
    a.field_changed(create_task(3), "new task")
    stop_edits(a)
    later(a, a.field_enter, create_task(3))
    assert count(a) == 0 and a.screen()["day"]["parts"][3]["create"] == field("new task")


def test_a_commit_that_stops_at_step_2(new=App):
    # covers: 0.7, 1.12
    a, t = opened(new)
    a.field_changed(TITLE, "New title")
    fall_behind(a)
    before = count(a)
    later(a, a.press, "close_task")
    assert count(a) == before and a.screen()["task"] is not None
    assert a.screen()["task"]["title"] == field("New title")
    # The own log is caught up now (1.12 step 2): the commit goes through
    # and the task view closes.
    later(a, a.press, "close_task")
    assert last(a) == [(t, "title", "New title")] and a.screen()["task"] is None


def test_the_action_needs_its_control_after_the_commit(new=Install):
    # covers: 0.7, 7.5
    # An Undo that would undo another change than before the commit.
    a, t = opened(new)
    later(a, a.set_length, t, 60)
    assert a.screen()["task"]["card"]["len_undo"] == "Changed from 30 min · Undo"
    a.field_changed(LENGTH, "90")
    later(a, a.press, "undo", t, "len")
    assert last(a) == [(t, "len", 90)] and a.value(t, "len") == 90
    assert a.screen()["task"]["card"]["len_undo"] == "Changed from 1 h · Undo"
    # The same change: it is carried out.
    a.field_changed(TITLE, "New title")
    a.clock.advance(1)
    a.press("undo", t, "len")
    assert edits(a, 2) == [((a.now(), 0, ID), [(t, "title", "New title")]),
                           ((a.now(), 1, ID), [(t, "len", 60)])]
    # A control the commit takes off the screen: "Use N" of a note that
    # closes because the length is now near the usual one.
    a = install(new)
    for n in (100, 101, 102):
        sample(a, n, "report", 30)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.set_length, t, 60)
    later(a, a.press, "open_task", t)
    later(a, a.press, "open_note", t, True)
    assert a.screen()["note"]["use"] == "Use 30 min" and a.screen()["task"] is not None
    a.field_changed(LENGTH, "35")
    before = count(a)
    later(a, a.press, "use_usual")
    assert count(a) == before + 1 and a.value(t, "len") == 35
    assert a.screen()["note"] is None
    # A length that leaves the note: the tap is carried out after it.
    later(a, a.set_length, t, 60)
    later(a, a.press, "open_note", t, True)
    a.field_changed(LENGTH, "50")
    a.clock.advance(1)
    a.press("use_usual")
    assert edits(a, 2) == [((a.now(), 0, ID), [(t, "len", 50)]),
                           ((a.now(), 1, ID), [(t, "len", 30)])]


def test_the_commit_fails_or_rebuilds_the_cache(new=App):
    # covers: 0.7, 1.9, 1.10, 1.12
    # Step 5 fails: "Folder unavailable".  A control that makes an edit is
    # now disabled; one that does not is carried out.
    for other in ("tick", "close"):
        a, t = opened(new)
        a.field_changed(TITLE, "New title")
        folder(a).fail_append = 1
        before = count(a)
        if other == "tick":
            later(a, a.press, "tick", t)
        else:
            later(a, a.press, "close_task")
        shown = a.screen()
        assert count(a) == before and shown["banner"] == "Folder unavailable"
        assert a.value(t, "done") is None and a.ui.dirty == {}
        assert (shown["task"] is None) == (other == "close")
    # Step 6 fails: the cache is rebuilt by a read pass, which here brings
    # a line that deletes the task.  The field is not dirty any more, the
    # task view has closed and the tick control is gone.
    a, t = opened(new)
    a.field_changed(TITLE, "New title")
    a.clock.advance(1)
    folder(a).files[OTHER + ".log"] = bytearray(
        write_line(a.now() + 5, 0, OTHER, [(t, "deleted", True)]))
    a.private.fail_cache = 1
    before = count(a)
    a.press("tick", t)
    assert count(a) == before + 1 and last(a) == [(t, "title", "New title")]
    assert a.value(t, "title") == "New title" and a.value(t, "deleted") is True
    assert a.value(t, "done") is None and a.screen()["task"] is None and a.ui.dirty == {}
    # Without such a line the field is not dirty either (the rebuild reads
    # the line of the commit from the log) and the tick is carried out.
    a, t = opened(new)
    a.field_changed(TITLE, "New title")
    a.clock.advance(1)
    a.private.fail_cache = 1
    before = count(a)
    a.press("tick", t)
    assert edits(a, 2) == [((a.now(), 0, ID), [(t, "title", "New title")]),
                           ((a.now(), 1, ID), [(t, "done", a.now())])]
    assert count(a) == before + 2 and a.ui.dirty == {}
    assert a.screen()["task"]["title"] == field("New title")


# ---- the create inputs -------------------------------------------------------

def test_create_task_inputs(new=Install):
    # covers: 0.7, 3.2, 10.2
    a = install(new)
    assert [p["create"] for p in a.screen()["day"]["parts"]] == [field("")] * 4
    # One input per part of the Day view and one for the To-do list, in
    # the Day view beside the day (10.2) and in the To-do view; each
    # keeps its content while another day or view is shown.
    for p in range(4):
        a.field_changed(create_task(p), "part %d" % p)
    a.field_changed(create_task(4), "not shown: nothing")      # one day shown
    a.field_changed(create_task("todo0"), "for the list")
    later(a, a.press, "show_view", "todo")
    assert a.screen()["todo"]["groups"][3]["create"] == field("for the list")
    a.field_changed(create_task(1), "not shown: nothing")
    later(a, a.press, "show_view", "settings")
    later(a, a.press, "show_view", "day")
    later(a, a.press, "show_next_day")
    later(a, a.press, "show_next_day")
    assert [p["create"]["content"] for p in a.screen()["day"]["parts"]] == \
        ["part 0", "part 1", "part 2", "part 3"]
    assert count(a) == 0
    # Enter creates the task on the day shown at that moment.
    a.clock.advance(1)
    a.rng.force((5).to_bytes(8, "big"))
    a.field_enter(create_task(2))
    assert last(a) == [(tid(5), "created", a.now()), (tid(5), "title", "part 2"),
                       (tid(5), "place", {"day": WEDNESDAY, "part": 2, "start": None,
                                          "at": a.now()})]
    shown = a.screen()["day"]
    assert [p["create"]["content"] for p in shown["parts"]] == ["part 0", "part 1", "", "part 3"]
    assert [c["title"] for c in shown["parts"][2]["cards"]] == ["part 2"]
    later(a, a.press, "show_previous_day")
    a.rng.force((6).to_bytes(8, "big"))
    later(a, a.field_enter, create_task(0))
    assert last(a)[2] == (tid(6), "place", {"day": TUESDAY, "part": 0, "start": None,
                                            "at": a.now()})
    # One created in the To-do list's input gets no `place`.
    later(a, a.press, "show_view", "todo")
    assert a.screen()["todo"]["groups"][3]["create"] == field("for the list")
    a.rng.force((7).to_bytes(8, "big"))
    later(a, a.field_enter, create_task("todo0"))
    assert last(a) == [(tid(7), "created", a.now()), (tid(7), "title", "for the list")]
    assert a.screen()["todo"]["groups"][3]["create"] == field("")
    assert [c["title"] for c in a.screen()["todo"]["groups"][3]["cards"]] == ["for the list"]
    assert a.ui.dirty == {create_task(1): "part 1", create_task(3): "part 3"}
    # White space only: nothing is created and the input is empty again.
    a.field_changed(create_task("todo0"), " \t ")
    assert a.screen()["todo"]["groups"][3]["create"] == field("   ")
    later(a, a.field_enter, create_task("todo0"))
    assert count(a) == 3 and a.screen()["todo"]["groups"][3]["create"] == field("")
    # Each priority group has its own input (4.1); one created there gets
    # the group's priority, written after the title (3.2).
    a.field_changed(create_task("todo3"), "urgent")
    a.field_changed(create_task("todo1"), "some day")
    assert [g["create"]["content"] for g in a.screen()["todo"]["groups"]] == \
        ["urgent", "", "some day", ""]
    a.rng.force((8).to_bytes(8, "big"))
    later(a, a.field_enter, create_task("todo3"))
    assert last(a) == [(tid(8), "created", a.now()), (tid(8), "title", "urgent"),
                       (tid(8), "prio", 3)]
    a.rng.force((9).to_bytes(8, "big"))
    later(a, a.field_enter, create_task("todo1"))
    assert last(a)[2] == (tid(9), "prio", 1)
    assert [[c["title"] for c in g["cards"]] for g in a.screen()["todo"]["groups"]] == \
        [["urgent"], [], ["some day"], ["for the list"]]
    a.field_changed(create_task("todo4"), "no such group: nothing")
    assert create_task("todo4") not in a.ui.dirty


def test_create_task_inputs_of_three_days(new=Install):
    # covers: 0.7, 3.2, 10.2
    a = install(new)
    assert a.screen()["next_days"] == []
    a.field_changed(create_task(6), "not shown: nothing")
    later(a, a.press, "set_day_count", 3)
    shown = a.screen()
    assert [d["day"] for d in [shown["day"]] + shown["next_days"]] == [MONDAY, TUESDAY, WEDNESDAY]
    assert [p["create"] for d in shown["next_days"] for p in d["parts"]] == [field("")] * 8
    # Each place keeps its input; Enter creates on the day shown there.
    a.field_changed(create_task(6), "second day, afternoon")
    a.field_changed(create_task(11), "third day, evening")
    later(a, a.press, "show_next_day")
    assert a.screen()["next_days"][0]["parts"][2]["create"] == field("second day, afternoon")
    a.clock.advance(1)
    a.rng.force((5).to_bytes(8, "big"))
    a.field_enter(create_task(6))
    assert last(a) == [(tid(5), "created", a.now()), (tid(5), "title", "second day, afternoon"),
                       (tid(5), "place", {"day": WEDNESDAY, "part": 2, "start": None,
                                          "at": a.now()})]
    # Back to one day: the other places are not shown and keep their content.
    later(a, a.press, "set_day_count", 1)
    before = count(a)
    later(a, a.field_enter, create_task(11))
    assert count(a) == before and a.ui.dirty == {create_task(11): "third day, evening"}
    later(a, a.press, "set_day_count", 3)
    a.rng.force((6).to_bytes(8, "big"))
    later(a, a.field_enter, create_task(11))
    assert last(a)[2] == (tid(6), "place", {"day": "2026-12-10", "part": 3, "start": None,
                                            "at": a.now()})


# ---- discarded ----------------------------------------------------------------

def test_fields_of_the_task_view_are_discarded(new=Install):
    # covers: 0.7, 10.7
    # The create-step input belongs to the open task view: closed by the
    # user, it is discarded.
    for close in ("close", "another task", "another view", "the panel"):
        a, t = opened(new, length=600)
        other = task(a, 2, "Other", MONDAY, 1)
        a.field_changed(CREATE_STEP, "a step")
        before = count(a)
        if close == "close":
            later(a, a.press, "close_task")
        elif close == "another task":
            later(a, a.press, "open_task", other)
            assert a.screen()["task"]["create_step"] == field("")
        elif close == "another view":
            later(a, a.press, "show_view", "todo")
            later(a, a.press, "show_view", "day")
        else:
            assert a.screen()["day"]["line"]["tappable"]
            later(a, a.press, "open_panel")
        assert a.ui.dirty == {} and count(a) == before, close
        later(a, a.press, "open_task", t)
        assert a.screen()["task"]["create_step"] == field("") and a.steps(t) == [], close
    # The task view closes by the app (10.7): every dirty field of it is
    # discarded, not committed.
    for f, typed in ((TITLE, "New title"), (LENGTH, "99"), (CREATE_STEP, "a step")):
        a, t = opened(new)
        a.field_changed(create_task(0), "stays")
        a.field_changed(f, typed)
        before = count(a)
        raw(a, t, "deleted", True)
        assert a.screen()["task"] is None and a.ui.dirty == {create_task(0): "stays"}
        raw(a, t, "deleted", False)
        later(a, a.press, "open_task", t)
        shown = a.screen()["task"]
        assert (shown["title"], shown["length"], shown["create_step"]) == \
            (field("Report"), field("30"), field(""))
        assert count(a) == before


def test_a_step_title_is_discarded_with_its_step(new=Install):
    # covers: 0.7
    for gone in ("deleted", "untitled", "moved"):
        a, t = opened(new)
        other = task(a, 2, "Other", MONDAY, 1)
        s1, s2 = step(a, 1, t, "one"), step(a, 2, t, "two")
        a.field_changed(step_title(s1), "mine")
        before = count(a)
        raw(a, s2, "title", "two, renamed")     # another step: nothing happens
        assert a.screen()["task"]["steps"][0]["title"] == field("mine")
        # Its step is no longer a visible step of that task.
        if gone == "deleted":
            raw(a, s1, "deleted", True)
        elif gone == "untitled":
            raw(a, s1, "title", "")
        else:
            raw(a, s1, "task", other)
        assert [x["step"] for x in a.screen()["task"]["steps"]] == [s2], gone
        assert a.ui.dirty == {}, gone
        if gone == "deleted":
            raw(a, s1, "deleted", False)
        elif gone == "untitled":
            raw(a, s1, "title", "one again")
        else:
            raw(a, s1, "task", t)
        # Back again, it shows its value.
        assert a.screen()["task"]["steps"][0]["title"] == \
            field("one again" if gone == "untitled" else "one")
        assert count(a) == before
    # The field of a step that is not shown cannot be typed in.
    a, t = opened(new)
    other = task(a, 2, "Other", MONDAY, 1)
    s = step(a, 1, other, "of the other task")
    a.field_changed(step_title(s), "mine")
    a.field_changed(step_title(sid(99)), "mine")
    assert a.ui.dirty == {}


# ---- the field of 6.5 ----------------------------------------------------------

def asked(new):
    """An install with a timer that has run 130 minutes on a task without
    a length: the question of 6.5 is shown."""
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.press, "start_timer", t)
    start = a.now()
    a.clock.advance(130 * M)
    assert a.screen()["question"] == {"text": "Did you forget this timer?",
                                      "minutes_spent": field("")}
    return a, t, start


def test_minutes_spent_field(new=Install):
    # covers: 0.7, 6.5
    a, t, start = asked(new)
    # A number field; left alone by other user actions.
    a.field_changed(MINUTES_SPENT, "about 45 min")
    assert a.screen()["question"]["minutes_spent"] == field("45")
    later(a, a.press, "show_view", "todo")
    later(a, a.field_changed, create_task("todo0"), "x")
    assert count(a) == 2 and a.screen()["question"] is not None
    assert a.screen()["question"]["minutes_spent"] == field("45")
    # 0.7: "Enter in it does nothing".
    later(a, a.field_enter, MINUTES_SPENT)
    assert count(a) == 2 and a.screen()["question"]["minutes_spent"] == field("45")
    # "Save" commits it.
    a.rng.force((9).to_bytes(8, "big"))
    later(a, a.press, "save_minutes_spent")
    assert last(a) == [("g%016x" % 9, "seg", {"task": t, "by": ID, "start": start,
                                              "end": start + 45 * M}),
                       ("r" + ID, "run", None)]
    assert a.screen()["question"] is None and a.ui.dirty == {create_task("todo0"): "x"}

    # A value above the elapsed minutes: no edit, the question stays, the
    # field is empty.
    a, t, start = asked(new)
    before = count(a)
    for typed in ("131", "9999"):
        a.field_changed(MINUTES_SPENT, typed)
        later(a, a.press, "save_minutes_spent")
        assert count(a) == before and a.own_run() is not None
        assert a.screen()["question"]["minutes_spent"] == field("") and a.ui.dirty == {}
    # An empty field has no value: nothing.
    later(a, a.press, "save_minutes_spent")
    a.field_changed(MINUTES_SPENT, "x")
    later(a, a.press, "save_minutes_spent")
    assert count(a) == before and a.screen()["question"] is not None
    # All the elapsed minutes, and none.
    a.field_changed(MINUTES_SPENT, "130")
    later(a, a.press, "save_minutes_spent")
    assert a.own_run() is None and a.measured_minutes(t) == 130
    a, t, start = asked(new)
    a.field_changed(MINUTES_SPENT, "0")
    later(a, a.press, "save_minutes_spent")
    assert last(a) == [("r" + ID, "run", None)] and a.measured_minutes(t) == 0

    # "Save" is another user action for a field that edits a value.
    a, t, start = asked(new)
    later(a, a.press, "open_task", t)
    a.field_changed(MINUTES_SPENT, "5")
    a.field_changed(TITLE, "New title")
    assert a.ui.dirty == {TITLE: "New title", MINUTES_SPENT: "5"}
    # Enter in the field of 6.5 is a user action that does nothing: the
    # commit before it is made all the same.
    later(a, a.field_enter, MINUTES_SPENT)
    assert a.ui.dirty == {MINUTES_SPENT: "5"} and last(a) == [(t, "title", "New title")]
    a.field_changed(TITLE, "Newer title")
    a.clock.advance(1)
    a.press("save_minutes_spent")
    assert [w for _, w in edits(a, 2)][0] == [(t, "title", "Newer title")]
    assert a.own_run() is None and a.measured_minutes(t) == 5

    # When 1.12 stops at step 3 the field stays dirty with its content.
    a, t, start = asked(new)
    a.field_changed(MINUTES_SPENT, "5")
    stop_edits(a)
    later(a, a.press, "save_minutes_spent")
    assert a.own_run() is not None and a.screen()["question"]["minutes_spent"] == field("5")


def test_minutes_spent_is_discarded_with_the_question(new=Install):
    # covers: 0.7, 6.5
    for end in ("still working", "stop now", "stop", "tick", "no question yet"):
        a, t, start = asked(new)
        a.field_changed(MINUTES_SPENT, "45")
        if end == "still working":
            later(a, a.press, "still_working")
            assert a.snooze() == (start, 130 + 120)
        elif end == "stop now":
            later(a, a.press, "stop_now")
            assert a.own_run() is None and a.measured_minutes(t) == 130
        elif end == "stop":
            later(a, a.press, "stop_timer")
        elif end == "tick":
            later(a, a.press, "tick", t)
        else:
            a.clock.jump_to(start + 60 * M)     # the clock went back
        assert a.screen()["question"] is None and a.ui.dirty == {}, end
        # The field cannot be typed in while the question is not shown.
        a.field_changed(MINUTES_SPENT, "7")
        assert a.ui.dirty == {}
        # Shown again, it is empty.
        if a.own_run() is None:
            later(a, a.press, "untick", t)
            later(a, a.press, "start_timer", t)
        a.clock.advance(400 * M)
        assert a.screen()["question"]["minutes_spent"] == field(""), end


# ---- "Folder unavailable" (1.10) ------------------------------------------------

def test_fields_in_folder_unavailable_mode(new=App):
    # covers: 0.7, 1.10, 6.5
    a, t, start = asked(new)
    later(a, a.press, "open_task", t)
    s = step(a, 1, t, "one")
    a.field_changed(create_task(0), "new task")
    a.field_changed(CREATE_STEP, "new step")
    a.field_changed(MINUTES_SPENT, "5")
    a.field_changed(step_title(s), "mine")
    assert len(a.ui.dirty) == 4
    before = count(a)
    # The app going to the background changes nothing; nor does a read
    # pass that finds the folder.
    a.read_pass()
    a.thirty_seconds_passed()
    assert len(a.ui.dirty) == 4
    # Entering the mode discards every dirty field.
    folder(a).available = False
    a.read_pass()
    assert a.ui.dirty == {}
    shown = a.screen()
    assert shown["banner"] == "Folder unavailable" and shown["can_edit"] is False
    assert shown["question"] is None            # not shown in this mode
    off = field("", False)
    assert [p["create"] for p in shown["day"]["parts"]] == [off] * 4
    assert (shown["task"]["title"], shown["task"]["length"], shown["task"]["create_step"]) == \
        (field("Report", False), field("0", False), off)
    assert shown["task"]["steps"] == [{"step": s, "title": field("one", False),
                                       "ticked": False, "icon": "task"}]
    # Fields are disabled: typing and Enter do nothing.
    for f in (TITLE, LENGTH, CREATE_STEP, step_title(s), create_task(0), MINUTES_SPENT):
        a.field_changed(f, "12")
        a.field_enter(f)
    later(a, a.press, "show_view", "settings")
    assert a.screen()["settings"]["budgets"] == [field("480", False)] * 7
    a.field_changed(budget(0), "12")
    later(a, a.press, "show_view", "todo")
    assert a.screen()["todo"]["groups"][3]["create"] == off
    a.field_changed(create_task("todo0"), "12")
    assert a.ui.dirty == {}
    # The mode ends: enabled again, with nothing in them.
    folder(a).available = True
    a.thirty_seconds_passed()
    shown = a.screen()
    assert shown["banner"] is None and shown["todo"]["groups"][3]["create"] == field("")
    assert shown["question"]["minutes_spent"] == field("") and count(a) == before
    a.field_changed(create_task("todo0"), "12")
    assert a.screen()["todo"]["groups"][3]["create"] == field("12")


def test_closing_the_app_discards_every_field(new=App):
    # covers: 0.7, 10.1
    a = install(new)
    a.field_changed(create_task(1), "new task")
    later(a, a.press, "show_view", "todo")
    a.field_changed(create_task("todo0"), "another")
    a.private.release_lock()
    again = type(a)(a.clock, a.rng, a.private, a.disk)
    assert again.ui.dirty == {} and again.screen()["view"] == "day"
    assert [p["create"] for p in again.screen()["day"]["parts"]] == [field("")] * 4
    assert count(again) == 0


TESTS = [test_number_field, test_text_field, test_what_is_input, test_dirty,
         test_enter_commits,
         test_commit_before_any_other_action,
         test_a_commit_that_stops_keeps_the_field_and_cancels_the_action,
         test_the_action_needs_its_control_after_the_commit, test_create_task_inputs,
         test_create_task_inputs_of_three_days,
         test_fields_of_the_task_view_are_discarded,
         test_a_step_title_is_discarded_with_its_step, test_minutes_spent_field,
         test_minutes_spent_is_discarded_with_the_question]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 0.7
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

class InputWhoseCharactersAreDroppedIsNone(Install):
    """0.7: "in a number field input whose characters are all dropped is
    input"."""
    def is_input(self, field, content, before=None):
        plain = self._plain(field)
        if before is None and plain[0] in NUMBER_FIELDS and self.field_shown(plain):
            return self._entered(field, content) != self.field_content(plain)
        return super().is_input(field, content, before)


class InputTestedBeforeCleaning(Install):
    """0.7: the text "cleaned as a whole by 0.3"."""
    def is_input(self, field, content, before=None):
        plain = self._plain(field)
        was = before if before is not None else \
            self.field_content(plain) if self.field_shown(plain) else ""
        return content != was


class WaitedInputTestedAgainstTheContentNow(Install):
    """0.7: "input that had to wait (0.1) is input by this test as made
    when the user made it"."""
    def is_input(self, field, content, before=None):
        return super().is_input(field, content)


class SameTextIsInput(Install):
    """0.7: "pasting that gives the same text [is] not input and [is] not
    [a] user action"."""
    def is_input(self, field, content, before=None):
        return True


class WaitedInputGoesToTheOpenTaskView(Install):
    """0.1: input in the field of a task view that is no longer open."""
    def _plain(self, field):
        kind, which = field
        if kind in ("title", "length", "create_step") and which is not None:
            return (kind, None)
        return field


class EnterInTheMinutesFieldIsNoAction(Install):
    """0.7: Enter "is a user action"; in the field of 6.5 it does nothing,
    and the commit before it is made all the same."""
    def field_enter(self, field):
        if field[0] != "minutes_spent":
            super().field_enter(field)

DIGITS = "0123456789"


class _Entered(Install):
    """_entered again, with places to plant a bug."""
    def number(self, content):
        return "".join(ch for ch in content if ch in DIGITS)[:4]

    def text(self, content):
        return items.entered_text(content)

    def _entered(self, field, content):
        content = self.text(content)
        return self.number(content) if field[0] in ("length", "budget", "minutes_spent") \
            else content


class NumberFieldOfFiveDigits(_Entered):
    def number(self, content):
        return "".join(ch for ch in content if ch in DIGITS)[:5]


class NumberFieldKeepsTheLastFour(_Entered):
    def number(self, content):
        return "".join(ch for ch in content if ch in DIGITS)[-4:]


class NumberFieldCutsBeforeItFilters(_Entered):
    def number(self, content):
        return "".join(ch for ch in content[:4] if ch in DIGITS)


class NumberFieldWithAnyDigit(_Entered):
    def number(self, content):
        return "".join(ch for ch in content if ch.isdigit())[:4]


class NumberFieldDropsLeadingZeros(_Entered):
    def number(self, content):
        return super().number(content).lstrip("0")


class NumberFieldStopsAtTheFirstOtherCharacter(_Entered):
    def number(self, content):
        out = ""
        for ch in content:
            if ch not in DIGITS:
                break
            out += ch
        return out[:4]


class TextFieldKeepsControlCharacters(_Entered):
    def text(self, content):
        return "".join(ch for ch in content if not 0xD800 <= ord(ch) <= 0xDFFF)


class TextFieldDropsEverySurrogate(_Entered):
    def text(self, content):
        return items.entered_text("".join(ch for ch in content
                                          if not 0xD800 <= ord(ch) <= 0xDFFF))


class TextFieldCleansWhileTyping(_Entered):
    def text(self, content):
        return items.clean_title(items.entered_text(content))


class TitleIsANumberField(_Entered):
    def _entered(self, field, content):
        return self.number(content) if field[0] != "create_task" else self.text(content)


class LengthIsATextField(_Entered):
    def _entered(self, field, content):
        return self.text(content) if field[0] == "length" else super()._entered(field, content)


class _Content(Install):
    """field_content again for the fields that are not dirty."""
    def shown(self, kind, which):
        return None

    def field_content(self, field):
        shown = None if field in self.ui.dirty else self.shown(*field)
        return super().field_content(field) if shown is None else shown


class LengthShownAsOnTheCard(_Content):
    def shown(self, kind, which):
        return items.minutes_text(self.value(self.ui.task, "len")) if kind == "length" else None


class BudgetShownAsText(_Content):
    def shown(self, kind, which):
        if kind == "budget":
            return items.minutes_text(self.value("settings", "budget")[which])
        return None


class NoLengthShownAsAnEmptyField(_Content):
    """0.7: "a length of 0 shows '0'"."""
    def shown(self, kind, which):
        return "" if kind == "length" and self.value(self.ui.task, "len") == 0 else None


class BudgetFieldsShowMonday(_Content):
    def shown(self, kind, which):
        return "%d" % self.value("settings", "budget")[0] if kind == "budget" else None


class FieldShowsTheValueItFirstShowed(_Content):
    def shown(self, kind, which):
        first = self.__dict__.setdefault("_first", {})
        if kind in EXISTING and kind != "budget":
            return first.setdefault((kind, which, self.ui.task),
                                    Install.field_content(self, (kind, which)))
        return None


class DirtyFieldFollowsTheCache(Install):
    def field_content(self, field):
        if field in self.ui.dirty and field[0] == "step_title" \
                and self.value(field[1], "title") != self.__dict__.get("_was"):
            return self.value(field[1], "title")
        return super().field_content(field)

    def field_changed(self, field, content, before=None):
        super().field_changed(field, content, before)
        if field[0] == "step_title":
            self._was = self.value(field[1], "title")


class SameContentMakesAFieldDirty(Install):
    def field_changed(self, field, content, before=None):
        super().field_changed(field, content, before)
        if self._usable(field):
            self.ui.dirty[field] = self._entered(field, content)


class OldContentEndsDirty(Install):
    def field_changed(self, field, content, before=None):
        super().field_changed(field, content, before)
        held = self.ui.dirty.pop(field, None)
        if held is not None and held != self.field_content(field):
            self.ui.dirty[field] = held


class EnterLeavesTheFieldDirty(Install):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if held is not None and outcome is not None:
            self.ui.dirty[field] = held
        return outcome


class EmptyTitleStaysDirty(Install):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if held is not None and outcome is None and field[0] == "title":
            self.ui.dirty[field] = held
        return outcome


class EmptyNumberStaysDirty(Install):
    def _commit(self, field):
        if field[0] in ("length", "budget") and self.ui.dirty.get(field) == "":
            return None
        return super()._commit(field)


class EmptyNumberIsZero(Install):
    def _commit(self, field):
        if field[0] in ("length", "budget") and self.ui.dirty.get(field) == "":
            self.ui.dirty[field] = "0"
        return super()._commit(field)


class CommitMakesItsActionTwice(Install):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if held is not None and field[0] in ("create_step", "create_task"):
            self.ui.dirty[field] = held
            super()._commit(field)
        return outcome


class EnterCommitsEveryDirtyField(Install):
    def field_enter(self, field):
        for dirty in list(self.ui.dirty):
            if dirty != field and dirty[0] != "minutes_spent":
                self._commit(dirty)
        super().field_enter(field)


class EnterInACleanFieldWritesItsValue(Install):
    def field_enter(self, field):
        if field == TITLE and self._usable(field) and field not in self.ui.dirty:
            self._act(self.now(), [(self.ui.task, "title", self.field_content(field) + "!")])
        super().field_enter(field)


class _Places(Install):
    """The create-task inputs, each taken for another."""
    def place(self, which):
        return which

    def field_shown(self, field):
        if field[0] == "create_task":
            return self.ui.view == ("todo" if field[1] == "todo" else "day")
        return super().field_shown(field)

    def _same(self, field):
        return ("create_task", self.place(field[1])) if field[0] == "create_task" else field

    def field_changed(self, field, content, before=None):
        if self.field_shown(field):
            super().field_changed(self._same(field), content, before)

    def field_content(self, field):
        return super().field_content(self._same(field))

    def field_enter(self, field):
        if not self.field_shown(field):
            return
        same = self._same(field)
        held = self.ui.dirty.pop(same, None)
        if held is not None:
            self.ui.dirty[field] = held
        super().field_enter(field)


class OneCreateInputForTheDayView(_Places):
    def place(self, which):
        return which if which == "todo" else 0


class TheTodoInputIsTheOneOfAnytime(_Places):
    """As `create_task[WP_PART_COUNT]` of the draft header reads."""
    def place(self, which):
        return 0 if which == "todo" else which


class CreateOnTheDayOfTyping(Install):
    def field_changed(self, field, content, before=None):
        if field[0] == "create_task" and field not in self.ui.dirty:
            self.__dict__.setdefault("_typed_on", {})[field] = self.ui.day
        super().field_changed(field, content, before)

    def create_task(self, text, day=None, part=None, prio=0):
        if day is not None:
            day = self._typed_on[("create_task", part)]
        return super().create_task(text, day, part, prio=prio)


class CreateOnToday(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        return super().create_task(text, None if day is None else self.today(), part, prio=prio)


class CreateOnTheFirstDayShown(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        return super().create_task(text, None if day is None else self.ui.day, part, prio=prio)


class ThreeDaysShareTheInputsOfOneDay(Install):
    def field_shown(self, field):
        if field[0] == "create_task" and not isinstance(field[1], str):
            return self.ui.view == "day" and items.is_int(field[1], 0, 4)
        return super().field_shown(field)


class CreateInAnytime(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        return super().create_task(text, day, None if day is None else 0, prio=prio)


class TodoInputPutsTheTaskOnTheDay(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        return super().create_task(text, self.ui.day, part or 0, prio=prio)


class TodoInputWithoutItsPriority(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        return super().create_task(text, day, part)


class TodoInputOfAnyName(Install):
    def field_shown(self, field):
        kind, which = field
        if kind == "create_task" and isinstance(which, str) and which.startswith("todo"):
            return self.ui.view in ("todo", "day")
        return super().field_shown(field)


class CreateInputsEmptiedWithTheView(Install):
    def _go(self, view, day):
        if view != self.ui.view:
            for field in list(self.ui.dirty):
                if field[0] == "create_task":
                    del self.ui.dirty[field]
        super()._go(view, day)


class CreateInputsEmptiedWithTheDay(Install):
    def _go(self, view, day):
        if day != self.ui.day:
            for field in list(self.ui.dirty):
                if field[0] == "create_task":
                    del self.ui.dirty[field]
        super()._go(view, day)


class CreateInputKeepsItsContentAfterEnter(Install):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if held is not None and field[0] == "create_task":
            self.ui.dirty[field] = held
        return outcome


class NoCommitBeforeAnotherAction(Install):
    def _commit_before(self, field=None):
        return True


class NoCommitBeforeAControl(Install):
    def press(self, name, *args):
        saved, self._commit_before = self._commit_before, lambda field=None: True
        try:
            return super().press(name, *args)
        finally:
            self._commit_before = saved


class NoCommitBeforeTypingElsewhere(Install):
    def field_changed(self, field, content, before=None):
        saved, self._commit_before = self._commit_before, lambda field=None: True
        try:
            super().field_changed(field, content, before)
        finally:
            self._commit_before = saved


class NoCommitBeforeEnterElsewhere(Install):
    def field_enter(self, field):
        saved, self._commit_before = self._commit_before, lambda field=None: True
        try:
            super().field_enter(field)
        finally:
            self._commit_before = saved


class NoCommitWhenTheActionDoesNothing(Install):
    def press(self, name, *args):
        if (name == "show_view" and args[0] == self.ui.view) \
                or (name == "open_task" and args[0] == self.ui.task):
            return None
        return super().press(name, *args)


class CommitAfterTheAction(Install):
    def press(self, name, *args):
        held = {f: c for f, c in self.ui.dirty.items() if f[0] in EXISTING}
        task = self.ui.task
        for f in held:
            del self.ui.dirty[f]
        result = super().press(name, *args)
        for f, c in held.items():
            if f == TITLE:
                self.set_title(task, c)
        return result


class CommitInTheEditOfTheAction(Install):
    def press(self, name, *args):
        if name == "tick" and TITLE in self.ui.dirty:
            now = self.now()
            self._act(now, [(self.ui.task, "title", self.ui.dirty.pop(TITLE)),
                            (args[0], "done", now)])
            return None
        return super().press(name, *args)


class CommitsTheCreateInputsToo(Install):
    def _commit_before(self, field=None):
        for dirty in list(self.ui.dirty):
            if dirty != field and dirty[0] == "create_task":
                self._commit(dirty)
        return super()._commit_before(field)


class TypingInTheFieldCommitsIt(Install):
    def _commit_before(self, field=None):
        return super()._commit_before(None)


class TwoFieldsCanBeDirty(Install):
    def field_changed(self, field, content, before=None):
        if field == LENGTH and TITLE in self.ui.dirty:
            self.ui.dirty[field] = self._entered(field, content)
        else:
            super().field_changed(field, content, before)


class StoppedCommitDropsTheContent(Install):
    def _commit(self, field):
        outcome = super()._commit(field)
        self.ui.dirty.pop(field, None)
        return outcome


class StoppedCreateDropsTheContent(Install):
    def _commit(self, field):
        outcome = super()._commit(field)
        if field[0] == "create_task":
            self.ui.dirty.pop(field, None)
        return outcome


class ActionGoesOnAfterAStoppedCommit(Install):
    def _commit_before(self, field=None):
        super()._commit_before(field)
        return True


class ActionGoesOnAfterAStoppedCommitOnTheApp(App):
    def _commit_before(self, field=None):
        super()._commit_before(field)
        return True


class StoppedAtStep2DropsTheContent(App):
    def _commit(self, field):
        outcome = super()._commit(field)
        if outcome == "behind":
            self.ui.dirty.pop(field, None)
        return outcome


class RebuiltCountsAsStopped(App):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if outcome == "rebuilt":
            self.ui.dirty[field] = held
        return outcome

    def _commit_before(self, field=None):
        return super()._commit_before(field) and self.last_outcome != "rebuilt"


class NavigationStoppedByAFailedCommit(App):
    def _commit_before(self, field=None):
        return super()._commit_before(field) and self.last_outcome != "failed"


class FailedCommitStaysDirty(App):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if outcome == "failed":
            self.ui.dirty[field] = held
        return outcome

    def _discard(self):
        if not self.unavailable:
            super()._discard()


class FieldsKeptInFolderUnavailableMode(App):
    def _discard(self):
        saved, self.unavailable = self.unavailable, False
        try:
            super()._discard()
        finally:
            self.unavailable = saved

    def question(self):
        return self.exit is None and self.question_shown()


class CreateInputsKeptInFolderUnavailableMode(App):
    def _discard(self):
        held = {f: c for f, c in self.ui.dirty.items() if f[0] == "create_task"}
        super()._discard()
        self.ui.dirty.update(held)


class FieldsEnabledInFolderUnavailableMode(App):
    def field_enabled(self):
        return self.exit is None


class FieldsShownAsEnabledInFolderUnavailableMode(App):
    def field(self, field):
        return {"content": self.field_content(field), "enabled": True}


class QuestionShownInFolderUnavailableMode(App):
    def _question(self, run, now):
        return Install._question(self, run, now)


class FieldsDiscardedByAReadPass(App):
    def read_pass(self):
        super().read_pass()
        self.ui.dirty.clear()


class FieldsKeptOverARestart(App):
    def __init__(self, clock, rng, private, disk):
        super().__init__(clock, rng, private, disk)
        # Kept with the app-private storage of the device, so that one run
        # leaves nothing behind for the next.
        self.ui.dirty = private.__dict__.setdefault("_kept_fields", {})


class UndoAfterTheCommitWhateverItOffers(Install):
    def _undo_control(self, task, field):
        return True if super()._undo_control(task, field) is not None else None


class NoSecondLookAtTheControl(Install):
    def press(self, name, *args):
        args = self._checked(name, args)
        self.refresh()
        args = self._complete(name, args)
        if not self._control(name, args) or not self._commit_before():
            return None
        result = self._perform(name, args)
        self.refresh()
        return result


class NothingClosesBetweenTheCommitAndTheAction(Install):
    def _commit_before(self, field=None):
        for dirty in list(self.ui.dirty):
            if dirty[0] in EXISTING and dirty != field:
                if self._commit(dirty) in ("behind", "refused"):
                    return False
        return True


class UndoNeverAfterACommit(Install):
    def press(self, name, *args):
        if name == "undo" and any(f[0] in EXISTING for f in self.ui.dirty):
            self._commit_before()
            return None
        return super().press(name, *args)


class CreateStepKeptWhenTheUserCloses(Install):
    def _close_task(self):
        held = self.ui.dirty.get(CREATE_STEP)
        super()._close_task()
        if held is not None and self.visible(tid(1)):
            self.ui.dirty[CREATE_STEP] = held


class CreateStepCommittedWhenTheUserCloses(Install):
    def _close_task(self):
        if self.ui.task is not None and self.visible(self.ui.task):
            self._commit(CREATE_STEP)
        super()._close_task()


class FieldsKeptWhenTheAppClosesTheTaskView(Install):
    def _close_task(self):
        held = dict(self.ui.dirty)
        gone = self.ui.task is not None and not self.visible(self.ui.task)
        super()._close_task()
        if gone:
            self.ui.dirty.update(held)

    def field_content(self, field):
        if field in self.ui.dirty and field[0] == "step_title":
            return self.ui.dirty[field]
        return super().field_content(field)


class FieldsCommittedWhenTheAppClosesTheTaskView(Install):
    def refresh(self):
        task = self.ui.task
        if task is not None and not self.visible(task):
            for field, held in list(self.ui.dirty.items()):
                if field == TITLE:
                    self.set_title(task, held)
                elif field == LENGTH:
                    self.set_length(task, int(held))
                elif field == CREATE_STEP:
                    self.create_step(task, held)
        super().refresh()


class EveryFieldDiscardedWithTheTaskView(Install):
    def _close_task(self):
        if self.ui.task is not None:
            self.ui.dirty.clear()
        super()._close_task()


class StepTitleKeptWithoutItsStep(Install):
    def _discard(self):
        held = {f: c for f, c in self.ui.dirty.items() if f[0] == "step_title"}
        super()._discard()
        if self.ui.task is not None:
            self.ui.dirty.update(held)


class StepTitleKeptWhileTheStepIsVisible(Install):
    def _discard(self):
        held = {f: c for f, c in self.ui.dirty.items()
                if f[0] == "step_title" and self.step_visible(f[1])}
        super()._discard()
        if self.ui.task is not None:
            self.ui.dirty.update(held)


class StepTitleDiscardedByAnyChange(Install):
    def _discard(self):
        if self.__dict__.get("_edits") != len(self.edits):
            for field in list(self.ui.dirty):
                if field[0] == "step_title" and self.__dict__.get("_edits") is not None \
                        and self.edits[-1].writes[0].item != field[1]:
                    del self.ui.dirty[field]
        self._edits = len(self.edits)
        super()._discard()


class StepTitleOfAnyStep(Install):
    def field_shown(self, field):
        if field[0] == "step_title":
            return self.ui.task is not None and self.step_visible(field[1])
        return super().field_shown(field)

    def _discard(self):
        pass


class MinutesSpentKeptAfterTheQuestion(Install):
    def _discard(self):
        held = self.ui.dirty.get(MINUTES_SPENT)
        super()._discard()
        if held is not None:
            self.ui.dirty[MINUTES_SPENT] = held

    def field_shown(self, field):
        return field == MINUTES_SPENT and field in self.ui.dirty or super().field_shown(field)


class MinutesSpentTypedWithoutTheQuestion(Install):
    def field_shown(self, field):
        return field == MINUTES_SPENT and self.own_run() is not None \
            or super().field_shown(field)

    def _discard(self):
        held = self.ui.dirty.get(MINUTES_SPENT)
        super()._discard()
        if held is not None and self.own_run() is not None and not self.question():
            self.ui.dirty[MINUTES_SPENT] = held


class MinutesSpentKeptAfterARefusedSave(Install):
    def _commit(self, field):
        held = self.ui.dirty.get(field)
        outcome = super()._commit(field)
        if field == MINUTES_SPENT and held and outcome is None:
            self.ui.dirty[field] = held
        return outcome


class MinutesSpentDroppedWhenTheEditStops(Install):
    def _commit(self, field):
        outcome = super()._commit(field)
        if field == MINUTES_SPENT:
            self.ui.dirty.pop(field, None)
        return outcome


class EnterSavesMinutesSpent(Install):
    """0.7: "the field of 6.5 instead by its 'Save' control (Enter in it
    does nothing)"."""
    def field_enter(self, field):
        if field == MINUTES_SPENT:
            self.press("save_minutes_spent")
        else:
            super().field_enter(field)


class MinutesSpentCommittedByOtherActions(Install):
    def _commit_before(self, field=None):
        if field != MINUTES_SPENT:
            self._commit(MINUTES_SPENT)
        return super()._commit_before(field)


class SaveWithoutTheCommitBefore(Install):
    def press(self, name, *args):
        if name == "save_minutes_spent" and self.question():
            return self._save()
        return super().press(name, *args)


class MinutesSpentIsATextField(Install):
    def _entered(self, field, content):
        if field == MINUTES_SPENT:
            return items.entered_text(content)
        return super()._entered(field, content)

    def _commit(self, field):
        if field == MINUTES_SPENT and not self.ui.dirty.get(field, "0").isdigit():
            self.ui.dirty.pop(field, None)
            return None
        return super()._commit(field)


class SaveAcceptsMoreThanElapsed(Install):
    def save_minutes(self, m):
        run = self.own_run()
        if m is not None and run is not None:
            super().save_minutes(min(m, self._elapsed(run, self.now())))


class WaitedInputDirtyAgainstTheContentNow(Install):
    """0.7: waited input "makes the field dirty when that content differs
    from the text the field showed when the user made it"; here against
    the content the field shows when the input's turn comes."""
    def field_changed(self, field, content, before=None):
        if before is None or not self.is_input(field, content, before):
            return super().field_changed(field, content, before)
        self.is_input = lambda *args: True
        try:
            return super().field_changed(field, content)
        finally:
            del self.is_input


PLANTED = [
    (InputWhoseCharactersAreDroppedIsNone, test_what_is_input),
    (WaitedInputDirtyAgainstTheContentNow, test_what_is_input),
    (InputTestedBeforeCleaning, test_what_is_input),
    (WaitedInputTestedAgainstTheContentNow, test_what_is_input),
    (SameTextIsInput, test_what_is_input),
    (WaitedInputGoesToTheOpenTaskView, test_what_is_input),
    (EnterInTheMinutesFieldIsNoAction, test_minutes_spent_field),
    (NumberFieldOfFiveDigits, test_number_field),
    (NumberFieldKeepsTheLastFour, test_number_field),
    (NumberFieldCutsBeforeItFilters, test_number_field),
    (NumberFieldWithAnyDigit, test_number_field),
    (NumberFieldDropsLeadingZeros, test_number_field),
    (NumberFieldStopsAtTheFirstOtherCharacter, test_number_field),
    (LengthIsATextField, test_number_field),
    (LengthShownAsOnTheCard, test_number_field),
    (BudgetShownAsText, test_number_field),
    (BudgetFieldsShowMonday, test_number_field),
    (NoLengthShownAsAnEmptyField, test_number_field),
    (EmptyNumberStaysDirty, test_number_field),
    (EmptyNumberIsZero, test_number_field),
    (TextFieldKeepsControlCharacters, test_text_field),
    (TextFieldCleansWhileTyping, test_text_field),
    (TextFieldDropsEverySurrogate, test_text_field),
    (TitleIsANumberField, test_text_field),
    (EmptyTitleStaysDirty, test_text_field),
    (FieldShowsTheValueItFirstShowed, test_dirty),
    (DirtyFieldFollowsTheCache, test_dirty),
    (SameContentMakesAFieldDirty, test_dirty),
    (OldContentEndsDirty, test_dirty),
    (EnterLeavesTheFieldDirty, test_dirty),
    (EnterLeavesTheFieldDirty, test_enter_commits),
    (CommitMakesItsActionTwice, test_enter_commits),
    (EnterCommitsEveryDirtyField, test_create_task_inputs),
    (EnterInACleanFieldWritesItsValue, test_enter_commits),
    (OneCreateInputForTheDayView, test_create_task_inputs),
    (TheTodoInputIsTheOneOfAnytime, test_create_task_inputs),
    (CreateOnTheDayOfTyping, test_create_task_inputs),
    (CreateOnToday, test_create_task_inputs),
    (CreateInAnytime, test_create_task_inputs),
    (CreateOnTheFirstDayShown, test_create_task_inputs_of_three_days),
    (ThreeDaysShareTheInputsOfOneDay, test_create_task_inputs_of_three_days),
    (CreateInAnytime, test_create_task_inputs_of_three_days),
    (TodoInputPutsTheTaskOnTheDay, test_create_task_inputs),
    (TodoInputWithoutItsPriority, test_create_task_inputs),
    (TodoInputOfAnyName, test_create_task_inputs),
    (CreateInputsEmptiedWithTheView, test_create_task_inputs),
    (CreateInputsEmptiedWithTheDay, test_create_task_inputs),
    (CreateInputKeepsItsContentAfterEnter, test_create_task_inputs),
    (CommitMakesItsActionTwice, test_create_task_inputs),
    (NoCommitBeforeAnotherAction, test_commit_before_any_other_action),
    (NoCommitBeforeAControl, test_commit_before_any_other_action),
    (NoCommitBeforeTypingElsewhere, test_commit_before_any_other_action),
    (NoCommitBeforeEnterElsewhere, test_commit_before_any_other_action),
    (NoCommitWhenTheActionDoesNothing, test_commit_before_any_other_action),
    (CommitAfterTheAction, test_commit_before_any_other_action),
    (CommitInTheEditOfTheAction, test_commit_before_any_other_action),
    (CommitsTheCreateInputsToo, test_commit_before_any_other_action),
    (TypingInTheFieldCommitsIt, test_commit_before_any_other_action),
    (TwoFieldsCanBeDirty, test_commit_before_any_other_action),
    (StoppedCommitDropsTheContent,
     test_a_commit_that_stops_keeps_the_field_and_cancels_the_action),
    (StoppedCreateDropsTheContent,
     test_a_commit_that_stops_keeps_the_field_and_cancels_the_action),
    (ActionGoesOnAfterAStoppedCommit,
     test_a_commit_that_stops_keeps_the_field_and_cancels_the_action),
    (ActionGoesOnAfterAStoppedCommitOnTheApp, test_a_commit_that_stops_at_step_2),
    (StoppedAtStep2DropsTheContent, test_a_commit_that_stops_at_step_2),
    (UndoAfterTheCommitWhateverItOffers, test_the_action_needs_its_control_after_the_commit),
    (NoSecondLookAtTheControl, test_the_action_needs_its_control_after_the_commit),
    (NothingClosesBetweenTheCommitAndTheAction,
     test_the_action_needs_its_control_after_the_commit),
    (UndoNeverAfterACommit, test_the_action_needs_its_control_after_the_commit),
    (RebuiltCountsAsStopped, test_the_commit_fails_or_rebuilds_the_cache),
    (NavigationStoppedByAFailedCommit, test_the_commit_fails_or_rebuilds_the_cache),
    (FailedCommitStaysDirty, test_the_commit_fails_or_rebuilds_the_cache),
    (FieldsKeptInFolderUnavailableMode, test_fields_in_folder_unavailable_mode),
    (CreateInputsKeptInFolderUnavailableMode, test_fields_in_folder_unavailable_mode),
    (FieldsEnabledInFolderUnavailableMode, test_fields_in_folder_unavailable_mode),
    (FieldsShownAsEnabledInFolderUnavailableMode, test_fields_in_folder_unavailable_mode),
    (QuestionShownInFolderUnavailableMode, test_fields_in_folder_unavailable_mode),
    (FieldsDiscardedByAReadPass, test_fields_in_folder_unavailable_mode),
    (FieldsKeptOverARestart, test_closing_the_app_discards_every_field),
    (CreateStepKeptWhenTheUserCloses, test_fields_of_the_task_view_are_discarded),
    (CreateStepCommittedWhenTheUserCloses, test_fields_of_the_task_view_are_discarded),
    (FieldsKeptWhenTheAppClosesTheTaskView, test_fields_of_the_task_view_are_discarded),
    (FieldsCommittedWhenTheAppClosesTheTaskView, test_fields_of_the_task_view_are_discarded),
    (EveryFieldDiscardedWithTheTaskView, test_fields_of_the_task_view_are_discarded),
    (StepTitleKeptWithoutItsStep, test_a_step_title_is_discarded_with_its_step),
    (StepTitleKeptWhileTheStepIsVisible, test_a_step_title_is_discarded_with_its_step),
    (StepTitleDiscardedByAnyChange, test_a_step_title_is_discarded_with_its_step),
    (StepTitleOfAnyStep, test_a_step_title_is_discarded_with_its_step),
    (MinutesSpentIsATextField, test_minutes_spent_field),
    (MinutesSpentKeptAfterARefusedSave, test_minutes_spent_field),
    (MinutesSpentDroppedWhenTheEditStops, test_minutes_spent_field),
    (EnterSavesMinutesSpent, test_minutes_spent_field),
    (MinutesSpentCommittedByOtherActions, test_minutes_spent_field),
    (SaveWithoutTheCommitBefore, test_minutes_spent_field),
    (SaveAcceptsMoreThanElapsed, test_minutes_spent_field),
    (MinutesSpentKeptAfterTheQuestion, test_minutes_spent_is_discarded_with_the_question),
    (MinutesSpentTypedWithoutTheQuestion, test_minutes_spent_is_discarded_with_the_question),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.7, 1.10, 6.5
    with pytest.raises(AssertionError):
        test(planted)
