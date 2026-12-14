"""Planted bugs for the random comparison (HARNESS.md layers 3 and 5).

The core does not exist yet, so the comparison is tried on variants of
the reference that each have one bug: the comparison is trusted only as
far as it tells these from the reference (STYLE.md TEST-5).

`NEW` are written for this layer, spread over the sections of the rule
book.  `collected()` adds every planted bug the other test files of
harness/tests have (their `PLANTED` lists), as an app on the fakes.
"""

import contextlib
import importlib
import inspect
import json
import pkgutil

import harness.reference.install as install_module
import harness.reference.storage as storage
from harness.reference import items
from harness.reference.fields import NUMBER
from harness.reference.line import (
    LIMIT, Edit, Invalid, Number, Write, crc32, equal, parse_line, value_text)
from harness.reference.storage import App
from harness.reference.install import Install
from harness.reference.timer import MINUTE
from harness.reference.usually import AMBER, GREY, round_usual, simple_lower


# ---- 0.1 actions that had to wait ----------------------------------------------

class WaitedTickTakesTheControlShownNow(App):
    """0.1: "a tick control that has become an un-tick control does not"
    stand for the same action; here it acts as the control shown now."""
    def _control(self, name, args):
        if name == "tick" and self.card_shown(args[0]) \
                and self.value(args[0], "done") is not None:
            name = "untick"
        return super()._control(name, args)

    def _perform(self, name, args):
        if name == "tick" and self.value(args[0], "done") is not None:
            name = "untick"
        return super()._perform(name, args)


class WaitedControlActsOnTheOpenTaskView(App):
    """0.1: "the same action on the same item": a control of a task view
    that had to wait acts on the task view open when its turn comes."""
    def _complete(self, name, args):
        args = super()._complete(name, args)
        if name in ("set_priority", "set_icon") and self.ui.task is not None:
            args = (self.ui.task,) + tuple(args[1:])
        return args


# ---- 0.7 fields ---------------------------------------------------------------

class NumberFieldKeepsFiveDigits(App):
    """0.7: "cut to its first four characters"."""
    def _entered(self, field, content):
        content = items.entered_text(content)
        if field[0] in NUMBER:
            return "".join(ch for ch in content if ch in "0123456789")[:5]
        return content


class NumberFieldKeepsEveryUnicodeDigit(App):
    """0.7: "only the digits 0-9"."""
    def _entered(self, field, content):
        content = items.entered_text(content)
        if field[0] in NUMBER:
            return "".join(ch for ch in content if ch.isdecimal())[:4]
        return content


class CreateInputsCommittedBeforeOtherActions(App):
    """0.7: "a dirty create input ... is left alone by other user actions"."""
    def _commit_before(self, field=None):
        for dirty in list(self.ui.dirty):
            if dirty[0] in ("create_task", "create_step") and dirty != field \
                    and self.field_shown(dirty):
                self._commit(dirty)
        return super()._commit_before(field)


class FieldDroppedWhenItsCommitStops(App):
    """0.7: "when 1.12 stopped at step 2 or 3, the field stays dirty"."""
    def _commit(self, field):
        outcome = super()._commit(field)
        self.ui.dirty.pop(field, None)
        return outcome


class ActsAfterACommitThatStopped(App):
    """0.7: "the other action is then carried out only if the commit did
    not stop"."""
    def _commit_before(self, field=None):
        super()._commit_before(field)
        return self.exit is None


class EnterSavesTheMinutesSpent(App):
    """0.7: "the field of 6.5 instead by its 'Save' control"."""
    def field_enter(self, field):
        if field[0] == "minutes_spent":
            self.press("save_minutes_spent")
        else:
            super().field_enter(field)


class CreateInputsEmptiedOnAnotherDay(App):
    """0.7: "each keeps its content while another day or view is shown"."""
    def _go(self, view, day):
        if (view, day) != (self.ui.view, self.ui.day):
            for field in list(self.ui.dirty):
                if field[0] == "create_task":
                    del self.ui.dirty[field]
        super()._go(view, day)


class ReadPassOverwritesADirtyField(App):
    """0.7: "a dirty field keeps its content, whatever a read pass brings"."""
    def read_pass(self):
        if not self.unavailable:
            for field in list(self.ui.dirty):
                if field[0] in ("title", "length", "step_title", "budget"):
                    del self.ui.dirty[field]
        super().read_pass()


class InputThatChangesNothingMakesDirty(App):
    """0.7: "input that leaves the content as it was ... does not make it
    dirty"."""
    def field_changed(self, field, content, before=None):
        super().field_changed(field, content, before)
        if self.exit is None and self._usable(field) and field not in self.ui.dirty:
            self.ui.dirty[field] = self._entered(field, content)


class CreateStepInputKeptWhenTheUserClosesTheTaskView(App):
    """0.7: the create-step input is discarded when the task view closes,
    "by the app or, for the create-step input, by the user"."""
    def _close_task(self):
        kept = self.ui.dirty.get(("create_step", None))
        super()._close_task()
        if kept is not None:
            self.ui.dirty[("create_step", None)] = kept


# ---- section 3 ------------------------------------------------------------------

class TitleNotTrimmedAfterTheCut(App):
    """3.1: "keep the first 200 and remove white space at the end again"."""
    def set_title(self, task, text):
        title = items._strip(items.entered_text(text))[:200]
        if title != "":
            self._act(self.now(), [(task, "title", title)])


