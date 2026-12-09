"""Planted bugs for the simulator (STYLE.md TEST-5, HARNESS.md layer 5).

Each plant is the reference `App` with one thing wrong.  `PLANTS` lists,
for each, the run kinds it is looked for in and the guarantees (or, for
the few bugs no guarantee table covers, the rules) whose assertion may
catch it.  test_sim_plants.py asserts that the simulator finds each one
within a fixed number of seeds and fails on one of those names.
"""

from harness.fakes.interfaces import FolderError
from harness.reference import install, items, storage
from harness.reference.line import crc32, equal, parse_line
from harness.reference.merge import _rank, greatest_lc
from harness.reference.storage import App
from harness.reference.timer import MINUTE
from harness.tests.storage_kit import valid_lines


# ---- merge (1.5) -----------------------------------------------------------

class LastLineReadWins(App):
    def cache(self):
        out = {}
        for e in self.edits:
            for w in e.writes:
                out[w.item, w.field] = (e, w)
        return out


class ComparesStampsOnly(App):
    """Equal stamps: the write read first stays, whatever its value."""

    def cache(self):
        out = {}
        for e in self.edits:
            for w in e.writes:
                key = (w.item, w.field)
                if key not in out or e.stamp > out[key][0].stamp:
                    out[key] = (e, w)
        return out


class ComparesLAndDOnly(App):
    """The counter `c` is left out of the comparison."""

    def cache(self):
        out = {}
        for e in self.edits:
            for w in e.writes:
                key = (w.item, w.field)
                if key not in out or (e.l, e.d, w.value_bytes) > (
                        out[key][0].l, out[key][0].d, out[key][1].value_bytes):
                    out[key] = (e, w)
        return out


class AppliesOnlyTheFirstWriteOfOthers(App):
    """An edit of another install is applied in part (S5)."""

    def cache(self):
        out = {}
        for e in self.edits:
            for w in (e.writes if e.d == self.id else e.writes[:1]):
                key = (w.item, w.field)
                if key not in out or _rank(e, w) > _rank(*out[key]):
                    out[key] = (e, w)
        return out


# ---- reading (1.7) ---------------------------------------------------------

class ReadsBytesAfterTheLastNewline(App):
    def _read_log(self, name, data, counting):
        super()._read_log(name, data + b"\n", counting)


class ReadsOnlyPlainLogNames(App):
    """Conflict copies and `.from-` copies are not read (1.1)."""

    def _read_logs(self):
        folder = self._folder()
        hidden = {n: folder.files.pop(n) for n in list(folder.files)
                  if len(n) != 20}
        try:
            return super()._read_logs()
        finally:
            folder.files.update(hidden)


class StopsAtADamagedLine(App):
    def _read_log(self, name, data, counting):
        good = b""
        for raw in data.split(b"\n")[:-1]:
            if not valid_lines(raw + b"\n"):
                break
            good += raw + b"\n"
        super()._read_log(name, good, counting)


class ResumeTestIgnoresHead(App):
    def _read_log(self, name, data, counting):
        pos, _ = self.store.logs.get(name, (0, 0))
        if len(data) >= pos:
            self.store.logs[name] = (pos, crc32(data[:pos]))
        super()._read_log(name, data, counting)


class RebuildKeepsTheOldLines(App):
    def _new_cache(self):
        old = list(self.store.lines) if self.store is not None else []
        made = super()._new_cache()
        if made:
            self.store.lines.extend(old)
        return made


class ReportsLCOfOwnLinesOnly(App):
    """(L, C) as shown leaves out the lines of other installs (S2)."""

    def newest_lc(self):
        return max(((e.l, e.c) for e in self.edits if e.d == self.id), default=(0, 0))


# ---- stamps (1.11, 1.12 step 3) --------------------------------------------

class _Stamped(App):
    """An App whose edits take their stamp from `_stamp`."""

    def _stamp(self, cache, now):
        raise NotImplementedError

    def edit(self, now, writes):
        saved = install.next_stamp
        install.next_stamp = lambda cache, now_, _id: self._stamp(cache, now_)
        try:
            return super().edit(now, writes)
        finally:
            install.next_stamp = saved


