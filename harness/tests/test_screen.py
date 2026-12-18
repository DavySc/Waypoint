"""What is shown, on the reference: SPEC.md 10.6, 10.7 with the texts of
10.3-10.5, and `screen()`, the whole visible state as one value.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import json

import pytest

from harness.reference import items
from harness.reference.fields import TITLE, create_task, step_title
from harness.reference.install import Install
from harness.reference.line import write_line
from harness.reference.screen import PRIORITIES, start_text
from harness.reference.storage import App
from harness.tests.lists_kit import (
    MONDAY, TUESDAY, count, install, later, raw, sid, step, task, tid)
from harness.tests.screen_kit import DAY, M, deliver, sample, texts, undo_line
from harness.tests.storage_kit import OTHER, Device

PLAIN, AMBER, GREY = "plain", "amber", "grey"


def text(words, colour=PLAIN, tappable=False):
    return {"text": words, "colour": colour, "tappable": tappable}


def field(content, enabled=True):
    return {"content": content, "enabled": enabled}


def card(a, t):
    """The card of a task on the day shown, as the screen gives it."""
    found = [c for p in a.screen()["day"]["parts"] for c in p["cards"] if c["task"] == t]
    assert len(found) == 1
    return found[0]


# ---- 10.6 ------------------------------------------------------------------

def test_icons(new=Install):
    # covers: 10.6, 1.6
    assert items.ICONS == ("task", "code", "cards", "ask", "run", "home", "mail", "phone",
                           "shop", "book", "health", "people")
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    assert card(a, t)["icon"] == "task"
    later(a, a.press, "open_task", t)
    for icon in items.ICONS[::-1]:
        later(a, a.press, "set_icon", t, icon)
        assert card(a, t)["icon"] == icon and a.screen()["task"]["card"]["icon"] == icon
    # Any other value is shown as `task`.
    for other in ("star", "", "Mail", "mail ", 3, None, ["mail"], {"icon": "mail"}):
        later(a, a.set_icon, t, "mail")
        raw(a, t, "icon", other)
        assert card(a, t)["icon"] == "task", other


# ---- 10.7: a card -----------------------------------------------------------

def test_card(new=Install):
    # covers: 10.7, 3.4
    a = install(new)
    t = task(a, 1, "Write the report", MONDAY, 1)
    assert card(a, t) == {"task": t, "icon": "task", "title": "Write the report",
                          "ticked": False, "priority": None, "texts": [],
                          "timer": "start", "timer_display": None, "len_undo": None,
                          "len_undo_stamp": None, "typed_undo": None, "fold": None, "steps": [], "repeat": None}
    # Only a visible task has a card.
    assert a.shown_card(tid(9)) is None
    raw(a, tid(9), "len", 5)
    assert a.shown_card(tid(9)) is None
    # The priority, when `prio` > 0.
    for prio, words in ((3, "High"), (2, "Medium"), (1, "Low"), (0, None)):
        later(a, a.set_priority, t, prio)
        assert card(a, t)["priority"] == words
    raw(a, t, "prio", 4)                        # not allowed: 0 (1.6)
    assert card(a, t)["priority"] is None
    assert PRIORITIES == {3: "High", 2: "Medium", 1: "Low"}
    # The tick control is ticked when `done` is not null.
    later(a, a.press, "tick", t)
    assert card(a, t)["ticked"] is True and card(a, t)["timer"] is None
    later(a, a.press, "untick", t)
    assert card(a, t)["ticked"] is False and card(a, t)["timer"] == "start"
    raw(a, t, "done", 0)                        # a time: ticked
    assert card(a, t)["ticked"] is True
    raw(a, t, "done", False)                    # not allowed: null (1.6)
    assert card(a, t)["ticked"] is False
    # The title is the effective one; the card is in the group or part
    # the lists give it.
    raw(a, t, "title", "Renamed")
    assert card(a, t)["title"] == "Renamed"
    later(a, a.set_length, t, 30)
    assert card(a, t)["len_undo"] == "Changed from no length · Undo"
    later(a, a.put_on_todo, t)
    later(a, a.press, "show_view", "todo")
    assert a.screen()["todo"]["groups"][3] == {"heading": "To-do",
                                               "cards": [a.shown_card(t)],
                                               "create": field("")}
    assert a.shown_card(t)["texts"] == [text("30 min"), text("guess", GREY)]


def test_card_texts(new=Install):
    # covers: 10.7, 4.4, 0.4
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 0)
    assert a.card_texts(t) == [] and a.card_line(t) == ""
    # 1: the start time text, `HH:MM`.
    for start, words in ((570, "09:30"), (0, "00:00"), (1439, "23:59"), (605, "10:05"),
                         (720, "12:00"), (785, "13:05")):
        later(a, a.set_start, t, start)
        assert a.card_texts(t) == [text(words)], start
    assert [start_text(s) for s in (59, 60, 600)] == ["00:59", "01:00", "10:00"]
    later(a, a.set_start, t, None)
    # 2: the length text, when `len` > 0.
    for length, words in ((1, "1 min"), (59, "59 min"), (60, "1 h"), (61, "1 h 1"),
                          (35, "35 min"), (1440, "24 h")):
        later(a, a.set_length, t, length)
        assert texts(a, t)[0] == words, length
    for n in (100, 101, 102):
        sample(a, n, "report", 30)
    later(a, a.set_length, t, 35)
    assert a.card_texts(t) == [text("35 min")]  # usually 30 min: no note
    # 3: the note of 8.4, without its leading "· ".
    later(a, a.set_length, t, 90)
    assert a.card_texts(t) == [text("1 h 30"), text("usually 30 min", AMBER, True)]
    # 4: the step text, "k/n" over the visible steps.
    s1, s2, s3 = (step(a, n, t, "step") for n in (1, 2, 3))
    assert texts(a, t) == ["1 h 30", "usually 30 min", "0/3"]
    later(a, a.tick_step, s2)
    later(a, a.tick_step, s3)
    assert a.card_texts(t)[2] == text("2/3")
    later(a, a.delete_step, s3)
    assert texts(a, t)[2] == "1/2"
    raw(a, s1, "title", "")
    assert texts(a, t)[2] == "1/1"
    # All four, in this order, joined by " · ".
    later(a, a.set_start, t, 570)
    assert a.card_texts(t) == [text("09:30"), text("1 h 30"),
                               text("usually 30 min", AMBER, True), text("1/1")]
    assert a.card_line(t) == "09:30 · 1 h 30 · usually 30 min · 1/1"
    assert card(a, t)["texts"] == a.card_texts(t)
    # Each is there or not on its own.
    later(a, a.set_length, t, 0)
    # 8.4: with no length the note is still there, U being 10 or more away.
    assert a.card_line(t) == "09:30 · usually 30 min · 1/1"
    later(a, a.untick_step, s2)
    later(a, a.delete_step, s2)
    later(a, a.set_length, t, 20)
    raw(a, t, "kept", 30)
    assert a.card_texts(t) == [text("09:30"), text("20 min"),
                               text("usually 30 min", GREY, True)]
    # A step of another task, or of none, does not count.
    other = task(a, 2, "Other", MONDAY, 0)
    step(a, 7, other, "of the other")
    assert texts(a, other) == ["1/1"][:0] + ["0/1"] and len(texts(a, t)) == 3


def test_card_of_a_done_task_and_the_running_card(new=Install):
    # covers: 10.7, 10.3, 10.4, 10.5
    a = install(new)
    for n in (100, 101, 102):
        sample(a, n, "report", 30)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.set_length, t, 90)
    later(a, a.set_start, t, 570)
    step(a, 1, t, "step")
    assert texts(a, t) == ["09:30", "1 h 30", "usually 30 min", "0/1"]
    # The running card: 10.4 gives text 2, and there is no note.
    later(a, a.press, "start_timer", t)
    a.clock.advance(20 * M + 5_000)
    shown = card(a, t)
    assert shown["texts"] == [text("09:30"), text("Now · 1 h 10 left"), text("0/1")]
    assert (shown["timer"], shown["timer_display"]) == ("stop", "69:55")
    assert a.card_line(t) == "09:30 · Now · 1 h 10 left · 0/1"
    a.clock.advance(70 * M)
    assert card(a, t)["texts"][1] == text("Now · time is up")
    assert card(a, t)["timer_display"] == "90:05"
    a.clock.advance(15 * M)
    assert card(a, t)["texts"][1] == text("Now · 15 min over", AMBER)
    # Text 2 is always present on the running card, also without a length.
    other = task(a, 2, "Other", MONDAY, 1)
    assert card(a, other)["texts"] == [] and card(a, other)["timer"] == "start"
    later(a, a.press, "start_timer", other)
    a.clock.advance(3 * M)
    assert card(a, other)["texts"] == [text("Now · 3 min")]
    assert card(a, other)["timer_display"] == "3:00"
    # No other card shows timer state.
    shown = card(a, t)
    assert (shown["timer"], shown["timer_display"]) == ("start", None)
    assert [x["text"] for x in shown["texts"]] == ["09:30", "1 h 30", "usually 30 min", "0/1"]
    # A done task with measured time: 10.5 gives text 2, as one text.
    assert a.measured_minutes(t) == 105
    later(a, a.press, "tick", t)
    shown = card(a, t)
    assert shown["texts"] == [text("09:30"), text("1 h 30 · took 1 h 45"), text("0/1")]
    assert (shown["ticked"], shown["timer"], shown["timer_display"]) == (True, None, None)
    later(a, a.set_length, t, 0)
    assert texts(a, t) == ["09:30", "took 1 h 45", "0/1"]
    # Measured time is shown nowhere else: not on a task that is not done.
    later(a, a.press, "untick", t)
    assert texts(a, t) == ["09:30", "usually 30 min", "0/1"]      # 8.4: len 0, U 30
    later(a, a.press, "stop_timer")
    later(a, a.press, "tick", other)
    assert texts(a, other) == ["took 3 min"]


# ---- 10.7: the task view -----------------------------------------------------

def test_task_view(new=Install):
    # covers: 10.7, 4.3, 3.7
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    other = task(a, 2, "Other", MONDAY, 1)
    later(a, a.set_length, t, 60)
    s2, s1, s3 = (step(a, n, t, "step %d" % n) for n in (2, 1, 3))
    step(a, 9, other, "of the other task")
    gone = step(a, 8, t, "gone")
    later(a, a.delete_step, gone)
    assert a.screen()["task"] is None
    later(a, a.press, "open_task", t)
    later(a, a.tick_step, s1)
    shown = a.screen()["task"]
    # Everything the card shows, and its fields, start time and steps.
    # The task view's card has no fold control and no steps (10.7).
    assert shown == {"card": dict(card(a, t), fold=None),
                     "title": field("Report"), "length": field("60"),
                     "start": None, "has_start_control": True,
                     "has_repeat_control": True, "repeat": None,
                     "steps": [{"step": s2, "title": field("step 2"), "ticked": False,
                                "icon": "task"},
                               {"step": s1, "title": field("step 1"), "ticked": True,
                                "icon": "task"},
                               {"step": s3, "title": field("step 3"), "ticked": False,
                                "icon": "task"}],
                     "create_step": field(""), "typed": None}
    assert shown["card"]["texts"] == [text("1 h"), text("guess", GREY), text("1/3")]
    assert shown["card"]["len_undo"] == "Changed from no length · Undo"
    # The steps are in the order of 4.3.
    later(a, a.press, "move_step", s3, s2)
    assert [x["step"] for x in a.screen()["task"]["steps"]] == [s3, s2, s1]
    # The start time, only when the task is on a day.
    later(a, a.press, "set_start", t, 1085)
    shown = a.screen()["task"]
    assert (shown["start"], shown["has_start_control"]) == (1085, True)
    assert shown["card"]["texts"][0] == text("18:05")
    later(a, a.press, "put_on_todo", t)
    shown = a.screen()["task"]
    assert (shown["start"], shown["has_start_control"]) == (None, False)
    # The timer control and the large timer display.
    later(a, a.press, "start_timer", t)
    a.clock.advance(61_000)
    shown = a.screen()["task"]["card"]
    assert (shown["timer"], shown["timer_display"]) == ("stop", "58:59")
    assert shown["texts"][0] == text("Now · 59 min left")
    # The task view of another task shows none of this.
    later(a, a.press, "show_view", "day")
    later(a, a.press, "open_task", other)
    shown = a.screen()["task"]
    assert shown["card"] == dict(card(a, other), fold=None) and shown["card"]["timer_display"] is None
    assert shown["steps"] == [{"step": sid(9), "title": field("of the other task"),
                               "ticked": False, "icon": "task"}]
    # A task view opens over the To-do view as well.
    later(a, a.press, "show_view", "todo")
    assert a.screen()["task"] is None
    later(a, a.press, "open_task", t)
    shown = a.screen()
    assert shown["view"] == "todo" and shown["task"] is not None
    assert shown["task"]["card"] == dict(shown["todo"]["groups"][3]["cards"][0], fold=None)
    assert shown["task"]["card"]["task"] == t


# ---- the whole screen ---------------------------------------------------------

def plain(value):
    """True when the value is plain data."""
    if type(value) is dict:
        return all(type(k) is str and plain(v) for k, v in value.items())
    if type(value) is list:
        return all(plain(v) for v in value)
    return value is None or type(value) in (str, int, bool)


def scene(new):
    """A Monday with something of everything; the clock ends at 10:00."""
    a = install(new)
    a.clock.jump_to(a.now() - a.now() % DAY + 8 * 60 * M)
    for n in (100, 101, 102):
        sample(a, n, "write report", 20)        # 08:00 to 09:00
    report = task(a, 1, "Write report", MONDAY, 1)
    later(a, a.set_start, report, 570)
    later(a, a.set_priority, report, 3)
    later(a, a.set_icon, report, "code")
    s1 = step(a, 1, report, "outline")
    step(a, 2, report, "draft")
    later(a, a.tick_step, s1)
    call = task(a, 2, "Call the bank", MONDAY, 0)
    big = task(a, 3, "Clear the attic", MONDAY, 2)
    moved = task(a, 4, "Dentist", MONDAY, 3)
    gone = task(a, 5, "Old idea", MONDAY, 3)
    later(a, a.press, "start_timer", call)
    a.clock.jump_to(a.now() - a.now() % DAY + 10 * 60 * M - 12 * M)
    later(a, a.press, "start_timer", call)      # running already: nothing
    # The changes with an Undo are made in the last 10 seconds (7.4).
    a.clock.jump_to(a.now() - a.now() % DAY + 10 * 60 * M - 10)
    later(a, a.set_length, report, 90)
    later(a, a.set_length, call, 30)
    later(a, a.set_length, big, 400)
    later(a, a.put_on_day, moved, TUESDAY, 3)
    later(a, a.delete, gone)
    a.clock.jump_to(a.now() - a.now() % DAY + 10 * 60 * M)
    a.field_changed(create_task(3), "Buy milk")
    return a, report, call, big, moved, gone


def test_the_whole_screen(new=Install):
    # covers: 10.2, 10.7, 5.2, 5.3, 5.4, 7.5, 8.4, 8.5, 0.7, 10.3, 10.4
    a, report, call, big, moved, gone = scene(new)
    before = count(a)
    run = a.own_run()["start"]
    gone_ms = a.now() - run
    assert gone_ms // M == 59                   # started just after 09:00
    left = 30 * M - gone_ms
    assert left < 0
    report_card = {
        "task": report, "icon": "code", "title": "Write report", "ticked": False,
        "priority": "High",
        "texts": [text("09:30"), text("1 h 30"), text("usually 20 min", AMBER, True),
                  text("1/2")],
        "timer": "start", "timer_display": None,
        # 3.2: created with the U of its key, 20 min.
        "len_undo": "Changed from 20 min · Undo",
        "len_undo_stamp": list(a.entry(report, "len")), "typed_undo": None, "fold": "folded", "steps": [], "repeat": None}
    call_card = {
        "task": call, "icon": "task", "title": "Call the bank", "ticked": False,
        "priority": None, "texts": [text("Now · 29 min over", AMBER)],
        "timer": "stop", "timer_display": "%d:%02d" % (gone_ms // M, gone_ms % M // 1000),
        "len_undo": "Changed from no length · Undo",
        "len_undo_stamp": list(a.entry(call, "len")), "typed_undo": None, "fold": None, "steps": [], "repeat": None}
    big_card = {
        "task": big, "icon": "task", "title": "Clear the attic", "ticked": False,
        "priority": None, "texts": [text("6 h 40"), text("guess", GREY)],
        "timer": "start", "timer_display": None,
        "len_undo": "Changed from no length · Undo",
        "len_undo_stamp": list(a.entry(big, "len")), "typed_undo": None, "fold": None, "steps": [], "repeat": None}
    expected = {
        "view": "day", "banner": None, "can_edit": True,
        "day": {
            "day": MONDAY, "weekday": "Monday", "date": "7 December 2026",
            "line": text("40 min over", AMBER, True),
            "moved": undo_line(a, moved, "Moved Dentist to Tuesday · Undo"),
            "next": None,           # 10.10: none while a card runs
            "parts": [
                {"heading": "Anytime", "cards": [call_card], "create": field("")},
                {"heading": "Morning", "cards": [report_card], "create": field("")},
                {"heading": "Afternoon", "cards": [big_card], "create": field("")},
                {"heading": "Evening", "cards": [], "create": field("Buy milk")}]},
        "next_days": [],
        # 10.2: the To-do list beside the day (the To-do view's own test
        # checks what it holds).
        "todo": a._todo_view(), "settings": None,
        "deleted": undo_line(a, gone, "Deleted Old idea · Undo"),
        "task": None, "panel_day": None, "panel": None, "note": None, "question": None,
        "month": None, "add": None,
        # 10.8: the glance, below.
        "glance": None,
        # 6.5: the question comes at T = 60 minutes of the running timer.
        "next_change": run + 60 * M}
    # 10.8: the glance, today and Tuesday; its cards have no fold control
    # and all their visible steps.
    now = {"monday": text("40 min over", AMBER), "start": 570, "big": 400, "dentist": 3}

    def glance():
        report_steps = [{"step": sid(1), "title": "outline", "ticked": True, "icon": "task"},
                        {"step": sid(2), "title": "draft", "ticked": False, "icon": "task"}]
        dentist = {"task": moved, "icon": "task", "title": "Dentist", "ticked": False,
                   "priority": None, "texts": [], "timer": "start", "timer_display": None,
                   "len_undo": None, "len_undo_stamp": None, "typed_undo": None, "fold": None, "steps": [], "repeat": None}
        return {"days": [
            {"day": MONDAY, "weekday": "Monday", "date": "7 December 2026",
             "line": now["monday"],
             "cards": [{"card": dict(call_card), "part": 0, "start": None, "len": 30},
                       {"card": dict(report_card, fold=None, steps=report_steps),
                        "part": 1, "start": now["start"], "len": 90},
                       {"card": dict(big_card), "part": 2, "start": None, "len": now["big"]}]},
            {"day": TUESDAY, "weekday": "Tuesday", "date": "8 December 2026",
             "line": text("8 h free"),
             "cards": [{"card": dentist, "part": now["dentist"], "start": None, "len": 0}]}],
            "running": dict(call_card), "run_start": run, "next": None}

    expected["glance"] = glance()
    if not isinstance(a, App):
        assert a.screen() == expected
    shown = a.screen()
    assert shown == expected
    # Plain data, the same at every asking, and asking changes nothing.
    assert plain(shown) and json.loads(json.dumps(shown)) == shown
    assert a.screen() == shown and count(a) == before

    # The panel, on top.
    later(a, a.press, "open_panel")
    panel = [{"task": big, "title": "Clear the attic", "length": "6 h 40",
              "lines": [text("Monday then has 6 h free")], "primary": True}]
    assert a.screen() == dict(expected, panel=panel, panel_day=MONDAY)
    later(a, a.set_length, big, 500)
    later(a, a.put_on_day, moved, TUESDAY, 1)
    big_card["texts"][0] = text("8 h 20")
    big_card["len_undo"] = "Changed from 6 h 40 · Undo"
    big_card["len_undo_stamp"] = list(a.entry(big, "len"))
    expected["day"]["line"] = text("2 h 20 over", AMBER, True)
    expected["day"]["moved"] = None             # a change within the day: no offer
    panel = [{"task": big, "title": "Clear the attic", "length": "8 h 20",
              "lines": [text("Monday then has 6 h free"),
                        text("Tuesday would be 20 min over", AMBER)],
              "primary": False},
             {"task": report, "title": "Write report", "length": "1 h 30",
              "lines": [text("Monday is still 50 min over", AMBER)], "primary": False}]
    later(a, a.set_start, report, None)
    report_card["texts"] = report_card["texts"][1:]
    now.update(monday=text("2 h 20 over", AMBER), start=None, big=500, dentist=1)
    expected["glance"] = glance()
    assert a.screen() == dict(expected, panel=panel, panel_day=MONDAY)

    # The task view with a note opened in it, and a dirty field.
    later(a, a.press, "open_task", report)
    later(a, a.press, "open_note", report, True)
    a.field_changed(TITLE, "Write the report")
    task_view = {"card": dict(report_card, fold=None), "title": field("Write the report"),
                 "length": field("90"), "start": None, "has_start_control": True,
                 "has_repeat_control": True, "repeat": None,
                 "steps": [{"step": sid(1), "title": field("outline"), "ticked": True,
                            "icon": "task"},
                           {"step": sid(2), "title": field("draft"), "ticked": False,
                            "icon": "task"}],
                 "create_step": field(""), "typed": None}
    # 8.6: Monday is 2 h 20 over; "Use 20 min" takes 1 h 10 off.
    note = {"task": report, "use": "Use 20 min", "keep": "Keep 1 h 30", "minutes": 20,
            "lines": [text("Last three times: 20 min \u00b7 20 min \u00b7 20 min", GREY),
                      text("Monday would be 1 h 10 over", AMBER)]}
    assert a.screen() == dict(expected, task=task_view, note=note)

    # The Deleted line shows in every view (7.5): seen in copies, while it is
    # on offer (7.4: 10 seconds).  An App is not copied so (its fakes are).
    for view in ("todo", "settings") if not isinstance(a, App) else ():
        other = a.clone()
        other.press("show_view", view)
        assert other.screen()["deleted"] == expected["deleted"] is not None

    # The question of 6.5, in every view.
    a.clock.advance(M)
    call_card["texts"] = [text("Now · 30 min over", AMBER)]
    call_card["timer_display"] = "%d:%02d" % (gone_ms // M + 1, gone_ms % M // 1000)
    question = {"text": "Did you forget this timer?", "minutes_spent": field("")}
    expected["next_change"] = None              # it has come
    # A minute on, the Undo offers are gone (7.4: 10 seconds).
    for card in (report_card, call_card, big_card):
        card["len_undo"] = card["len_undo_stamp"] = None
    expected["day"]["moved"] = expected["deleted"] = None
    task_view["card"] = dict(report_card, fold=None)
    expected["glance"] = glance()
    assert a.screen() == dict(expected, task=task_view, note=note, question=question)
    later(a, a.press, "show_view", "todo")
    todo = {"moved": None,
            # 4.1: the four priority groups, each with its input, always;
            # ticked today, so in "Done", the last ticked first.
            "groups": [{"heading": h, "cards": [], "create": field("")}
                       for h in ("High", "Medium", "Low", "To-do")]
            + [{"heading": "Done", "create": None, "cards": [
                {"task": tid(n), "icon": "task", "title": "write report", "ticked": True,
                 # 3.2: the third is created with the U of the first two.
                 "priority": None, "texts": [text(("20 min · " if n == 102 else "")
                                                  + "took 20 min")], "timer": None,
                 "timer_display": None, "len_undo": None, "len_undo_stamp": None,
                 "typed_undo": None, "fold": None, "steps": [], "repeat": None}
                for n in (102, 101, 100)]}],
            # 4.5: the report on today has one of its two steps done.
            "suggested": [{"title": "draft", "icon": "code",
                           "reason": "Next step of Write the report", "added": False}]}
    report_card["title"] = "Write the report"   # committed on the way (0.7): a new key
    report_card["texts"] = [text("1 h 30"), text("guess", GREY), text("1/2")]
    expected["glance"] = glance()
    assert a.screen() == dict(expected, day=None, next_days=None, view="todo", todo=todo,
                              question=question)
    later(a, a.press, "show_view", "settings")
    settings = {"budgets": [field("480")] * 7,
                "folder": "/private/logs" if isinstance(a, App) else None,
                "folder_error": None, "damaged": None, "clock_warning": None,
                # 1.15: no name given, no other device, no copy.
                "this_device": "This device: " + a.id[:8], "devices": [],
                "conflict_copies": None}
    assert a.screen() == dict(expected, day=None, next_days=None, todo=None, view="settings",
                              settings=settings, question=question)
    assert a.value(report, "title") == "Write the report"   # committed on the way


# ---- the lines of section 1 in Settings, and the end of the app ---------------

def test_settings_lines(new=App):
    # covers: 10.2, 1.9, 1.14
    a = install(new)
    later(a, a.press, "show_view", "settings")
    shown = a.screen()["settings"]
    assert shown == {"budgets": [field("480")] * 7, "folder": "/private/logs",
                     "folder_error": None, "damaged": None, "clock_warning": None,
                     "this_device": "This device: " + a.id[:8], "devices": [],
                     "conflict_copies": None}
    # The budgets, Monday first.
    later(a, a.change_budget, 0, 60)
    later(a, a.change_budget, 6, 0)
    assert [b["content"] for b in a.screen()["settings"]["budgets"]] == \
        ["60", "480", "480", "480", "480", "480", "0"]
    # 1.9: the damaged lines of the pass that started from an empty cache.
    a.private.delete_cache()
    a.disk.folders[a.folder_path].files[OTHER + ".log"] = bytearray(b"junk\n")
    a.private.release_lock()
    a = type(a)(a.clock, a.rng, a.private, a.disk)
    later(a, a.press, "show_view", "settings")
    assert a.screen()["settings"]["damaged"] == "1 damaged line skipped"
    # 1.14: a line from a clock far ahead.
    deliver(a, write_line(a.now() + 600_001, 0, OTHER, [("x", "y", 1)]))
    assert a.screen()["settings"]["clock_warning"] == "A device clock looks wrong"
    a.clock.advance(1)
    assert a.screen()["settings"]["clock_warning"] is None
    # The folder is shown as its path.
    a.disk.create("/elsewhere/waypoint")
    assert a.press("change_folder", "/elsewhere/waypoint") == "restart"
    a.private.release_lock()
    a = type(a)(a.clock, a.rng, a.private, a.disk)
    later(a, a.press, "show_view", "settings")
    assert a.screen()["settings"]["folder"] == "/elsewhere/waypoint"
    # None of these lines is in another view.
    later(a, a.press, "show_view", "todo")
    assert a.screen()["settings"] is None


def test_screen_when_the_app_has_ended(new=App):
    # covers: 1.9, 1.13
    d = Device(new)
    first = d.start()
    assert first.screen()["view"] == "day"
    second = new(d.clock, d.rng, d.private, d.disk)     # the lock is held
    assert second.screen() == {"exit": "already running"}
    second.press("show_view", "todo")
    second.field_changed(create_task(0), "x")
    assert second.screen() == {"exit": "already running"}
    assert first.screen()["view"] == "day"
    d.private.fail_cache = 1000
    first.disk.folders[first.folder_path].files[OTHER + ".log"] = bytearray(
        write_line(5, 0, OTHER, [("x", "y", 1)]))
    first.read_pass()
    assert first.screen() == {"exit": "Cannot open local data"}


TESTS = [test_icons, test_card, test_card_texts,
         test_card_of_a_done_task_and_the_running_card, test_task_view,
         test_the_whole_screen]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 10.6, 10.7
    test(App)


# ---- planted bugs (STYLE.md TEST-5) ----------------------------------------

def cards_with(change):
    """A plant that changes every card shown."""
    class Planted(Install):
        def shown_card(self, task, in_view=True):
            shown = super().shown_card(task, in_view)
            if shown is not None:
                change(self, shown)
            return shown
    return Planted


def named(name, cls):
    return type(name, (cls,), {})


def _no_people(a, shown):
    if shown["icon"] == "people":
        shown["icon"] = "task"


def _capital(a, shown):
    shown["icon"] = shown["icon"].capitalize()


def _zero_priority(a, shown):
    shown["priority"] = shown["priority"] or "No priority"


def _priority_number(a, shown):
    prio = a.value(shown["task"], "prio")
    shown["priority"] = str(prio) if prio else None


def _ticked_by_truth(a, shown):
    shown["ticked"] = bool(a.value(shown["task"], "done"))


def _display_everywhere(a, shown):
    shown["timer_display"] = a.timer_display(a.running_card())


def _control_on_done(a, shown):
    shown["timer"] = shown["timer"] or "start"


def _no_len_undo(a, shown):
    shown["len_undo"] = None


def _stored_title(a, shown):
    shown["title"] = shown["title"].upper()


LastIconMissing = named("LastIconMissing", cards_with(_no_people))
IconNamesCapitalised = named("IconNamesCapitalised", cards_with(_capital))
PriorityShownForZero = named("PriorityShownForZero", cards_with(_zero_priority))
PriorityAsANumber = named("PriorityAsANumber", cards_with(_priority_number))
TickedOnlyWhenDoneIsNotZero = named("TickedOnlyWhenDoneIsNotZero",
                                    cards_with(_ticked_by_truth))
TimerDisplayOnEveryCard = named("TimerDisplayOnEveryCard", cards_with(_display_everywhere))
TimerControlOnADoneCard = named("TimerControlOnADoneCard", cards_with(_control_on_done))
NoLenUndoOnTheCard = named("NoLenUndoOnTheCard", cards_with(_no_len_undo))
TitleInCapitals = named("TitleInCapitals", cards_with(_stored_title))


class CardForATaskThatIsNotVisible(Install):
    def visible(self, item):
        return True


class _Texts(Install):
    """The texts of a card, changed by `change(texts, task)`."""

    def change(self, texts, task):
        raise NotImplementedError

    def card_texts(self, task, typed=True):
        texts = super().card_texts(task, typed)
        changed = self.change(texts, task)
        return texts if changed is None else changed


class StartTextWithoutALeadingZero(_Texts):
    def change(self, texts, task):
        start = self.card(task)["start"]
        if start is not None:
            texts[0] = text("%d:%02d" % (start // 60, start % 60))


class StartTextOnATwelveHourClock(_Texts):
    def change(self, texts, task):
        start = self.card(task)["start"]
        if start is not None:
            texts[0] = text("%02d:%02d" % ((start // 60 - 1) % 12 + 1, start % 60))


class LengthBeforeTheStartTime(_Texts):
    def change(self, texts, task):
        if self.card(task)["start"] is not None and len(texts) > 1:
            texts[0], texts[1] = texts[1], texts[0]


class StepTextBeforeTheNote(_Texts):
    def change(self, texts, task):
        if self.steps(task) and self.card_note(task) is not None:
            texts[-1], texts[-2] = texts[-2], texts[-1]


class StepTextOnlyWhenAStepIsTicked(_Texts):
    def change(self, texts, task):
        if texts and texts[-1]["text"].startswith("0/"):
            del texts[-1]


class StepTextWithSpaces(_Texts):
    def change(self, texts, task):
        if self.steps(task):
            texts[-1] = text(texts[-1]["text"].replace("/", " / "))


class StepTextOfAllSteps(_Texts):
    def change(self, texts, task):
        every = [s for s in self.items("step") if self.value(s, "task") == task] \
            if hasattr(self, "items") else []
        if self.steps(task):
            done = sum(1 for s in self.steps(task) if self.value(s, "done"))
            texts[-1] = text("%d/%d" % (done, max(len(every), len(self.steps(task)) + 1)))


class StepTextCountsTheStepsLeft(_Texts):
    def change(self, texts, task):
        steps = self.steps(task)
        if steps:
            done = sum(1 for s in steps if self.value(s, "done"))
            texts[-1] = text("%d/%d" % (len(steps) - done, len(steps)))


class NoteNotTappable(_Texts):
    def change(self, texts, task):
        return [dict(t, tappable=False) for t in texts]


class NoteInPlainColour(_Texts):
    def change(self, texts, task):
        return [dict(t, colour=PLAIN) if t["text"].startswith("usually") else t
                for t in texts]


class NoteWithItsLeadingDot(_Texts):
    def change(self, texts, task):
        return [dict(t, text="· " + t["text"]) if t["text"].startswith(("usually", "guess"))
                else t for t in texts]


class NoteOnTheRunningCard(Install):
    def card_note(self, task):
        return self.note(task)


class LengthTextOnTheRunningCard(_Texts):
    def change(self, texts, task):
        if task == self.running_card() and self.card(task)["len"] is not None:
            at = 1 if self.card(task)["start"] is not None else 0
            texts.insert(at, text(items.minutes_text(self.card(task)["len"])))


class NoTextOnARunningCardWithoutLength(_Texts):
    def change(self, texts, task):
        if task == self.running_card() and self.card(task)["len"] is None:
            return [t for t in texts if not t["text"].startswith("Now")]


class RunningTextNeverAmber(_Texts):
    def change(self, texts, task):
        return [dict(t, colour=PLAIN) if t["text"].startswith("Now") else t for t in texts]


class RunningTextAlwaysAmber(_Texts):
    def change(self, texts, task):
        return [dict(t, colour=AMBER) if t["text"].startswith("Now") else t for t in texts]


class TookAsASeparateText(_Texts):
    def change(self, texts, task):
        out = []
        for t in texts:
            out.extend(text(part) for part in t["text"].split(" · ")) \
                if "took" in t["text"] else out.append(t)
        return out


class NoTookText(_Texts):
    def change(self, texts, task):
        return [dict(t, text=t["text"].split(" · took")[0]) for t in texts
                if not t["text"].startswith("took")]


class LengthTextInMinutes(_Texts):
    def change(self, texts, task):
        length = self.card(task)["len"]
        if length is not None:
            return [text("%d min" % length) if t["text"] == items.minutes_text(length) else t
                    for t in texts]


class JoinedByCommas(Install):
    def card_line(self, task):
        return ", ".join(t["text"] for t in self.card_texts(task))


class JoinedWithoutSpaces(Install):
    def card_line(self, task):
        return "·".join(t["text"] for t in self.card_texts(task))


class _TaskView(Install):
    def change(self, shown):
        raise NotImplementedError

    def _task_view(self):
        shown = super()._task_view()
        self.change(shown)
        return shown


class StepsInTheOrderOfTheirIds(_TaskView):
    def change(self, shown):
        shown["steps"].sort(key=lambda s: s["step"])


class StepsOfEveryTask(_TaskView):
    def change(self, shown):
        for task in self.day_tasks(MONDAY) if hasattr(self, "day_tasks") else ():
            pass
        other = [t for part in self.day_parts(self.ui.day) for t in part if t != self.ui.task]
        for t in other:
            shown["steps"] += [{"step": s, "title": self.field(step_title(s)),
                                "ticked": self.value(s, "done"), "icon": self.value(s, "icon")}
                               for s in self.steps(t)]


class StartControlForATaskOnTheTodoList(_TaskView):
    def change(self, shown):
        shown["has_start_control"] = True


class NoStartTimeInTheTaskView(_TaskView):
    def change(self, shown):
        shown["start"] = None


class StepsShownUnticked(_TaskView):
    def change(self, shown):
        for s in shown["steps"]:
            s["ticked"] = False


class TaskViewWithoutTheTimer(_TaskView):
    def change(self, shown):
        shown["card"] = dict(shown["card"], timer=None, timer_display=None)


class TaskViewWithoutTheTexts(_TaskView):
    def change(self, shown):
        shown["card"] = dict(shown["card"], texts=[])


class TaskViewWithoutTheLenUndo(_TaskView):
    def change(self, shown):
        shown["card"] = dict(shown["card"], len_undo=None)


class TaskViewOnlyInTheDayView(Install):
    def screen(self):
        shown = super().screen()
        if shown.get("view") != "day":
            shown["task"] = None
        return shown


class _Whole(Install):
    def change(self, shown):
        raise NotImplementedError

    def screen(self):
        shown = super().screen()
        if "exit" not in shown:
            self.change(shown)
        return shown


class PartsAsATuple(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["parts"] = tuple(shown["day"]["parts"])


class TextsAsObjects(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["line"] = _Line(shown["day"]["line"])


class _Line(dict):
    """Equal to the dict it was made from, and no plain data."""


class AskingMakesAnEdit(Install):
    def screen(self):
        if self.exit is None and not self.unavailable:
            self.edit(self.now(), [(tid(999), "icon", "mail")])
        return super().screen()


class ScreenDiffersFromAskingToAsking(_Whole):
    def change(self, shown):
        self.__dict__["_asked"] = self.__dict__.get("_asked", 0) + 1
        if self._asked % 2 == 0 and shown["day"]:
            shown["day"]["date"] += " "


class TodoUnderTheDayView(_Whole):
    def change(self, shown):
        shown["todo"] = shown["todo"] or self._todo_view()


class QuestionOnlyInTheDayView(_Whole):
    def change(self, shown):
        if shown["view"] != "day":
            shown["question"] = None


class QuestionWithoutItsField(_Whole):
    def change(self, shown):
        if shown["question"]:
            del shown["question"]["minutes_spent"]


class QuestionInOtherWords(_Whole):
    def change(self, shown):
        if shown["question"]:
            shown["question"]["text"] = "Still working?"


class DeletedLineOnlyInTheDay(_Whole):
    def change(self, shown):
        if shown["view"] != "day":
            shown["deleted"] = None


class PanelLinesAllAmber(_Whole):
    def change(self, shown):
        for offer in shown["panel"] or ():
            offer["lines"] = [dict(line, colour=AMBER) for line in offer["lines"]]


class PanelLinesAllPlain(_Whole):
    def change(self, shown):
        for offer in shown["panel"] or ():
            offer["lines"] = [dict(line, colour=PLAIN) for line in offer["lines"]]


class EveryOfferPrimary(_Whole):
    def change(self, shown):
        for offer in shown["panel"] or ():
            offer["primary"] = True


class NoOfferPrimary(_Whole):
    def change(self, shown):
        for offer in shown["panel"] or ():
            offer["primary"] = False


class PanelWithoutTheLength(_Whole):
    def change(self, shown):
        for offer in shown["panel"] or ():
            offer["length"] = ""


class PanelInReverse(_Whole):
    def change(self, shown):
        if shown["panel"]:
            shown["panel"].reverse()


class KeepShowsTheUsualLength(_Whole):
    def change(self, shown):
        if shown["note"]:
            shown["note"]["keep"] = "Keep" + shown["note"]["use"][3:]


class UseShowsTheLengthOfTheTask(_Whole):
    def change(self, shown):
        if shown["note"]:
            shown["note"]["use"] = "Use" + shown["note"]["keep"][4:]


class NoteWithoutItsTask(_Whole):
    def change(self, shown):
        if shown["note"]:
            shown["note"]["task"] = None


class DateWithALeadingZero(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["date"] = "0" + shown["day"]["date"]


class MonthShortened(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["date"] = shown["day"]["date"].replace("December", "Dec")


class WeekdayShortened(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["weekday"] = shown["day"]["weekday"][:3]


class PartHeadingsInCapitals(_Whole):
    def change(self, shown):
        for part in (shown["day"] or {}).get("parts", ()):
            part["heading"] = part["heading"].upper()


class AnytimeLast(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["parts"].append(shown["day"]["parts"].pop(0))


class OneCreateFieldForTheDay(_Whole):
    def change(self, shown):
        for part in (shown["day"] or {}).get("parts", ()):
            part["create"] = self.field(create_task(0))


class DirtyFieldsShownAsStored(_Whole):
    def change(self, shown):
        if shown["task"]:
            shown["task"]["title"]["content"] = self.value(self.ui.task, "title")


class DayLineNotTappable(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["line"]["tappable"] = False


class DayLineNeverAmber(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["line"]["colour"] = PLAIN


class NoMovedLine(_Whole):
    def change(self, shown):
        if shown["day"]:
            shown["day"]["moved"] = None


class NoDeletedLine(_Whole):
    def change(self, shown):
        shown["deleted"] = None


class EmptyGroupsInTheTodoView(_Whole):
    def change(self, shown):
        if shown["todo"]:
            shown["todo"]["groups"].insert(0, {"heading": "High", "cards": []})


class BudgetsInHours(_Whole):
    def change(self, shown):
        for b in (shown["settings"] or {}).get("budgets", ()):
            b["content"] = str(int(b["content"]) // 60)


class SundayFirst(App):
    def _settings(self):
        shown = super()._settings()
        shown["budgets"].insert(0, shown["budgets"].pop())
        return shown


class FolderShownByItsName(App):
    def _settings(self):
        shown = super()._settings()
        shown["folder"] = shown["folder"].rsplit("/", 1)[1]
        return shown


class NoDamagedLineInSettings(App):
    def _settings(self):
        return dict(super()._settings(), damaged=None)


class NoClockWarningInSettings(App):
    def _settings(self):
        return dict(super()._settings(), clock_warning=None)


class ClockWarningStays(App):
    def _settings(self):
        shown = super()._settings()
        if shown["clock_warning"]:
            self.__dict__["_warned"] = shown["clock_warning"]
        return dict(shown, clock_warning=self.__dict__.get("_warned"))


class SettingsLinesInEveryView(App):
    def screen(self):
        shown = super().screen()
        if "exit" not in shown:
            shown["settings"] = shown["settings"] or self._settings()
        return shown


class NothingAfterTheEnd(App):
    def screen(self):
        return None if self.exit is not None else super().screen()


class AlreadyRunningShowsAMessage(App):
    def screen(self):
        shown = super().screen()
        if shown == {"exit": "already running"}:
            shown["message"] = "Waypoint is already running"
        return shown


class TheSecondProcessShowsTheDay(App):
    def screen(self):
        if self.exit == "already running":
            return {"view": "day"}
        return super().screen()


class NoLocalDataInOtherWords(App):
    def screen(self):
        shown = super().screen()
        if shown.get("exit") == "Cannot open local data":
            shown["exit"] = "Cannot open the cache"
        return shown


PLANTED = [
    (LastIconMissing, test_icons),
    (IconNamesCapitalised, test_icons),
    (TaskViewWithoutTheLenUndo, test_task_view),
    (PriorityShownForZero, test_card),
    (PriorityAsANumber, test_card),
    (TickedOnlyWhenDoneIsNotZero, test_card),
    (TimerControlOnADoneCard, test_card),
    (NoLenUndoOnTheCard, test_card),
    (TitleInCapitals, test_card),
    (CardForATaskThatIsNotVisible, test_card),
    (StartTextWithoutALeadingZero, test_card_texts),
    (StartTextOnATwelveHourClock, test_card_texts),
    (LengthBeforeTheStartTime, test_card_texts),
    (StepTextBeforeTheNote, test_card_texts),
    (StepTextOnlyWhenAStepIsTicked, test_card_texts),
    (StepTextWithSpaces, test_card_texts),
    (StepTextOfAllSteps, test_card_texts),
    (StepTextCountsTheStepsLeft, test_card_texts),
    (NoteNotTappable, test_card_texts),
    (NoteInPlainColour, test_card_texts),
    (NoteWithItsLeadingDot, test_card_texts),
    (LengthTextInMinutes, test_card_texts),
    (JoinedByCommas, test_card_texts),
    (JoinedWithoutSpaces, test_card_texts),
    (NoteOnTheRunningCard, test_card_of_a_done_task_and_the_running_card),
    (LengthTextOnTheRunningCard, test_card_of_a_done_task_and_the_running_card),
    (NoTextOnARunningCardWithoutLength, test_card_of_a_done_task_and_the_running_card),
    (RunningTextNeverAmber, test_card_of_a_done_task_and_the_running_card),
    (RunningTextAlwaysAmber, test_card_of_a_done_task_and_the_running_card),
    (TookAsASeparateText, test_card_of_a_done_task_and_the_running_card),
    (NoTookText, test_card_of_a_done_task_and_the_running_card),
    (TimerDisplayOnEveryCard, test_card_of_a_done_task_and_the_running_card),
    (TimerControlOnADoneCard, test_card_of_a_done_task_and_the_running_card),
    (StepsInTheOrderOfTheirIds, test_task_view),
    (StepsOfEveryTask, test_task_view),
    (StartControlForATaskOnTheTodoList, test_task_view),
    (NoStartTimeInTheTaskView, test_task_view),
    (StepsShownUnticked, test_task_view),
    (TaskViewWithoutTheTimer, test_task_view),
    (TaskViewWithoutTheTexts, test_task_view),
    (TimerDisplayOnEveryCard, test_task_view),
    (TaskViewOnlyInTheDayView, test_task_view),
    (PartsAsATuple, test_the_whole_screen),
    (TextsAsObjects, test_the_whole_screen),
    (AskingMakesAnEdit, test_the_whole_screen),
    (ScreenDiffersFromAskingToAsking, test_the_whole_screen),
    (TodoUnderTheDayView, test_the_whole_screen),
    (QuestionOnlyInTheDayView, test_the_whole_screen),
    (QuestionWithoutItsField, test_the_whole_screen),
    (QuestionInOtherWords, test_the_whole_screen),
    (DeletedLineOnlyInTheDay, test_the_whole_screen),
    (PanelLinesAllAmber, test_the_whole_screen),
    (PanelLinesAllPlain, test_the_whole_screen),
    (EveryOfferPrimary, test_the_whole_screen),
    (NoOfferPrimary, test_the_whole_screen),
    (PanelWithoutTheLength, test_the_whole_screen),
    (PanelInReverse, test_the_whole_screen),
    (KeepShowsTheUsualLength, test_the_whole_screen),
    (UseShowsTheLengthOfTheTask, test_the_whole_screen),
    (NoteWithoutItsTask, test_the_whole_screen),
    (DateWithALeadingZero, test_the_whole_screen),
    (MonthShortened, test_the_whole_screen),
    (WeekdayShortened, test_the_whole_screen),
    (PartHeadingsInCapitals, test_the_whole_screen),
    (AnytimeLast, test_the_whole_screen),
    (OneCreateFieldForTheDay, test_the_whole_screen),
    (DirtyFieldsShownAsStored, test_the_whole_screen),
    (DayLineNotTappable, test_the_whole_screen),
    (DayLineNeverAmber, test_the_whole_screen),
    (NoMovedLine, test_the_whole_screen),
    (NoDeletedLine, test_the_whole_screen),
    (EmptyGroupsInTheTodoView, test_the_whole_screen),
    (BudgetsInHours, test_the_whole_screen),
    (NoteOnTheRunningCard, test_the_whole_screen),
    (StepTextBeforeTheNote, test_the_whole_screen),
    (SundayFirst, test_settings_lines),
    (FolderShownByItsName, test_settings_lines),
    (NoDamagedLineInSettings, test_settings_lines),
    (NoClockWarningInSettings, test_settings_lines),
    (ClockWarningStays, test_settings_lines),
    (SettingsLinesInEveryView, test_settings_lines),
    (NothingAfterTheEnd, test_screen_when_the_app_has_ended),
    (AlreadyRunningShowsAMessage, test_screen_when_the_app_has_ended),
    (TheSecondProcessShowsTheDay, test_screen_when_the_app_has_ended),
    (NoLocalDataInOtherWords, test_screen_when_the_app_has_ended),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 10.6, 10.7, 10.2, 1.9, 1.13
    with pytest.raises(AssertionError):
        test(planted)
