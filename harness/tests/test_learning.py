"""Learning beyond the timer on the reference: a "usually" from two samples
(SPEC.md 8.2, 8.3, 8.6, and with them 3.2), time entered after the fact
(6.6, 2.3, 6.1, 7.1-7.5, 10.5, 10.7, 0.1, 0.7) and the next task that skips
later starts (10.10); docs/PLAN.md "Learning beyond the timer (edge batch 2)".

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.fields import TYPED_MINUTES
from harness.reference.install import Install
from harness.reference.line import write_line
from harness.reference.storage import App
from harness.reference.usually import GREY, round_usual
from harness.tests.lists_kit import (
    MONDAY, TUESDAY, count, install, last, later, raw, task, tid)
from harness.tests.screen_kit import DAY, M, deliver, sample
from harness.tests.storage_kit import ID, OTHER

HOW_LONG = {"text": "how long?", "colour": GREY, "tappable": False}


def gid(n):
    return "g%016x" % n


# ---- 8.2, 8.3, 8.6: two samples ----------------------------------------------------------

def test_two_samples_give_a_usual(new=Install):
    # covers: 8.2, 8.3
    a = install(new)
    x = task(a, 1, "Report")
    assert a.usually(x) is None
    s1 = sample(a, 10, "report", 30)
    # One sample: no "usually".
    assert a.samples(x) == [s1] and a.usually(x) is None and a.note(x) is None
    s2 = sample(a, 11, "REPORT", 52)
    # Two: the greater, rounded as 8.3 says (52 + 2 = 54, down to 50).
    assert a.samples(x) == [s2, s1] and a.usually(x) == 50
    assert a.note(x) == {"text": "usually 50 min", "colour": "amber", "tappable": True}
    # The greater whatever the order of `done`.
    b = install(new)
    y = task(b, 1, "Report")
    sample(b, 10, "report", 52)
    sample(b, 11, "report", 30)
    assert b.usually(y) == 50
    # Three: the middle one, not the greater.
    s3 = sample(a, 12, "report", 10)
    assert a.samples(x) == [s3, s2, s1] and a.usually(x) == 30
    # Four: the newest three.
    sample(a, 13, "report", 90)
    assert a.usually(x) == 50
    assert round_usual(1) == 5


def test_the_note_lines_with_two_samples(new=Install):
    # covers: 8.6, 8.5
    a = install(new)
    x = task(a, 1, "Report", MONDAY, 1)
    sample(a, 10, "report", 30)
    sample(a, 11, "report", 61)
    later(a, a.press, "open_note", x)
    note = a.screen()["note"]
    assert note["use"] == "Use 1 h" and note["minutes"] == 60
    assert [t["text"] for t in note["lines"]] == [
        "Last two times: 1 h 1 · 30 min", "Monday would have 7 h free"]
    sample(a, 12, "report", 5)
    later(a, a.press, "close_note", x)
    later(a, a.press, "open_note", x)
    assert a.screen()["note"]["lines"][0]["text"] == \
        "Last three times: 5 min · 1 h 1 · 30 min"


def test_create_with_two_samples(new=Install):
    # covers: 3.2, 8.2, 8.3
    a = install(new)
    sample(a, 10, "report", 30)
    t = task(a, 1, "Report", MONDAY, 1)
    assert a.value(t, "len") == 0
    sample(a, 11, "report", 44)
    u = task(a, 2, "Report", MONDAY, 1)
    assert a.value(u, "len") == 45 and last(a)[-1] == (u, "len", 45)


# ---- 6.6: time entered after the fact ---------------------------------------------------

def card_of(a, t):
    shown = a.screen()
    days = [shown["day"]] + (shown["next_days"] or []) if shown["day"] else []
    found = [c for day in days for part in day["parts"] for c in part["cards"] if c["task"] == t]
    found += [c for g in (shown["todo"] or {"groups": []})["groups"] for c in g["cards"]
              if c["task"] == t]
    return found[0] if found else None


def typed_view(a):
    view = a.screen()["task"]
    return None if view is None else view["typed"]


def ticked(new):
    """An install with a task on Monday, ticked at a.now(); its task view open."""
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.tick, t)
    later(a, a.press, "open_task", t)
    return a, t


def save(a, t, content):
    a.clock.advance(1)
    a.field_changed(TYPED_MINUTES, content)
    a.clock.advance(1)
    a.press("save_typed_minutes", t)


def test_untimed_today(new=Install):
    # covers: 6.6, 10.5, 10.7
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.set_length, t, 20)
    assert not a.untimed_today(t) and [x["text"] for x in card_of(a, t)["texts"]] == [
        "20 min", "guess"]
    later(a, a.tick, t)
    done = a.value(t, "done")
    assert a.untimed_today(t)
    # Text 5 of the card, after the others; not in the task view's texts.
    assert [x["text"] for x in card_of(a, t)["texts"]] == ["20 min", "how long?"]
    assert card_of(a, t)["texts"][-1] == HOW_LONG
    later(a, a.press, "open_task", t)
    assert a.screen()["task"]["card"]["texts"] == [{"text": "20 min", "colour": "plain",
                                                    "tappable": False}]
    assert typed_view(a) == {"text": "How long did it take?",
                             "minutes": {"content": "", "enabled": True}, "done": done}
    # The glance's card is a card: it has text 5.
    glance = a.screen()["glance"]["days"][0]["cards"][0]["card"]
    assert glance["texts"][-1] == HOW_LONG
    # A typed segment that is not allowed (2.3: only "typed": true) is no segment.
    raw(a, gid(7), "seg", {"task": t, "by": OTHER, "start": done - 5 * M, "end": done,
                           "typed": False})
    assert a.untimed_today(t) and a.measured_minutes(t) == 0
    # A segment of any install, typed or not, makes it timed.
    raw(a, gid(8), "seg", {"task": t, "by": OTHER, "start": done - 5 * M, "end": done})
    assert not a.untimed_today(t) and typed_view(a) is None
    assert card_of(a, t)["texts"][-1]["text"] == "20 min · took 5 min"
    raw(a, gid(8), "seg", None)
    assert a.untimed_today(t)
    # Done before today: not untimed (the start of today is 00:00 UTC here).
    raw(a, t, "done", a.today_start() - 1)
    assert not a.untimed_today(t) and card_of(a, t)["texts"] == [{"text": "20 min",
                                                                  "colour": "plain",
                                                                  "tappable": False}]
    raw(a, t, "done", a.today_start())
    assert a.untimed_today(t)
    # A `done` that is not allowed is null (1.6): not done, not untimed.
    raw(a, t, "done", "today")
    assert not a.untimed_today(t) and typed_view(a) is None
    raw(a, t, "done", True)
    assert not a.untimed_today(t)
    raw(a, t, "done", a.now())
    assert a.untimed_today(t)
    # Not visible.
    raw(a, t, "deleted", True)
    assert not a.untimed_today(t)


def test_not_untimed_while_it_is_the_task_of_the_run(new=Install):
    # covers: 6.6, 6.3
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    later(a, a.start_timer, t)
    # Done on another device; this install's run still names it (with a
    # folder 6.3 rule 1 ends it after the read pass and writes a segment).
    raw(a, t, "done", a.now())
    assert not a.untimed_today(t)
    assert "how long?" not in [x["text"] for x in card_of(a, t)["texts"]]


def test_save_writes_a_typed_segment(new=Install):
    # covers: 6.6, 0.7, 2.3, 6.4, 10.5
    a, t = ticked(new)
    done = a.value(t, "done")
    a.clock.advance(1)
    a.field_changed(TYPED_MINUTES, "3o")
    # A number field; never prefilled; Enter does nothing.
    assert typed_view(a)["minutes"]["content"] == "3"
    a.field_changed(TYPED_MINUTES, "35")
    n = count(a)
    later(a, a.field_enter, TYPED_MINUTES)
    assert count(a) == n and typed_view(a)["minutes"]["content"] == "35"
    a.rng.force((9).to_bytes(8, "big"))
    later(a, a.press, "save_typed_minutes", t)
    assert count(a) == n + 1
    assert last(a) == [(gid(9), "seg", {"task": t, "by": ID, "start": done - 35 * M,
                                         "end": done, "typed": True})]
    assert a.measured_minutes(t) == 35 and not a.untimed_today(t)
    view = a.screen()["task"]
    assert view["typed"] is None and view["card"]["texts"][-1]["text"] == "took 35 min"
    assert card_of(a, t)["texts"] == [{"text": "took 35 min", "colour": "plain",
                                       "tappable": False}]
    # Un-ticking leaves it.
    later(a, a.untick, t)
    assert a.value(gid(9), "seg")["typed"] is True and a.measured_minutes(t) == 35
    later(a, a.tick, t)
    assert not a.untimed_today(t)


def test_save_only_from_one_to_a_day(new=Install):
    # covers: 6.6, 0.7
    a, t = ticked(new)
    n = count(a)
    for content in ("0", "1441", "9999", ""):
        save(a, t, content)
        assert count(a) == n and typed_view(a)["minutes"]["content"] == ""
    a.clock.advance(1)
    a.press("save_typed_minutes", t)            # not dirty: empty, no value
    assert count(a) == n
    save(a, t, "1440")
    assert count(a) == n + 1 and a.measured_minutes(t) == 1440
    b, u = ticked(new)
    save(b, u, "1")
    assert b.measured_minutes(u) == 1 and last(b)[0][2]["end"] - last(b)[0][2]["start"] == M


def test_save_clips_at_zero(new=Install):
    # covers: 6.6, 2.3
    a = install(new, "1970-01-01")
    t = task(a, 1, "Report", "1970-01-01", 1)
    raw(a, t, "done", 20_000)
    later(a, a.press, "open_task", t)
    a.rng.force((9).to_bytes(8, "big"))
    save(a, t, "5")
    assert last(a) == [(gid(9), "seg", {"task": t, "by": ID, "start": 0, "end": 20_000,
                                         "typed": True})]
    # Done at 0: start would equal done, so no edit.
    u = task(a, 2, "Other", "1970-01-01", 1)
    raw(a, u, "done", 0)
    later(a, a.press, "open_task", u)
    n = count(a)
    save(a, u, "5")
    assert count(a) == n and a.untimed_today(u) and typed_view(a)["minutes"]["content"] == ""


def test_typed_segments_are_not_in_e(new=Install):
    # covers: 6.6, 6.1
    a = install(new)
    t = task(a, 1, "Report", MONDAY, 1)
    other = task(a, 2, "Other", MONDAY, 1)
    # Ticked on a device whose clock is two hours ahead.
    raw(a, t, "done", a.now() + 120 * M)
    later(a, a.press, "open_task", t)
    save(a, t, "30")
    assert last(a)[0][2]["end"] == a.value(t, "done") > a.now()
    later(a, a.press, "start_timer", other)
    assert last(a) == [("r" + ID, "run", {"task": other, "start": a.now()})]


def test_the_field_is_discarded_when_it_stops_being_shown(new=Install):
    # covers: 6.6, 0.7
    a, t = ticked(new)
    a.field_changed(TYPED_MINUTES, "30")
    later(a, a.press, "close_task", t)
    later(a, a.press, "open_task", t)
    assert typed_view(a)["minutes"]["content"] == ""
    # A segment from another device arrives: not untimed, the field goes.
    a.field_changed(TYPED_MINUTES, "30")
    raw(a, gid(5), "seg", {"task": t, "by": OTHER, "start": 1, "end": 2})
    assert typed_view(a) is None and not a.field_dirty(TYPED_MINUTES)
    raw(a, gid(5), "seg", None)
    assert typed_view(a)["minutes"]["content"] == ""
    # The date changes: done before today.
    a.field_changed(TYPED_MINUTES, "30")
    a.clock.advance(DAY)
    a.time_passed()
    assert a.screen()["task"] is not None and typed_view(a) is None
    assert not a.field_dirty(TYPED_MINUTES)


def test_save_of_the_done_it_was_shown_with(new=Install):
    # covers: 0.1, 6.6
    a, t = ticked(new)
    a.field_changed(TYPED_MINUTES, "30")
    press = a.chosen("save_typed_minutes", t)
    assert press == ("save_typed_minutes", t, a.value(t, "done"))
    later(a, a.untick, t)
    later(a, a.tick, t)
    n = count(a)
    later(a, a.press, *press)
    assert count(a) == n and typed_view(a)["minutes"]["content"] == "30"
    # In another task view: not the same control.
    u = task(a, 2, "Other", MONDAY, 1)
    later(a, a.tick, u)
    later(a, a.press, "open_task", u)
    later(a, a.press, "save_typed_minutes", t, a.value(t, "done"))
    assert count(a) == n + 2
    later(a, a.press, "save_typed_minutes", u)
    assert count(a) == n + 2                    # u's field is empty


def test_no_second_typed_segment(new=Install):
    # covers: 6.6
    a, t = ticked(new)
    save(a, t, "30")
    n = count(a)
    later(a, a.save_typed, t, 20)
    assert count(a) == n
    b, u = ticked(new)
    raw(b, gid(5), "seg", {"task": u, "by": OTHER, "start": 1, "end": 2})
    n = count(b)
    later(b, b.save_typed, u, 20)
    assert count(b) == n


def test_undo_a_typed_segment(new=Install):
    # covers: 7.1, 7.2, 7.3, 7.5, 6.6
    a, t = ticked(new)
    a.rng.force((9).to_bytes(8, "big"))
    save(a, t, "90")
    stamp = list(a.entry(gid(9), "seg"))
    offer = {"item": gid(9), "text": "Saved 1 h 30 · Undo", "stamp": stamp}
    assert a.screen()["task"]["card"]["typed_undo"] == offer
    assert a.undo_offered(gid(9), "seg") and a._slots()[gid(9), "seg"][0] is None
    later(a, a.press, "close_task", t)
    assert card_of(a, t)["typed_undo"] == offer
    n = count(a)
    later(a, a.press, "undo", gid(9), "seg", stamp)
    assert count(a) == n + 1 and last(a) == [(gid(9), "seg", None)]
    assert a.untimed_today(t) and card_of(a, t)["typed_undo"] is None
    assert card_of(a, t)["texts"][-1] == HOW_LONG and a.measured_minutes(t) == 0
    assert (gid(9), "seg") not in a._slots()
    # Gone after ten seconds, and not for a timer's segment.
    later(a, a.press, "open_task", t)
    save(a, t, "5")
    assert card_of(a, t)["typed_undo"]["text"] == "Saved 5 min · Undo"
    a.clock.advance(10_000)
    assert card_of(a, t)["typed_undo"] is None
    u = task(a, 2, "Other", MONDAY, 1)
    later(a, a.start_timer, u)
    a.clock.advance(5 * M)
    later(a, a.tick, u)
    assert card_of(a, u)["typed_undo"] is None and not any(
        f == "seg" for _, f in a._slots())


TESTS = [test_two_samples_give_a_usual, test_the_note_lines_with_two_samples,
         test_create_with_two_samples, test_untimed_today,
         test_save_writes_a_typed_segment, test_save_only_from_one_to_a_day,
         test_save_clips_at_zero, test_typed_segments_are_not_in_e,
         test_the_field_is_discarded_when_it_stops_being_shown,
         test_save_of_the_done_it_was_shown_with, test_no_second_typed_segment,
         test_undo_a_typed_segment]


# ---- 10.10: the next task skips later starts ---------------------------------------------

def next_of(a):
    shown = a.screen()
    line = shown["day"]["next"] if shown["day"] else None
    assert line is None or line["task"] == shown["glance"]["next"]
    return shown["glance"]["next"]


def test_the_next_task_skips_later_starts(new=Install):
    # covers: 10.10, 4.2
    a = install(new)                    # 09:00, 540
    ten = task(a, 1, "Ten", MONDAY, 1)
    later(a, a.set_start, ten, 600)
    loose = task(a, 2, "Loose", MONDAY, 1)
    # A start after now is skipped; one with no start is not.
    assert a.day_parts(MONDAY)[1] == [ten, loose] and next_of(a) == loose
    # A start equal to the current minute is not after it.
    later(a, a.set_start, loose, 540)
    assert next_of(a) == loose
    later(a, a.set_start, loose, 541)
    # None left: the first in the order of 4.2.
    assert a.day_parts(MONDAY)[1] == [loose, ten] and next_of(a) == loose
    # The order of 4.2, not of the starts: equal starts by `at`, then id.
    c = install(new)
    first = task(c, 7, "First", MONDAY, 2)
    later(c, c.set_start, first, 800)
    second = task(c, 3, "Second", MONDAY, 2)
    later(c, c.set_start, second, 800)
    assert c.day_parts(MONDAY)[2] == [first, second] and next_of(c) == first
    # When the time comes.
    a.clock.advance(M - 2)
    assert next_of(a) == loose
    later(a, a.tick, loose)
    assert next_of(a) == ten
    b = install(new)
    late = task(b, 1, "Late", MONDAY, 3)
    later(b, b.set_start, late, 1200)
    early = task(b, 2, "Early", MONDAY, 2)
    later(b, b.set_start, early, 800)
    assert next_of(b) == early
    b.clock.advance(11 * 60 * M)        # 20:00
    assert b.time_of_day() == 1200 and next_of(b) == early
    later(b, b.tick, early)
    assert next_of(b) == late


def test_the_time_of_day_is_local(new=Install):
    # covers: 10.10, 0.1
    a = install(new)                    # 09:00 UTC
    a.clock.utc_offset_min = 120        # 11:00 here
    a.time_passed()
    ten = task(a, 1, "Ten", MONDAY, 1)
    later(a, a.set_start, ten, 600)
    loose = task(a, 2, "Loose", MONDAY, 1)
    assert a.time_of_day() == 660 and next_of(a) == ten
    a.clock.utc_offset_min = -120       # 07:00 here
    a.time_passed()
    assert a.time_of_day() == 420 and next_of(a) == loose


def test_the_time_of_day_at_the_ends(new=Install):
    # covers: 10.10, 0.1
    a = install(new, "9999-12-31")
    late = task(a, 1, "Late", "9999-12-31", 3)
    later(a, a.set_start, late, 1200)
    loose = task(a, 2, "Loose", "9999-12-31", 3)
    assert next_of(a) == loose
    # A day after 9999-12-31: today is replaced, the time of day is 1439.
    a.clock.advance(DAY)
    a.time_passed()
    assert a.today() == "9999-12-31" and a.time_of_day() == 1439 and next_of(a) == late
    assert a.screen()["next_change"] is None


def test_next_change_at_a_later_start(new=Install):
    # covers: 10.10, 9.1
    a = install(new)
    ten = task(a, 1, "Ten", MONDAY, 1)
    later(a, a.set_start, ten, 600)
    noon = task(a, 2, "Noon", MONDAY, 2)
    later(a, a.set_start, noon, 720)
    loose = task(a, 3, "Loose", MONDAY, 1)
    a.clock.advance(10_000)             # the undo slots are gone
    assert a.screen()["next_change"] == a.today_start() + 600 * M
    assert next_of(a) == loose
    later(a, a.tick, loose)
    a.clock.advance(10_000)
    assert next_of(a) == ten and a.screen()["next_change"] == a.today_start() + 600 * M
    a.clock.jump_to(a.today_start() + 600 * M)
    assert next_of(a) == ten and a.screen()["next_change"] == a.today_start() + 720 * M
    # None while a timer runs (there is no next task then).
    later(a, a.press, "start_timer", noon)
    a.clock.advance(10_000)
    assert a.screen()["next_change"] == a.own_run()["start"] + a.threshold(noon) * M
    later(a, a.press, "stop_timer")
    a.clock.advance(10_000)
    # Done or past: none.
    later(a, a.tick, ten)
    a.clock.advance(10_000)
    assert a.screen()["next_change"] == a.today_start() + 720 * M
    later(a, a.tick, noon)
    a.clock.advance(10_000)
    assert a.screen()["next_change"] is None


TESTS += [test_the_next_task_skips_later_starts, test_the_time_of_day_is_local,
          test_the_time_of_day_at_the_ends, test_next_change_at_a_later_start]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 6.6, 8.2, 8.3, 10.10
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------------------

class _Usual(Install):
    """8.2, 8.3 again, with a place to plant a bug."""
    least = 2

    def pick(self, minutes):
        return sorted(minutes)[1]

    def key_usually(self, key, task=None):
        samples = self.key_samples(key, task)
        if len(samples) < self.least:
            return None
        return round_usual(self.pick([self.measured_minutes(t) for t in samples]))


class TwoTakeTheLesser(_Usual):
    def pick(self, minutes):
        return min(minutes) if len(minutes) == 2 else super().pick(minutes)


class TwoTakeTheMean(_Usual):
    def pick(self, minutes):
        return sum(minutes) // 2 if len(minutes) == 2 else super().pick(minutes)


class ThreeTakeTheGreater(_Usual):
    def pick(self, minutes):
        return max(minutes)


class ThreeStillRequired(_Usual):
    least = 3


class LastThreeTimesWithTwo(Install):
    def note_lines(self, task, n):
        lines = super().note_lines(task, n)
        return [(t.replace("Last two times", "Last three times"), c) for t, c in lines]


class CreateNeedsThree(Install):
    def key_usually(self, key, task=None):
        if task is None and len(self.key_samples(key)) < 3:
            return None
        return super().key_usually(key, task)


class EIncludesTypedSegments(Install):
    def last_end(self):
        return max((seg["end"] for seg in self.segments() if seg["by"] == self.id), default=0)


class UntimedChecksOwnSegmentsOnly(Install):
    def segment_tasks(self):
        return frozenset(s["task"] for s in self.segments() if s["by"] == self.id)


class EnterCommitsTheTypedField(Install):
    def field_enter(self, field):
        if self._plain(field)[0] == "typed_minutes" and self.field_dirty(TYPED_MINUTES):
            self.refresh()
            if self.field_shown(TYPED_MINUTES):
                self._commit(TYPED_MINUTES)
            return
        super().field_enter(field)


class TypedFieldPrefilled(Install):
    def field_content(self, field):
        if field[0] == "typed_minutes" and field not in self.ui.dirty:
            return "%d" % self.value(self.ui.task, "len")
        return super().field_content(field)


class UntimedForADoneBeforeToday(Install):
    def today_start(self):
        return 0 if getattr(self, "_untimed", False) else super().today_start()

    def untimed_today(self, task):
        self._untimed = True
        try:
            return super().untimed_today(task)
        finally:
            self._untimed = False


class UntimedForTheTaskOfTheRun(Install):
    def untimed_today(self, task):
        run = self.own_run()
        if run is not None and run["task"] == task and self.visible(task) \
                and self.value(task, "done") is not None \
                and self.value(task, "done") >= self.today_start() \
                and task not in self.segment_tasks():
            return True
        return super().untimed_today(task)


class SavedWithoutTyped(Install):
    def _act(self, now, writes, creating=False, fill_slots=True):
        writes = [(i, f, {k: v for k, v in w.items() if k != "typed"})
                  if f == "seg" and isinstance(w, dict) and w.get("typed") else (i, f, w)
                  for i, f, w in writes]
        return super()._act(now, writes, creating, fill_slots)


class TypedFalseAccepted(Install):
    def _value(self, item, field):
        entry = self.cache().get((item, field))
        if field == "seg" and entry is not None and isinstance(entry[1].value, dict) \
                and entry[1].value.get("typed") is False:
            seg = dict(entry[1].value)
            del seg["typed"]
            if items.allowed(item, field, seg):
                return entry[1].value
        return super()._value(item, field)


class ClipWritesStartEqualToEnd(Install):
    def save_typed(self, task, m):
        if m is not None and 1 <= m <= 1440 and self.untimed_today(task) \
                and self.value(task, "done") == 0:
            self._act(self.now(), [("g" + self.rng.bytes(8).hex(), "seg",
                                    {"task": task, "by": self.id, "start": 0, "end": 0,
                                     "typed": True})])
            return
        super().save_typed(task, m)


class SaveWithoutClipping(Install):
    def save_typed(self, task, m):
        if m is not None and 1 <= m <= 1440 and self.untimed_today(task):
            done = self.value(task, "done")
            self._act(self.now(), [("g" + self.rng.bytes(8).hex(), "seg",
                                    {"task": task, "by": self.id, "start": done - m * 60_000,
                                     "end": done, "typed": True})])


class SecondSaveWritesADuplicate(Install):
    def save_typed(self, task, m):
        real = self.untimed_today
        self.untimed_today = lambda t: self.visible(t) and self.value(t, "done") is not None
        try:
            super().save_typed(task, m)
        finally:
            self.untimed_today = real


class TypedFieldSurvives(Install):
    def _discard(self):
        kept = {f: c for f, c in self.ui.dirty.items() if f[0] == "typed_minutes"}
        super()._discard()
        if self.ui.task is not None:
            self.ui.dirty.update(kept)


class RawDoneForUntimed(Install):
    """6.6 on the raw `done`: a value that is not a time counts as done today."""
    def untimed_today(self, task):
        entry = self.cache().get((task, "done"))
        done = None if entry is None else entry[1].value
        if done is not None and not items.is_time(done) and self.visible(task):
            run = self.own_run()
            return task not in self.segment_tasks() and (run is None or run["task"] != task)
        return super().untimed_today(task)


class SaveOfAnyDone(Install):
    def _control(self, name, args):
        if name == "save_typed_minutes":
            return args[0] == self.ui.task and self.untimed_today(args[0])
        return super()._control(name, args)


class TypedSaveFillsNoSlot(Install):
    def _act(self, now, writes, creating=False, fill_slots=True):
        typed = any(f == "seg" and isinstance(w, dict) and w.get("typed") for _, f, w in writes)
        return super()._act(now, writes, creating, fill_slots and not typed)


class TypedUndoWritesAnEmptyObject(Install):
    def _act(self, now, writes, creating=False, fill_slots=True):
        outcome = super()._act(now, writes, creating, fill_slots)
        for key, slot in list(self._slot.items()):
            if key[1] == "seg" and slot[0] is None:
                self._slot[key] = ({}, slot[1], slot[2])
        return outcome


class TypedUndoTextInMinutes(Install):
    def typed_undo_line(self, task):
        line = super().typed_undo_line(task)
        if line is not None:
            slot = self._slots()[line["item"], "seg"][1]
            line = dict(line, text="Saved %d min · Undo"
                        % ((slot["end"] - slot["start"]) // 60_000))
        return line


class HowLongInTheTaskView(Install):
    def card_texts(self, task, typed=True):
        return super().card_texts(task, True)


class NextSkipsTheCurrentMinute(Install):
    def time_of_day(self):
        return super().time_of_day() - 1


class NextByUtc(Install):
    def time_of_day(self):
        if not self.date_in_range():
            return super().time_of_day()
        return self.now() % 86_400_000 // 60_000


class NextWithoutFallback(Install):
    def next_task(self):
        task = super().next_task()
        if task is None:
            return None
        start = self.value(task, "place")["start"]
        return task if start is None or start <= self.time_of_day() else None


class NextFallbackByStart(Install):
    def next_task(self):
        task = super().next_task()
        if task is None:
            return None
        start = self.value(task, "place")["start"]
        if start is None or start <= self.time_of_day():
            return task
        undone = [t for part in self.day_parts(self.today()) for t in part
                  if self.value(t, "done") is None]
        return min(undone, key=lambda t: (self.value(t, "place")["start"], t.encode()))


class NextSkipsTasksWithoutAStart(Install):
    def next_task(self):
        if self.running_card() is not None:
            return None
        undone = [t for part in self.day_parts(self.today()) for t in part
                  if self.value(t, "done") is None]
        now = self.time_of_day()
        for t in undone:
            start = self.value(t, "place")["start"]
            if start is not None and start <= now:
                return t
        return undone[0] if undone else None


class NextChangeWithoutStarts(Install):
    def later_starts(self):
        return []


class NextAtTheEndsByTheClock(Install):
    def time_of_day(self):
        return min(1439, max(0, (self.now() - self.today_start()) // 60_000))


PLANTED = [
    (TwoTakeTheLesser, test_two_samples_give_a_usual),
    (TwoTakeTheMean, test_two_samples_give_a_usual),
    (ThreeTakeTheGreater, test_two_samples_give_a_usual),
    (ThreeStillRequired, test_two_samples_give_a_usual),
    (ThreeStillRequired, test_create_with_two_samples),
    (LastThreeTimesWithTwo, test_the_note_lines_with_two_samples),
    (CreateNeedsThree, test_create_with_two_samples),
    (EIncludesTypedSegments, test_typed_segments_are_not_in_e),
    (UntimedChecksOwnSegmentsOnly, test_untimed_today),
    (EnterCommitsTheTypedField, test_save_writes_a_typed_segment),
    (TypedFieldPrefilled, test_untimed_today),
    (UntimedForADoneBeforeToday, test_untimed_today),
    (UntimedForTheTaskOfTheRun, test_not_untimed_while_it_is_the_task_of_the_run),
    (SavedWithoutTyped, test_save_writes_a_typed_segment),
    (TypedFalseAccepted, test_untimed_today),
    (ClipWritesStartEqualToEnd, test_save_clips_at_zero),
    (SaveWithoutClipping, test_save_clips_at_zero),
    (SecondSaveWritesADuplicate, test_no_second_typed_segment),
    (TypedFieldSurvives, test_the_field_is_discarded_when_it_stops_being_shown),
    (RawDoneForUntimed, test_untimed_today),
    (SaveOfAnyDone, test_save_of_the_done_it_was_shown_with),
    (TypedSaveFillsNoSlot, test_undo_a_typed_segment),
    (TypedUndoWritesAnEmptyObject, test_undo_a_typed_segment),
    (TypedUndoTextInMinutes, test_undo_a_typed_segment),
    (HowLongInTheTaskView, test_untimed_today),
    (NextSkipsTheCurrentMinute, test_the_next_task_skips_later_starts),
    (NextByUtc, test_the_time_of_day_is_local),
    (NextWithoutFallback, test_the_next_task_skips_later_starts),
    (NextFallbackByStart, test_the_next_task_skips_later_starts),
    (NextSkipsTasksWithoutAStart, test_the_next_task_skips_later_starts),
    (NextChangeWithoutStarts, test_next_change_at_a_later_start),
    (NextAtTheEndsByTheClock, test_the_time_of_day_at_the_ends),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 6.6, 7.1, 7.5, 8.2, 8.3, 8.6, 10.10
    with pytest.raises(AssertionError):
        test(planted)