class StampFromTheBareClock(_Stamped):
    def _stamp(self, cache, now):
        return (now, 0, self.id)


class CounterNotIncremented(_Stamped):
    def _stamp(self, cache, now):
        big_l, big_c = greatest_lc(cache)
        return (now, 0, self.id) if now > big_l else (big_l, big_c, self.id)


class StampFromOwnLinesOnly(_Stamped):
    def _stamp(self, cache, now):
        big_l, big_c = max(((e.l, e.c) for e, _ in cache.values() if e.d == self.id),
                           default=(0, 0))
        return (now, 0, self.id) if now > big_l else (big_l, big_c + 1, self.id)


# ---- writing and crashes (1.8, 1.12) ---------------------------------------

class EditsWithoutCatchingUp(App):
    """No step 2 of 1.12."""

    def edit(self, now, writes):
        log = self._own_log()
        if log is not None and not self.unavailable:
            self.store.logs[self.own] = (len(log), crc32(log))
        return super().edit(now, writes)


class NoRepairAtStart(App):
    def _open_folder(self):
        saved, self._repair = self._repair, lambda: True
        try:
            super()._open_folder()
        finally:
            self._repair = saved


class _Folder:
    """A folder as an App sees it, with one call changed."""

    def __init__(self, folder, app):
        self._real = folder
        self._app = app

    def __getattr__(self, name):
        return getattr(self._real, name)


class AppliesBeforeTheAppend(App):
    """The cache is changed first, the line appended after it."""

    def _folder(self):
        real = super()._folder()
        app = self

        class Early(_Folder):
            def append(self, name, data):
                if name == app.own and data != b"\n":
                    app.store.lines.append(parse_line(data))
                    app._folded = (-1, {})
                real.append(name, data)
        return Early(real, self)


class IgnoresAFailedFlush(App):
    def _folder(self):
        real = super()._folder()

        class NoFlushError(_Folder):
            def flush(self, name):
                try:
                    real.flush(name)
                except FolderError:
                    pass
        return NoFlushError(real, self)


class IgnoresAShortWrite(App):
    def _folder(self):
        real = super()._folder()

        class NoAppendError(_Folder):
            def append(self, name, data):
                try:
                    real.append(name, data)
                except FolderError:
                    pass
        return NoAppendError(real, self)


class EditsInFolderUnavailableMode(App):
    def edit(self, now, writes):
        saved, self.unavailable = self.unavailable, False
        try:
            return super().edit(now, writes)
        finally:
            self.unavailable = self.unavailable or saved


class TickEndsTheTimerInASecondEdit(App):
    """One user action, two edits (1.12, S5)."""

    def tick(self, task):
        now = self.now()
        self._act(now, [(task, "done", now)])
        rest = self._timer_rule(task, now)
        if rest:
            self.edit(now, rest)


class FolderChangeCopiesOnlyTheOwnLog(App):
    def change_folder(self, path):
        source = self._folder()
        hidden = {n: source.files.pop(n) for n in list(source.files) if n != self.own}
        try:
            return super().change_folder(path)
        finally:
            source.files.update(hidden)


class NoLock(App):
    def __init__(self, clock, rng, private, disk):
        private.release_lock()
        super().__init__(clock, rng, private, disk)


# ---- undo (section 7) ------------------------------------------------------

class UndoRestoresTheDefault(App):
    def undo(self, task, field):
        if self.undo_offered(task, field):
            _, after, stamp = self._slots()[task, field]
            self._slots()[task, field] = (items.default(task, field), after, stamp)
        super().undo(task, field)


class UndoAlsoResetsThePriority(App):
    """Undo touches another field."""

    def undo(self, task, field):
        if not self.undo_offered(task, field):
            return
        before = self._slots()[task, field][0]
        outcome, _, _ = self.edit(self.now(), [(task, field, before), (task, "prio", 0)])
        if outcome in ("written", "dropped"):
            del self._slots()[task, field]