class LengthNotClamped(App):
    """3.3: "above 1440 become 1440"."""
    def set_length(self, task, minutes):
        self._act(self.now(), [(task, "len", minutes)])


class TickLeavesTheTimerRunning(App):
    """3.4: "timer rule"."""
    def tick(self, task):
        now = self.now()
        self._act(now, [(task, "done", now)])


class DeleteLeavesTheTimerRunning(App):
    """3.5: "timer rule"."""
    def delete(self, task):
        self._act(self.now(), [(task, "deleted", True)])


class PutKeepsAStartOfAnotherPart(App):
    """3.6: `s` is the current start only if `partOf(start) = p`."""
    def put_on_day(self, task, day, part):
        place = self.value(task, "place")
        if place is not None and place["day"] == day and place["part"] == part:
            return
        now = self.now()
        self._act(now, [(task, "place", {"day": day, "part": part, "at": now,
                                         "start": place["start"] if place else None})])


class PutOnThePlaceItHasWritesAgain(App):
    """3.6: "if the task is already on D in part p, do nothing"."""
    def put_on_day(self, task, day, part):
        place = self.value(task, "place")
        if place is not None and place["day"] == day and place["part"] == part:
            now = self.now()
            self._act(now, [(task, "place", dict(place, at=now))])
        else:
            super().put_on_day(task, day, part)


class SetStartStampsAt(App):
    """3.7: "`day` and `at` unchanged"."""
    def set_start(self, task, start):
        place = self.value(task, "place")
        if place is None or start is None:
            return super().set_start(task, start)
        self._act(self.now(), [(task, "place", {"day": place["day"],
                                                "part": items.part_of(start),
                                                "start": start, "at": self.now()})])


class ClearStartGoesToAnytime(App):
    """3.7: clear: "`start = null`, everything else unchanged"."""
    def set_start(self, task, start):
        place = self.value(task, "place")
        if place is None or start is not None:
            return super().set_start(task, start)
        self._act(self.now(), [(task, "place", dict(place, start=None, part=0))])


class NewStepAfterEveryStepEverMade(App):
    """3.8: "the largest `pos` among the task's visible steps"."""
    def create_step(self, task, text):
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return None
        there = [self.value(s, "pos") for s in self.step_ids()
                 if self.value(s, "task") == task]
        step = "s" + self.rng.bytes(8).hex()
        self._act(self.now(), [(step, "task", task), (step, "title", title),
                               (step, "pos", 1 + max(there, default=0))])
        return step


class MoveStepWritesTheMovedStepOnly(App):
    """3.8: "writes `pos` = 1, 2, 3, ... to the task's visible steps"."""
    def move_step(self, step, before):
        order = self.steps(self.value(step, "task"))
        if step not in order or before == step or (before is not None and before not in order):
            return
        new = [s for s in order if s != step]
        new.insert(len(new) if before is None else new.index(before), step)
        if new != order:
            self._act(self.now(), [(step, "pos", new.index(step) + 1)])


class BudgetChangeForgetsTheOtherDays(App):
    """3.9: "write the whole `budget` array"."""
    def change_budget(self, index, minutes):
        budget = [480] * 7
        budget[index] = min(max(minutes, 0), 1440)
        self._act(self.now(), [("settings", "budget", budget)])


class FolderCopyNamesCountFromOne(App):
    """3.10 step 2: "`k` = the smallest integer >= 0"."""
    def _copy_name(self, target, there, name, data, now):
        found = super()._copy_name(target, there, name, data, now)
        if found is None or found == name:
            return found
        k = 1
        while "%s.from-%d-%d.log" % (name[:16], now, k) in there:
            k += 1
        return "%s.from-%d-%d.log" % (name[:16], now, k)


# ---- section 4 ------------------------------------------------------------------

class TodoGroupsOrderedById(App):
    """4.1: "by `created` ascending, then id"."""
    def todo_list(self):
        return [(heading, sorted(group, key=str.encode))
                for heading, group in super().todo_list()]


class DayOrderIgnoresAt(App):
    """4.2: "by `start` ascending, then `place.at` ascending, then id"."""
    def day_parts(self, day):
        def order(task):
            start = self.value(task, "place")["start"]
            return (start is None, start or 0, task.encode())
        return [sorted(part, key=order) for part in super().day_parts(day)]


class DoneTasksSinkToTheEndOfTheirPart(App):
    """4.2: "Done tasks keep their position"."""
    def day_parts(self, day):
        return [sorted(part, key=lambda t: self.value(t, "done") is not None)
                for part in super().day_parts(day)]


class StepsOrderedById(App):
    """4.3: "by `pos` ascending, then id"."""
    def steps(self, task):
        return sorted(super().steps(task), key=str.encode)


class StepsWithEqualPosNewestFirst(App):
    """4.3: "then id" is ascending (0.3)."""
    def steps(self, task):
        found = super().steps(task)
        return sorted(sorted(found, key=str.encode, reverse=True),
                      key=lambda s: self.value(s, "pos"))


# ---- section 5 ------------------------------------------------------------------

class LoadLeavesOutDoneTasks(App):
    """5.1, M1b: "done or not"."""
    def free(self, day):
        budget = self.value("settings", "budget")[items.to_date(day).weekday()]
        return budget - sum(self.value(t, "len") for t in self.tasks_on(day)
                            if self.value(t, "done") is None)