class UndoSlotsSurviveTheDateChange(App):
    def _slots(self):
        return self._slot


class UndoOfferIgnoresTheStamp(App):
    def undo_offered(self, task, field):
        slot = self._slots().get((task, field))
        entry = self.cache().get((task, field))
        return slot is not None and entry is not None and equal(entry[1].value, slot[1])


class NoUndoForDelete(App):
    def _act(self, now, writes, creating=False):
        outcome = super()._act(now, writes, creating)
        for item, field, _ in writes:
            if field == "deleted":
                self._slots().pop((item, field), None)
        return outcome


class UndoForCreate(App):
    def _act(self, now, writes, creating=False):
        return super()._act(now, writes, False)


class UndoWithinADay(App):
    def _act(self, now, writes, creating=False):
        saved = items.day_of
        items.day_of = lambda place: object()
        try:
            return super()._act(now, writes, creating)
        finally:
            items.day_of = saved


class UndoFillsASlot(App):
    """After Undo, Undo is on offer again."""

    def undo(self, task, field):
        if self.undo_offered(task, field):
            self._act(self.now(), [(task, field, self._slots()[task, field][0])])


class UndoWithoutAnOffer(App):
    """Undo acts on a slot whose write no longer holds the field."""

    def undo(self, task, field):
        slot = self._slots().get((task, field))
        if slot is not None:
            outcome, _, _ = self.edit(self.now(), [(task, field, slot[0])])
            if outcome in ("written", "dropped"):
                del self._slots()[task, field]


class UndoOnOfferDoesNothing(App):
    """An Undo that is on offer writes nothing (7.3)."""

    def undo(self, task, field):
        pass


# ---- does the day fit (section 5) ------------------------------------------

class BlueLooksAtTheSourceDayOnly(App):
    def offers(self, day):
        out = super().offers(day)
        for offer in out:
            offer["blue"] = not offer["first_amber"]
        return out


class LoadSkipsDoneTasks(App):
    def free(self, day):
        budget = self.value("settings", "budget")[items.to_date(day).weekday()]
        return budget - sum(self.value(t, "len") for t in self.tasks_on(day)
                            if self.value(t, "done") is None)


class _MoreOffers(App):
    """Also offers the tasks of an over day for which `_also` holds."""

    def _also(self, task):
        raise NotImplementedError

    def offers(self, day):
        out = super().offers(day)
        if day >= self.today() and items.day_after(day) and self.free(day) < 0:
            have = {o["task"] for o in out}
            for task in self.tasks_on(day):
                if task not in have and self._also(task):
                    out.append({"task": task, "blue": False, "first_amber": True,
                                "len": self.value(task, "len")})
        return out


class OffersDoneTasks(_MoreOffers):
    def _also(self, task):
        return (self.value(task, "done") is not None and self.value(task, "len") > 0
                and self.value(task, "place")["start"] is None)


class OffersTheTimedTask(_MoreOffers):
    def _also(self, task):
        run = self.own_run()
        return (run is not None and run["task"] == task
                and self.value(task, "done") is None and self.value(task, "len") > 0
                and self.value(task, "place")["start"] is None)


class OffersTasksWithAStartTime(_MoreOffers):
    def _also(self, task):
        run = self.own_run()
        return (self.value(task, "done") is None and self.value(task, "len") > 0
                and self.value(task, "place")["start"] is not None
                and (run is None or run["task"] != task))


class OffersOnDaysBeforeToday(App):
    def offers(self, day):
        self.today = lambda: "0000-00-00"
        try:
            return super().offers(day)
        finally:
            del self.today


class MoveLandsTwoDaysLater(App):
    def move(self, task, day):
        if all(o["task"] != task for o in self.offers(day)):
            return
        place = self.value(task, "place")
        now = self.now()
        after = items.day_after(items.day_after(day))
        self._act(now, [(task, "place", {"day": after, "part": place["part"],
                                         "start": None, "at": now})])


class MoveActsWithoutAnOffer(App):
    def move(self, task, day):
        place = self.value(task, "place")
        if place is None or place["day"] != day or items.day_after(day) is None:
            return
        now = self.now()
        self._act(now, [(task, "place", {"day": items.day_after(day),
                                         "part": place["part"], "start": None,
                                         "at": now})])