class DayLineOverAtZero(App):
    """5.2: "free = 0 shows 'Fits exactly'"."""
    def day_line(self, day):
        if self.free(day) == 0:
            return "0 min over", True
        return super().day_line(day)


class TheRunningTaskIsOffered(App):
    """5.3: "it is not the task of this install's own run"."""
    _no_run = False

    def offers(self, day):
        self._no_run = True
        try:
            return super().offers(day)
        finally:
            self._no_run = False

    def own_run(self):
        return None if self._no_run else super().own_run()


class MoveIsBlueWhenTheSourceFits(App):
    """5.4, M4: "primary (blue) when `src >= 0` and `dst >= 0`"."""
    def offers(self, day):
        out = super().offers(day)
        for offer in out:
            offer["blue"] = not offer["first_amber"]
        out.sort(key=lambda o: (not o["blue"], -o["len"], o["task"].encode()))
        return out


class OffersShortestFirst(App):
    """5.5: "then by `len` descending"."""
    def offers(self, day):
        return sorted(super().offers(day),
                      key=lambda o: (not o["blue"], o["len"], o["task"].encode()))


class MovePutsTheTaskInAnytime(App):
    """5.6: "part: unchanged"."""
    def move(self, task, day):
        if any(o["task"] == task for o in self.offers(day)):
            now = self.now()
            self._act(now, [(task, "place", {"day": items.day_after(day), "part": 0,
                                             "start": None, "at": now})])


# ---- section 6 ------------------------------------------------------------------

class NewRunStartsAtNow(App):
    """6.1, T3: "`start: max(now, E)`"."""
    def last_end(self):
        return 0


class EndNotCappedAtNow(App):
    """6.2, T2b: "`e = max(run.start, min(x, now))`"."""
    def _end_writes(self, run, now, x):
        return super()._end_writes(run, max(now, x), x)


class SegmentWrittenAfterTheRun(App):
    """1.12 step 4: "the writes of a timer end last: the segment, then
    `run`"."""
    def _end_writes(self, run, now, x):
        return super()._end_writes(run, now, x)[::-1]


class Rule3TestedBeforeRule1(App):
    """6.3: "test in this order"."""
    def end_after_read_pass(self, now):
        run = self.own_run()
        other = self._newer_run() if run is not None else None
        if other is not None and self._task_visible(run["task"]):
            self.edit(now, self._end_writes(run, now, other["start"]))
        else:
            super().end_after_read_pass(now)


class Rule2TestedBeforeRule1(App):
    """6.3: rule 1 holds "whether or not the task is visible"."""
    def end_after_read_pass(self, now):
        run = self.own_run()
        if run is not None and not self._task_visible(run["task"]):
            self.edit(now, self._end_writes(run, now, now))
        else:
            super().end_after_read_pass(now)


class AnyOtherRunEndsTheTimer(App):
    """6.3 rule 3: "the stamp of that `run` entry ... is greater"."""
    def _newer_run(self):
        cache = self.cache()
        for (item, field), (edit, write) in sorted(cache.items()):
            if items.kind_of(item) == "r" and field == "run" and item != "r" + self.id \
                    and self.value(item, "run") is not None:
                return write.value
        return None


class MeasuredMinutesCountOverlapsTwice(App):
    """6.4: "the union of their `[start, end)` intervals"."""
    def measured_minutes(self, task):
        return sum(seg["end"] - seg["start"] for seg in self.segments()
                   if seg["task"] == task) // MINUTE


class ThresholdIsTwiceTheLength(App):
    """6.5: "`max(2 * len, len + 30)`"."""
    def threshold(self, task):
        length = self._task_len(task)
        return 2 * length if length > 0 else 120


class SnoozeAddsTwoHours(App):
    """6.5: "snooze = (run.start, elapsed minutes + T)"."""
    def threshold(self, task):
        if getattr(self, "_snoozing", False):
            return 120
        return super().threshold(task)

    def still_working(self):
        if not self.question_shown():
            return
        self._snoozing = True
        try:
            super().still_working()
        finally:
            self._snoozing = False


class SaveTakesMoreThanTheElapsedMinutes(App):
    """6.5: "0 <= m <= elapsed minutes at that moment"."""
    def save_minutes(self, m):
        run, now = self.own_run(), self.now()
        if m is not None and self._question(run, now):
            self._act(now, self._end_writes(run, now, run["start"] + m * MINUTE))


class SnoozeCountsForEveryTimer(App):
    """6.5: "the snooze counts only while `start` equals the current
    `run.start`"."""
    def snooze(self):
        pair = self._stored_snooze()
        return pair if self.own_run() is not None and pair is not None else None


# ---- section 7 ------------------------------------------------------------------

class UndoForAMoveInsideTheDay(App):
    """7.1: "a `place` write that does not change the task's day empties
    the slot instead"."""
    def _act(self, now, writes, creating=False):
        before = {(i, f): self.value(i, f) for i, f, _ in writes}
        outcome = super()._act(now, writes, creating)
        if outcome == "written" and not creating:
            for item, field, value in writes:
                if field == "place" and items.kind_of(item) == "t" \
                        and (item, field) not in self._slot \
                        and not equal(before[item, field], value):
                    self._slot[item, field] = (before[item, field], value,
                                               self.entry(item, field))
        return outcome


class UndoCanBeUndone(App):
    """7.1: "Undo itself does not fill a slot"."""
    def undo(self, task, field):
        slot = self._slots().get((task, field))
        size = len(self.edits)
        super().undo(task, field)
        if slot is not None and len(self.edits) > size \
                and (task, field) not in self._slots():
            self._slots()[task, field] = (slot[1], slot[0], self.entry(task, field))