class MoveClearsTheLength(App):
    def move(self, task, day):
        if all(o["task"] != task for o in self.offers(day)):
            return
        place = self.value(task, "place")
        now = self.now()
        self._act(now, [(task, "place", {"day": items.day_after(day),
                                         "part": place["part"], "start": None,
                                         "at": now}), (task, "len", 0)])


# ---- timer (section 6) -----------------------------------------------------

class StartIgnoresTheLastEnd(App):
    """A new run starts at now, not at max(now, E)."""

    def last_end(self):
        return 0


class Rule1EndsAtNow(App):
    def end_after_read_pass(self, now):
        run = self.own_run()
        if run is not None and self._task_done(run["task"]) is not None:
            self.edit(now, self._end_writes(run, now, now))
            return
        super().end_after_read_pass(now)


class Rule3ForAnyOtherRun(App):
    """Rule 3 of 6.3 without "greater stamp"."""

    def _newer_run(self):
        best = None
        for (item, field), (_, write) in sorted(self.cache().items()):
            if items.kind_of(item) == "r" and field == "run" and item != "r" + self.id \
                    and self.value(item, "run") is not None:
                best = write.value
        return best


class NoRule3(App):
    def _newer_run(self):
        return None


class NoRule2(App):
    """A timer on a task that is not visible runs on."""

    def end_after_read_pass(self, now):
        run = self.own_run()
        if run is not None and self._task_done(run["task"]) is None \
                and not self._task_visible(run["task"]):
            return
        super().end_after_read_pass(now)


class TickLeavesTheTimerRunning(App):
    def tick(self, task):
        now = self.now()
        self._act(now, [(task, "done", now)])


class WritesSegmentsOfNoLength(App):
    def _end_writes(self, run, now, x):
        e = max(run["start"], min(x, now))
        return [("g" + self.rng.bytes(8).hex(), "seg",
                 {"task": run["task"], "by": self.id, "start": run["start"], "end": e}),
                ("r" + self.id, "run", None)]


class CorrectionEndsAtNow(App):
    def save_minutes(self, m):
        run = self.own_run()
        now = self.now()
        if run is None or not self._question(run, now):
            return
        if m is None or not 0 <= m <= self._elapsed(run, now):
            return
        self._act(now, self._end_writes(run, now, now))


class CorrectionRoundsUpAMinute(App):
    def save_minutes(self, m):
        run = self.own_run()
        now = self.now()
        if run is None or not self._question(run, now):
            return
        if m is None or not 0 <= m <= self._elapsed(run, now):
            return
        self._act(now, self._end_writes(run, now, run["start"] + (m + 1) * MINUTE))


class SegmentStartsAMinuteEarly(App):
    def _end_writes(self, run, now, x):
        writes = super()._end_writes(run, now, x)
        for _, field, value in writes:
            if field == "seg":
                value["start"] = max(0, value["start"] - MINUTE)
        return writes


class StopLeavesTheRun(App):
    def stop_timer(self):
        run = self.own_run()
        if run is None:
            return
        now = self.now()
        self._act(now, self._end_writes(run, now, now)[:-1])


class EndIsNotBroughtBelowNow(App):
    """e = max(start, x) without min(x, now)."""

    def _end_writes(self, run, now, x):
        return super()._end_writes(run, max(now, x), x)


class EndIsNotBroughtAboveStart(App):
    """e = min(x, now) without max(start, ...): a segment can end before
    it starts, or start late."""

    def _end_writes(self, run, now, x):
        e = min(x, now)
        writes = []
        if e != run["start"]:
            writes.append(("g" + self.rng.bytes(8).hex(), "seg",
                           {"task": run["task"], "by": self.id,
                            "start": min(run["start"], e), "end": max(run["start"], e)}))
        writes.append(("r" + self.id, "run", None))
        return writes


class SwitchDropsTheOldSegment(App):
    """Starting a timer on another task loses the time of the old one."""

    def start_timer(self, task):
        run = self.own_run()
        if run is not None and run["task"] != task and self._task_visible(task) \
                and self._task_done(task) is None:
            now = self.now()
            self._act(now, [("r" + self.id, "run",
                             {"task": task, "start": max(now, self.last_end())})])
            return
        super().start_timer(task)


class StartsATimerOnADoneTask(App):
    def start_timer(self, task):
        if self._task_visible(task) and self._task_done(task) is not None \
                and self.own_run() is None:
            now = self.now()
            self._act(now, [("r" + self.id, "run",
                             {"task": task, "start": max(now, self.last_end())})])
            return
        super().start_timer(task)


class ShowsNoTimerAfterARestart(App):
    """The timer shown is kept in memory, not read from the run entry."""

    def own_run(self):
        if not self.__dict__.get("_started"):
            return None
        return super().own_run()

    def start_timer(self, task):
        self._started = True
        super().start_timer(task)


# ---- flushing (1.8, 1.12 step 5) -------------------------------------------------

class _FlushesNothing:
    def __init__(self, real):
        self.real = real

    def __getattr__(self, name):
        return getattr(self.real, name)

    def flush(self, name):
        pass


class EditWithoutFlush(App):
    """1.12 step 5: "append ... and flush"; the line is never flushed."""

    def edit(self, now, writes):
        self._folder = lambda: _FlushesNothing(App._folder(self))
        try:
            return super().edit(now, writes)
        finally:
            del self._folder


class RepairWithoutFlush(App):
    """1.8: "append one `\\n` byte and flush"; it is not flushed."""

    def _repair(self):
        self._folder = lambda: _FlushesNothing(App._folder(self))
        try:
            return super()._repair()
        finally:
            del self._folder


# ---- the card (4.4) ----------------------------------------------------------------

class CardShowsNoStart(App):
    """The card of a task with a start time shows none.  (Not in PLANTS:
    the comparison of layer 3, which takes every plant of PLANTS, has its
    own plants of 4.4; this one is for the simulator's M1 through the
    core's Install, which reads start times off the screen.)"""

    def card(self, task):
        shown = super().card(task)
        if shown is not None:
            shown = dict(shown, start=None)
        return shown


# ---- the local date (2.1, 7.4) -------------------------------------------------

class TimeZoneReadOnceAtStart(App):
    """The UTC offset is read once, when the app starts: a change of time
    zone or of daylight saving time leaves the local date as it was."""

    def today(self):
        if "_zone" not in self.__dict__:
            self._zone = self.clock.utc_offset_min
        day = (self.clock.now_ms + self._zone * MINUTE) // 86_400_000
        first = items.FIRST_DAY.toordinal()
        return items.to_day(items.FIRST_DAY.fromordinal(
            min(max(first + day, first), items.LAST_DAY.toordinal())))


# ---- the list ----------------------------------------------------------------

GENTLE = ("calm", "equal", "skew")
ANY = ("calm", "equal", "skew", "jumps", "shared", "rough", "chaos")