class UndoOfferOutlivesAnotherWrite(App):
    """7.2, U1: "the stamp of that field's entry in the cache equals the
    slot's `stamp`"."""
    def undo_offered(self, task, field):
        return (task, field) in self._slots() \
            and self.cache().get((task, field)) is not None


class UndoKeepsItsSlotWhenTheWriteIsDropped(App):
    """7.3: "it empties the slot, also when 1.12 step 1 drops the write"."""
    def undo(self, task, field):
        slot = self._slots().get((task, field))
        size = len(self.edits)
        super().undo(task, field)
        if slot is not None and len(self.edits) == size and not self.unavailable:
            self._slots().setdefault((task, field), slot)


class DeletedLineForTheOldestDelete(App):
    """7.5: "for the delete on offer with the greatest slot stamp"."""
    def deleted_line(self):
        deletes = [o for o in self._offers("deleted") if o[2] is False]
        if not deletes:
            return None
        _, task, _, _ = min(deletes, key=lambda o: o[0])
        return {"task": task, "text": "Deleted %s · Undo" % self.value(task, "title")}


class MovedLineOnTheDayTheTaskWentTo(App):
    """7.5: "at the top of the day (or To-do list) the task left"."""
    def moved_line(self, day=None):
        left = [o for o in self._offers("place")
                if self.visible(o[1]) and items.day_of(o[3]) == day and items.day_of(o[2]) != day]
        if not left:
            return None
        _, task, _, after = max(left, key=lambda o: o[0])
        to = "To-do" if after is None else items.weekday(after["day"])
        return {"task": task,
                "text": "Moved %s to %s · Undo" % (self.value(task, "title"), to)}


class LenUndoLineSaysZeroMinutes(App):
    """7.5: "when `before` is 0, 'Changed from no length · Undo'"."""
    def len_undo_line(self, task):
        line = super().len_undo_line(task)
        return "Changed from 0 min · Undo" if line == "Changed from no length · Undo" else line


# ---- section 8 ------------------------------------------------------------------

class KeyWithoutNormalisation(App):
    """8.1: "Unicode NFC normalisation"."""
    def key(self, task):
        out, in_space = [], False
        for ch in self.value(task, "title"):
            if ord(ch) in items.WHITE_SPACE:
                if not in_space:
                    out.append(" ")
                in_space = True
            else:
                out.append(ch)
                in_space = False
        return "".join(simple_lower(ch) for ch in out)


class KeyKeepsRunsOfWhiteSpace(App):
    """8.1: "replacing each run of white space by one space"."""
    def key(self, task):
        return super().key(task) if "  " not in self.value(task, "title") \
            else self.value(task, "title").lower()