# (plant, the run kinds it is looked for in, the names that may catch it)
PLANTS = [
    (LastLineReadWins, GENTLE, {"S1"}),
    (ComparesStampsOnly, ("shared", "chaos"), {"S1"}),
    (ComparesLAndDOnly, GENTLE, {"S1"}),
    (AppliesOnlyTheFirstWriteOfOthers, GENTLE, {"S5"}),
    (ReadsBytesAfterTheLastNewline, GENTLE, {"S1", "1.7"}),
    (ReadsOnlyPlainLogNames, ("equal", "skew", "shared"), {"S1", "S4", "1.7"}),
    (StopsAtADamagedLine, ("rough", "chaos", "equal"), {"S1", "1.7"}),
    (ResumeTestIgnoresHead, ("equal", "skew", "rough"), {"S1", "1.7"}),
    (RebuildKeepsTheOldLines, ("equal", "skew", "rough"), {"S1"}),
    (ReportsLCOfOwnLinesOnly, GENTLE, {"S2"}),
    (StampFromTheBareClock, ("skew", "jumps", "equal"), {"S3"}),
    (CounterNotIncremented, GENTLE, {"S3"}),
    (StampFromOwnLinesOnly, ("skew", "jumps"), {"S3"}),
    (EditsWithoutCatchingUp, ("equal", "skew", "rough"), {"S3", "S1"}),
    (NoRepairAtStart, ("equal", "skew"), {"S3", "S1", "1.7", "1.10", "1.12"}),
    (AppliesBeforeTheAppend, ("equal", "skew"), {"S1", "S5"}),
    (IgnoresAFailedFlush, ("equal", "skew"), {"1.12"}),
    (IgnoresAShortWrite, ("equal", "skew"), {"1.12", "1.7", "S1"}),
    (EditsInFolderUnavailableMode, ("equal", "skew"), {"1.10"}),
    (TickEndsTheTimerInASecondEdit, GENTLE, {"S5"}),
    (FolderChangeCopiesOnlyTheOwnLog, GENTLE, {"3.10"}),
    (NoLock, GENTLE, {"1.13"}),
    (UndoRestoresTheDefault, GENTLE, {"U2"}),
    (UndoAlsoResetsThePriority, GENTLE, {"U2"}),
    (UndoSlotsSurviveTheDateChange, GENTLE, {"U4"}),
    (UndoOfferIgnoresTheStamp, GENTLE, {"U1"}),
    (NoUndoForDelete, GENTLE, {"U3"}),
    (UndoForCreate, GENTLE, {"U3"}),
    (UndoWithinADay, GENTLE, {"U3"}),
    (UndoFillsASlot, GENTLE, {"U2"}),
    (UndoWithoutAnOffer, GENTLE, {"U1"}),
    (UndoOnOfferDoesNothing, GENTLE, {"7.3"}),
    (BlueLooksAtTheSourceDayOnly, GENTLE, {"M1c", "M4"}),
    (LoadSkipsDoneTasks, GENTLE, {"M1b"}),
    (OffersDoneTasks, GENTLE, {"M2"}),
    (OffersTheTimedTask, GENTLE, {"M2"}),
    (OffersTasksWithAStartTime, GENTLE, {"M2"}),
    (OffersOnDaysBeforeToday, GENTLE, {"M2"}),
    (MoveLandsTwoDaysLater, GENTLE, {"M2"}),
    (MoveActsWithoutAnOffer, GENTLE, {"M2"}),
    (MoveClearsTheLength, GENTLE, {"M2"}),
    (StartIgnoresTheLastEnd, ("jumps",), {"T3"}),
    (Rule1EndsAtNow, GENTLE, {"T2b"}),
    (Rule3ForAnyOtherRun, GENTLE, {"T2b"}),
    (NoRule3, GENTLE, {"T6", "6.3"}),
    (NoRule2, GENTLE, {"6.3"}),
    (TickLeavesTheTimerRunning, GENTLE, {"T1"}),
    (WritesSegmentsOfNoLength, GENTLE, {"T2"}),
    (CorrectionEndsAtNow, GENTLE, {"T2b"}),
    (CorrectionRoundsUpAMinute, GENTLE, {"T2b"}),
    (SegmentStartsAMinuteEarly, GENTLE, {"T4"}),
    (StopLeavesTheRun, GENTLE, {"T5"}),
    (EndIsNotBroughtBelowNow, ("skew",), {"T2b"}),
    (EndIsNotBroughtAboveStart, ("skew", "equal"), {"T2", "T2b", "T4"}),
    (SwitchDropsTheOldSegment, GENTLE, {"T4"}),
    (StartsATimerOnADoneTask, GENTLE, {"T1", "T5"}),
    (ShowsNoTimerAfterARestart, GENTLE, {"T5"}),
    (TimeZoneReadOnceAtStart, ("jumps", "chaos"), {"U4", "M2", "M1b", "M1c"}),
    (EditWithoutFlush, ("equal", "skew"), {"1.12"}),
    (RepairWithoutFlush, ("equal", "rough", "chaos"), {"1.12"}),
]