class UsualIsTheMean(App):
    """8.3: "`m` is the middle one"."""
    def usually(self, task):
        samples = self.samples(task)
        if len(samples) < 3:
            return None
        return round_usual(sum(self.measured_minutes(t) for t in samples) // 3)


class SamplesOldestFirst(App):
    """8.2: "ordered by `done` descending, then id; the first three"."""
    def samples(self, task):
        key = self.key(task)
        found = [t for t in self.task_ids()
                 if t != task and self.visible(t) and self.key(t) == key
                 and self.value(t, "done") is not None and self.measured_minutes(t) >= 1]
        found.sort(key=lambda t: (self.value(t, "done"), t.encode()))
        return found[:3]


class NoNoteAtADifferenceOfTen(App):
    """8.4: "`|U - len| < 10`: no note"."""
    def note(self, task):
        note = super().note(task)
        usual = self.usually(task) if note is not None else None
        if usual is not None and abs(usual - self.value(task, "len")) == 10:
            return None
        return note


class KeptIsComparedWithTheLength(App):
    """8.4: "`kept = U`: ... in grey"."""
    def note(self, task):
        note = super().note(task)
        if note is not None and note["tappable"]:
            kept = self.value(task, "kept") == self.value(task, "len")
            note = dict(note, colour=GREY if kept else AMBER)
        return note


class NoteStaysOpenWhenTheTapWritesNothing(App):
    """8.5: "closes after either tap, also when 1.12 step 1 drops the
    write"."""
    def _note_tap(self, action):
        note = self.ui.note
        super()._note_tap(action)
        if self.last_outcome == "dropped":
            self.ui.note = note


class NoteShownOnTheRunningCard(App):
    """10.4: "the note of 8.4 is not shown on this card while the timer
    runs"."""
    def card_note(self, task):
        return self.note(task)

    def _note_stays(self, task):
        note = self.note(task)
        return note is not None and note["tappable"]


# ---- section 10 -----------------------------------------------------------------

class TimerDisplayRoundsSecondsUp(App):
    """10.4: "Seconds are rounded down"."""
    def timer_display(self, task):
        shown = super().timer_display(task)
        if shown is None:
            return None
        gone = self.now() - self.own_run()["start"]
        left = self._task_len(task) * MINUTE - gone
        ms = left if self._task_len(task) > 0 and left > 0 else max(0, gone)
        seconds = -(-ms // 1000)
        return "%d:%02d" % (seconds // 60, seconds % 60)


class TimeIsUpAMinuteLate(App):
    """10.4: "`e = len`: 'Now · time is up'"."""
    def running_text(self):
        task = self.running_card()
        if task is not None and self._task_len(task) > 0 \
                and self.elapsed_minutes() == self._task_len(task):
            return "Now · 0 min left", False
        return super().running_text()


class TookTextWithoutTheLength(App):
    """10.5: "if `len > 0`, the length text followed by ' · took N'"."""
    def took_text(self, task):
        text = super().took_text(task)
        return None if text is None else text[text.index("took"):]


class OpeningATaskViewKeepsThePanel(App):
    """10.2: "opening a task view closes the panel"."""
    def _open_task(self, task):
        panel = self.ui.panel
        super()._open_task(task)
        self.ui.panel = panel


class ANoteTappedOnACardKeepsTheTaskView(App):
    """10.2: "it also closes the task view, unless the note was tapped in
    that task view"."""
    def _open_note(self, task, in_task_view):
        super()._open_note(task, True)


class GoingToAnotherDayKeepsTheNote(App):
    """10.2: "going to another day or another view closes ... an opened
    note"."""
    def _go(self, view, day):
        note = self.ui.note
        super()._go(view, day)
        if self.ui.task is None:
            self.ui.note = note


class DoneTaskKeepsItsStopControl(App):
    """10.3: "a done task's card has no timer control"."""
    def timer_control(self, task):
        run = self.own_run()
        if run is not None and run["task"] == task and self._task_visible(task):
            return "stop"
        return super().timer_control(task)


# ---- storage (section 1) ------------------------------------------------------

class StampFromTheClockAlone(App):
    """1.12 step 3, S3: "otherwise `(L, C + 1, install id)`"."""
    def edit(self, now, writes):
        real = install_module.next_stamp
        install_module.next_stamp = lambda cache, now, d: \
            (now, 0, d) if now > 0 else real(cache, now, d)
        try:
            return super().edit(now, writes)
        finally:
            install_module.next_stamp = real


class WriteEqualToTheEffectiveValueIsDropped(App):
    """1.12 step 1: "equals the raw cache value"."""
    def edit(self, now, writes):
        kept = [w for w in writes
                if items.kind_of(w[0]) is None or w[1] not in items.FIELDS[items.kind_of(w[0])]
                or not equal(w[2], self.value(w[0], w[1]))]
        if writes and not kept and self.exit is None and not self.unavailable:
            return "dropped", None, []
        return super().edit(now, kept)


class NoRepairOfTheOwnLog(App):
    """1.8: "if it is not empty and its last byte is not `\\n`, append one
    `\\n` byte"."""
    def _repair(self):
        try:
            self._folder().create(self.own)
        except Exception:
            return False
        return True


class AFileChangeIsAnAttempt(App):
    """1.10: "no read pass runs except the attempts below, also when a
    file in the folder changes"."""
    def read_pass(self):
        if self.unavailable:
            self.thirty_seconds_passed()
        else:
            super().read_pass()


class ConflictCopiesAreNotRead(App):
    """1.1: "this includes the conflict copies a sync tool creates"."""
    def _read_logs(self):
        real = storage.is_log
        storage.is_log = lambda name: real(name) and "sync-conflict" not in name
        try:
            return super()._read_logs()
        finally:
            storage.is_log = real


class InvalidValueShownAsItIs(App):
    """1.6: "the effective value of a field is its cache value if that is
    allowed, otherwise its default"."""
    def value(self, item, field):
        entry = self.cache().get((item, field))
        if entry is not None and field == "len" and items.is_int(entry[1].value, 0, 10000):
            return entry[1].value
        return super().value(item, field)


class DamagedLinesCountedOnlyAtAStart(App):
    """1.9: "the most recent read pass that started from an empty cache"."""
    def _read_logs(self):
        if self.store.empty() and getattr(self, "_started", False):
            saved = self.store.damaged
            complete = super()._read_logs()
            self.store.damaged = saved
            return complete
        self._started = True
        return super()._read_logs()


class ClockWarningFromTheOwnLinesOnly(App):
    """1.14, 1.11: `L` is "the greatest `(l, c)` over all entries in the
    cache"."""
    def clock_warning(self):
        own = [e.l for e, _ in self.cache().values() if e.d == self.id]
        return storage.CLOCK_WARNING if max(own, default=0) - self.now() > 600000 else None


class EditsThoughTheOwnLogIsBehind(App):
    """1.12 step 2, S3: "the own log must be caught up"."""
    def edit(self, now, writes):
        if self.exit is None and not self.unavailable and self.store is not None:
            log = self._own_log()
            if log is not None and log.endswith(b"\n"):
                self.store.logs[self.own] = (len(log), storage.crc32(log))
        return super().edit(now, writes)


# ---- 1.3 the line parser: one plant per sub-rule -------------------------------

def _loose(j):
    """The edit of J as a lax JSON reader sees it: a byte order mark
    skipped, the last of two members kept, a lone surrogate kept, any
    number range, d and w taken as they are."""
    data = json.loads(j.decode("utf-8-sig", "surrogatepass"), parse_float=Number,
                      parse_constant=Number)
    writes = [Write(i, f, v, value_text(v).encode("utf-8", "surrogatepass"))
              for i, f, v in data["w"]]
    return Edit(data["l"], data["c"], data["d"], writes)


class _Parser:
    """A plant in the parser: `parse` is used wherever the app reads a line
    (the read pass and the entry point "apply one line")."""

    def parse(self, line):
        return parse_line(line)

    @contextlib.contextmanager
    def _parsing(self):
        real = storage.parse_line, install_module.parse_line
        storage.parse_line = install_module.parse_line = self.parse
        try:
            yield
        finally:
            storage.parse_line, install_module.parse_line = real

    def _read_log(self, name, data, counting):
        with self._parsing():
            super()._read_log(name, data, counting)

    def apply_line(self, line):
        with self._parsing():
            return super().apply_line(line)


class _Lax(_Parser):
    """Accepts a line the rule book rejects when `lets_through` says so."""

    def parse(self, line):
        try:
            return parse_line(line)
        except Invalid as why:
            j = line[9:-1]
            try:
                if line.endswith(b"\n") and self.lets_through(line, j, str(why)):
                    return _loose(j)
            except Exception:
                pass
            raise


class AcceptsAnUppercaseChecksum(_Lax, App):
    """1.3 (a): "8 lowercase hex digits"."""
    def lets_through(self, line, j, why):
        return line[:8] != line[:8].lower() and line[:8].lower() == b"%08x" % crc32(j)


class AcceptsAByteOrderMark(_Lax, App):
    """1.3 (b): "does not start with a byte order mark"."""
    def lets_through(self, line, j, why):
        return j.startswith(b"\xef\xbb\xbf") and line[:8] == b"%08x" % crc32(j)


class AcceptsALoneSurrogate(_Lax, App):
    """1.3 (b2): "a `\\u` escape for a surrogate is allowed only as a high
    surrogate directly followed by a low surrogate"."""
    def lets_through(self, line, j, why):
        return "surrogate" in why


class AcceptsAMemberNameTwice(_Lax, App):
    """1.3 (c): "no object anywhere in `J` has two members with the same
    name"; the last one is kept."""
    def lets_through(self, line, j, why):
        return "member name twice" in why


class RejectsOtherMembers(_Parser, App):
    """1.3 (d): "other members are allowed and ignored"."""
    def parse(self, line):
        edit = parse_line(line)
        names = json.loads(line[9:-1].decode("utf-8", "surrogatepass"),
                           object_pairs_hook=lambda pairs: [n for n, _ in pairs])
        if sorted(names) != ["c", "d", "l", "w"]:
            raise Invalid("other members")
        return edit


class AcceptsAStampAtTheLimit(_Lax, App):
    """1.3 (e): "0 <= value < 2^53"."""
    def lets_through(self, line, j, why):
        if "in range" not in why:
            return False
        data = json.loads(j)
        return all(isinstance(data[n], int) and 0 <= data[n] <= LIMIT for n in "lc")


class AcceptsAnUppercaseInstallId(_Lax, App):
    """1.3 (f): "exactly 16 lowercase hex digits"."""
    def lets_through(self, line, j, why):
        d = json.loads(j).get("d")
        return "16 hex" in why and isinstance(d, str) and len(d) == 16 \
            and all(ch in "0123456789abcdefABCDEF" for ch in d)


class AcceptsTwoWritesToOneField(_Lax, App):
    """1.3 (g): "no two elements have the same `(item, field)`"."""
    def lets_through(self, line, j, why):
        return "two writes to one field" in why


NEW = [cls for cls in list(globals().values())
       if inspect.isclass(cls) and issubclass(cls, App) and cls is not App
       and cls.__module__ == __name__]


# ---- the planted bugs of the other test files -----------------------------

LISTS = ("PLANTED", "PLANTS", "GENTLE_PLANTS", "ROUGH_PLANTS")


def collected():
    """[(name, app class, test module), ...]: every planted bug in the
    lists of harness/tests that is a subclass of the reference.  One that
    is written on `Install` (no folder) is given the folder of `App`."""
    import harness.tests as tests
    found = {}
    for module in sorted(pkgutil.iter_modules(tests.__path__), key=lambda m: m.name):
        if not module.name.startswith("test_") or module.name.startswith("test_compare"):
            continue
        loaded = importlib.import_module("harness.tests." + module.name)
        for name in LISTS:
            for entry in getattr(loaded, name, []):
                cls = entry[0] if isinstance(entry, tuple) else entry
                if not (inspect.isclass(cls) and issubclass(cls, Install)):
                    continue                # a plant of another kind
                if not issubclass(cls, App):
                    cls = type(cls.__name__, (cls, App), {"__doc__": cls.__doc__})
                found.setdefault((module.name, cls.__name__), cls)
    return [("%s.%s" % key, cls, key[0]) for key, cls in found.items()]


def everything():
    """Every plant: [(name, app class), ...], the new ones first."""
    return [("compare." + cls.__name__, cls) for cls in NEW] \
        + [(name, cls) for name, cls, _ in collected()]


# Plants the comparison does not find within measure.BUDGET sequences, and
# why.  test_compare.py holds the list to account: a plant that is not on
# it must be found, and one on it that is found must come off.
_NOT_SHOWN = ("differs from the reference only for a task that is not visible; the "
              "screen has cards, lines, notes and task views of visible tasks only")
_NO_SUCH_EVENT = ("differs only for an argument no event carries: the fields and "
                  "controls above it (fields.py, views.py) clean or refuse it first")
KNOWN_MISSES = {
    # Plants written for the simulator (layer 4), which finds each of them.
    "test_sim_plants.EditsInFolderUnavailableMode": _NO_SUCH_EVENT
        + " (in the mode every control that edits is disabled)",
    "test_sim_plants.StartsATimerOnADoneTask": _NO_SUCH_EVENT
        + " (the `stray` step presses Start where it is not shown; a done task "
        "shows no start control, 10.3, so 6.1 is never reached)",
    "test_fields.CreateStepKeptWhenTheUserCloses":
        "written for the task id of its own test (tid(1)); "
        "compare.CreateStepInputKeptWhenTheUserClosesTheTaskView is the same bug "
        "for any task, and is found",
    "test_steps.MoveBeforeAStepThatIsNotThereGoesToTheEnd": _NO_SUCH_EVENT
        + " (a step dropped before a step that is not a visible step of the task "
        "view: the control of 0.1 refuses it before 3.8 is reached)",
    "test_steps.StepTickToggles": _NO_SUCH_EVENT
        + " (tick on a ticked step: that step shows an un-tick control, and the "
        "control of 0.1 refuses a tick there before 3.8 is reached)",
    "test_lists.CardForADeletedTask": _NOT_SHOWN,
    "test_steps.MoveOnAHiddenTask": _NOT_SHOWN,
    "test_steps.StepsOfAHiddenTaskShown": _NOT_SHOWN,
    "test_steps.StepsOfADeletedTaskShown": _NOT_SHOWN,
    "test_tasks.EditsToADeletedTaskAreRefused": _NOT_SHOWN + ", so no control edits one",
    "test_usually.SamplesIncludeTheTask":
        "counts the task itself as a sample only when it is done, and a done task "
        "has no note (8.4): what it usually takes is shown nowhere",
    "test_lists.DeletedLineWhateverBeforeWas":
        "needs a filled slot of `deleted` whose value before was not false; the only "
        "control that writes `deleted` is Delete, shown for a task that is not deleted",
    "test_screen.JoinedByCommas":
        "changes card_line(), a text for people that screen() does not hold",
    "test_screen.JoinedWithoutSpaces":
        "changes card_line(), a text for people that screen() does not hold",
    "test_tasks.BudgetFillsAnUndoSlot":
        "fills an Undo slot for the budgets, which no line or control offers",
    "test_tasks.CreateStripsOnly": _NO_SUCH_EVENT + " (0.3 is applied to a field's content)",
    "test_tasks.PriorityFiveLevels": _NO_SUCH_EVENT + " (priority 4)",
    "test_tasks.NegativeLengthIsItsSize": _NO_SUCH_EVENT + " (a number field keeps digits)",
    "test_values.StepTaskNull":
        "reads a step whose `task` is null as a step of the task \"null\", which is "
        "no task either: the step is on no task view in both",
    "test_storage_unavailable.EditsInTheMode":
        "edits in the mode of 1.10 only when an edit is attempted there; controls "
        "are disabled and dirty fields dropped, so no event attempts one",
    "test_views.TimePassedDoesNothing":
        "the reference's screen() applies what time_passed applies (refresh), and "
        "the shell of the comparison, like a real one, asks for the screen after "
        "every time_passed and every operation, so no date change goes unseen "
        "between two screens; test_views.test_midnight_that_no_event_saw, which "
        "moves the clock back with no screen asked for, finds this plant",
    "test_storage_unavailable.CatchesUpInsideTheLastStep":
        "needs an edit in the last step of a read pass that stops at step 2 of "
        "1.12: the own log would have to change between the pass's read and its "
        "last step, inside one event",
    # One that a sequence can find and the first 1000 do not (the report
    # of measure.py --budget 5000 --known says where it is found):
    "test_views.ActsAfterTheAppHasEnded":
        "changes what view is kept after the app has ended; screen() is then only "
        "the exit reason, and the next start opens the day view",
    # The design views (docs/PLAN.md D-V-1, D-V-3).
    "test_views.TheOtherDaysTotalDoesNothing":
        "reachable, rare: it needs two of the three days shown over at once and the "
        "panel of one open while the day total of the other is tapped; test_views.py "
        "finds it",
    # Step icons (docs/PLAN.md D-I-5) changed the corpus: plants the earlier
    # corpus found late (sequences 360 and later) it finds later still;
    # measured again after the Done group of 4.1 (#52) and after repeating
    # tasks (D-R-14), still missed.
    "test_hand_order.PosOrdersTasksWithAStart":
        "reachable, rare (not within the first 1000 sequences since step icons changed "
        "the corpus): two tasks with a start time in one part whose `pos` and start "
        "order differ; the M4 scope and test_hand_order.py find it",
    "test_views.ANoteOfAnyTaskInTheTaskView":
        "reachable, rare (not within the first 1000 sequences since step icons changed "
        "the corpus): a task view is open, another card has a note to tap, and the event "
        "says that note was tapped in the task view (the \"stray\" step); test_views.py "
        "finds it",
    # Repeating tasks (docs/PLAN.md D-R-14) changed the corpus: two plants the
    # earlier corpus found late (sequences 469 and 308) it no longer finds within
    # 1000.  The same change took seven plants off this list, which the corpus
    # now finds: a series is a task that is not shown and has an Undo slot and
    # steps (test_lists.LenLineForAHiddenTask, LenLineForADeletedTaskOnly,
    # test_sim_plants.UndoWithoutAnOffer, test_steps.StepOnAHiddenTaskRefused),
    # an icon set on an occurrence is its series' (test_tasks.AnyIconWritten),
    # the `repeat` step presses the number of days in every view
    # (test_views.DayCountInEveryView), and test_fields.SaveWithoutTheCommitBefore.
    "test_card_steps.TickOnAFoldedCard":
        "reachable, rare (not within the first 1000 sequences since repeating tasks "
        "changed the corpus): a tick of a step pressed for a card of the view that is "
        "folded (a press that waited while the card was folded); test_card_steps.py and "
        "the vectors of api_ui find it",
    "test_fields.TodoInputOfAnyName": _NO_SUCH_EVENT
        + " (the corpus names the four inputs of the To-do groups, \"todo0\" to \"todo3\", "
        "only; a core refuses any other index with WP_INVALID_ARGUMENT)",
    # The steps on cards and the step icons with the note's lines of 8.6 (#62)
    # in one corpus: found at sequence 629 without the steps of PR 57.
    "test_usually.LinesSayNoneFree":
        "reachable, rare (not within the first 1000 sequences of the corpus with the "
        "steps on cards and the step icons): an open note with a line of a day that the "
        "usual length would fill exactly (0 min free); test_usually.py and the vectors "
        "of api_ui4 (budget 170) find it",
    # Suggested tasks (4.5, #61) with repeating tasks (docs/PLAN.md D-R-17).
    "test_repeat.RepeatingTaskSuggested":
        "reachable, rare (not within the first 1000 sequences): a series that still "
        "repeats whose key is that of a candidate of 4.5 (occurrences ticked on three "
        "recent days of one weekday, or a next step with its title); test_repeat.py and "
        "the vectors of api_ui_sug (sequences 220 to 340) find it",
    "test_repeat.StoppedSeriesKeepsItsKey":
        "reachable, rare (not within the first 1000 sequences): a series stopped before "
        "today whose key is that of a candidate of 4.5; test_repeat.py and the vectors of "
        "api_ui_sug (sequences 220 to 340) find it",
    "test_repeat.SeriesForgottenByTheNextSteps":
        "reachable, rare (not within the first 1000 sequences): a stopped series with no "
        "visible occurrence in the cache, and an older task whose next step has its "
        "key; test_repeat.py and the vectors of api_ui_sug (sequence 340) find it",
    # The delete control of a To-do card (10.7, #63): found at sequences 479
    # and below 1000 on main; not with the corpus of repeating tasks.
    "test_views.DeleteOnAListedTaskNotShown":
        "reachable, rare (not within the first 1000 sequences since repeating tasks "
        "changed the corpus): a delete pressed for a task of the To-do list while "
        "Settings is shown, where the list and its delete control are not (10.7); "
        "test_views.py finds it",
    "test_views.DeleteOnlyInTheTaskView":
        "reachable, rare (not within the first 1000 sequences since repeating tasks "
        "changed the corpus): the delete of a To-do card with no task view open (10.7); "
        "test_views.py finds it",
    # The glance, the next task and the usual length (docs/PLAN.md D-E-11)
    # changed the corpus and what the reference shows in every view.
    "test_values.StartWithAFraction":
        "raises before it differs: the glance (10.8) shows the card of every task on "
        "today and the next day in every view, so the first screen after a `start` with "
        "a fraction is read formats it (a variant that only raises is not found); "
        "test_values.py finds it",
    "test_usual_length.SuggestionKeepsItsOwnLength":
        "reachable, rare: Add of a suggestion (3.11) whose key has a U (8.2), which "
        "needs two timed done tasks of a key the suggestions of 4.5 offer; "
        "test_usual_length.py and the api_ui_sug vectors find it",
    "test_usual_length.SuggestionWithoutALength":
        "reachable, rare: Add of a suggestion (3.11) whose key has a U (8.2), which "
        "needs two timed done tasks of a key the suggestions of 4.5 offer; "
        "test_usual_length.py and the api_ui_sug vectors find it",
    # Learning beyond the timer (docs/PLAN.md "Learning beyond the timer (edge batch
    # 2)", D-L-10): the typed and typed_undo steps changed the corpus.
    "test_views.ANoteOfAnyTaskInTheTaskView":
        "reachable, rare (not within the first 1000 sequences of the corpus with the "
        "steps of 6.6; found before it): a note opened from a task view for another "
        "task's card; test_views.py finds it",
    "test_steps.RenameCutNotCleanedAgain":
        "reachable, rare (not within the first 1000 sequences of the corpus with the "
        "steps of 6.6; found before it): a step renamed to a text whose first 200 "
        "characters end in white space; test_steps.py finds it",
    "test_learning.EIncludesTypedSegments":
        "reachable, rare: a typed segment of this install that ends after the clock "
        "(a task ticked, then the clock set back, then its time typed and a timer "
        "started); test_learning.py finds it",
    "test_learning.NextSkipsTheCurrentMinute":
        "reachable, rare: the next line read in the very minute a task's start names "
        "(the starts of the corpus are fixed times, its clock moves by fixed steps); "
        "test_learning.py and the api_ui4 vectors find it",
    "test_learning.NextAtTheEndsByTheClock":
        "reachable, rare: a later start on 1970-01-01 or 9999-12-31 with the next line "
        "shown, where the time of day stays at 0 or 1439; test_learning.py finds it",
    "test_learning.SecondSaveWritesADuplicate": _NO_SUCH_EVENT
        + " (the control of 0.1 refuses Save once the task is timed, so the check of "
        "6.6 inside Save is never reached by a press; test_learning.py calls it)",
    "test_learning.TypedFalseAccepted":
        "no step writes a segment with \"typed\": false (2.3 allows only true); the "
        "`odd` step's values do not include it; test_learning.py finds it",
}
