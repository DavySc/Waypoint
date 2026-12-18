"""Reference for one install: the rule book read as plainly as possible.

It keeps every edit it has applied and recomputes everything from them on
each question (HARNESS.md layer 3).

Here and in the mixins: 1.6, 1.11, 1.12 steps 1, 3, 4 and 6, 2.6,
section 3 except 3.10, section 4, section 5, section 6, section 7 (here,
timer.py, edits.py, steps.py, lists.py); section 8 (usually.py); fields,
0.7 (fields.py); the views and what is open on top of them, 10.2, 10.7
and section 9 (views.py); the cards and the whole screen, 10.6, 10.7
(screen.py).  The folder, the cache and read passes (1.7-1.10, 3.10) are
in storage.py.

Two layers.  The methods named after a rule (`tick`, `set_length`,
`create_task`, ...) are the rule alone, whatever is on screen.  What a
user does goes through `press`, `field_changed` and `field_enter`
(views.py, fields.py), which add 0.7 and section 10: is the control
shown and enabled, the commit before the action, what the action closes.
`screen()` (screen.py) is everything shown, as plain data.
"""

from harness.reference import items
from harness.reference.edits import TaskEdits
from harness.reference.export import Export
from harness.reference.fields import Fields
from harness.reference.lists import Lists
from harness.reference.screen import Screen
from harness.reference.suggest import Suggest
from harness.reference.steps import Steps
from harness.reference.line import LIMIT, Invalid, equal, parse_line, write_line
from harness.reference.merge import fold, greatest_lc, next_stamp
from harness.reference.repeat import Repeat
from harness.reference.timer import Timer
from harness.reference.usually import Usually, title_key
from harness.reference.views import Ui, Views
from harness.reference.month import Month
from harness.reference.add import AddSheet

UNDO_MS = 10000                 # 7.4: an undo slot lives this long past its stamp's l
DAY_MS = 86400000               # 1.15: the days of "N days ago"


def last_change_text(l, start):
    """1.15: R, counted in days back from the start of today `start`."""
    if l >= start:
        return "today"
    n = -((l - start) // DAY_MS)        # the least N >= 1 with l >= start - N days
    return "yesterday" if n == 1 else "%d days ago" % n


class Install(Screen, Views, Month, AddSheet, Fields, Usually, Suggest, Timer, TaskEdits, Steps,
              Lists, Export, Repeat):
    def __init__(self, install_id, clock, rng, private=None):
        self.id = install_id
        self.clock = clock
        self.rng = rng
        self.log = bytearray()          # the own log
        self.edits = []                 # every edit applied, only ever added to
        self._folded = (0, {})
        self._slot = {}                 # (task, field) -> (before, after, stamp)
        self._slot_day = None
        self.private = private          # app-private storage, or None
        self._snooze = None             # the snooze (6.5) of an install without storage
        self.last_outcome = None        # of the newest edit a user action made
        self.ui = Ui(self.today())      # 10.1: a start opens the Day view on today

    def clone(self):
        """An independent copy (edits are never changed, so they are shared)."""
        other = type(self)(self.id, self.clock.clone(), self.rng.clone())
        other.log = bytearray(self.log)
        other.edits = list(self.edits)
        other._slot = dict(self._slot)
        other._slot_day = self._slot_day
        other.private = None if self.private is None else self.private.clone()
        other._snooze = self._snooze
        other.ui = self.ui.clone()
        return other

    # ---- state -----------------------------------------------------------

    def cache(self):
        # Recomputed from all edits whenever one was added; kept in between
        # only to save time.
        if self._folded[0] != len(self.edits):
            self._folded = (len(self.edits), fold(self.edits))
        return self._folded[1]

    def apply_line(self, line):
        """Apply one line if it is valid (1.3, 1.5); True if it was."""
        try:
            self.edits.append(parse_line(line))
        except Invalid:
            return False
        return True

    def entry(self, item, field):
        """The stamp of the winning write of a field, or None."""
        found = self.cache().get((item, field))
        return None if found is None else found[0].stamp

    def newest_lc(self):
        """(L, C) of 1.11."""
        return greatest_lc(self.cache())

    def after_read_pass(self, now):
        """The last step of a read pass (1.8): the rules that say "after a
        read pass" (6.3)."""
        self.end_after_read_pass(now)

    def now(self):
        """One clock reading (0.1)."""
        t = self.clock.now()
        return t if 0 <= t < LIMIT else 0

    def today_start(self):
        """The start of today (0.1), replaced like a clock reading."""
        t = self.clock.today_start()
        return t if 0 <= t < LIMIT else 0

    def today(self):
        date = items.FIRST_DAY.fromordinal(
            min(max(items.FIRST_DAY.toordinal() + self.clock.local_day(),
                    items.FIRST_DAY.toordinal()), items.LAST_DAY.toordinal()))
        return items.to_day(date)

    def date_in_range(self):
        """False when today was replaced by 1970-01-01 or 9999-12-31 (0.1)."""
        day = items.FIRST_DAY.toordinal() + self.clock.local_day()
        return items.FIRST_DAY.toordinal() <= day <= items.LAST_DAY.toordinal()

    def time_of_day(self):
        """10.10: the current time of day, the local time of now in whole
        minutes rounded down: the minutes since the start of today, at
        most 1439; 0 when today was replaced by 1970-01-01, 1439 when by
        9999-12-31."""
        if not self.date_in_range():
            return 0 if self.clock.local_day() < 0 else 1439
        return min(1439, max(0, (self.now() - self.today_start()) // 60000))

    def value(self, item, field):
        """The effective value (1.6); of an occurrence as 2.7 says."""
        memo = getattr(self, "_value_memo", None)
        if memo is not None:
            # Inside one screen() (screen.py), where nothing is written.
            key = (item, field)
            if key not in memo:
                memo[key] = self._value(item, field)
            return memo[key]
        return self._value(item, field)

    def _value(self, item, field):
        if items.kind_of(item) == "t" and self.occurrence(item) is not None:
            return self.occurrence_value(item, field)
        entry = self.cache().get((item, field))
        if entry is not None and items.allowed(item, field, entry[1].value):
            return entry[1].value
        return items.default(item, field)

    def edit(self, now, writes):
        """Make one edit (1.12).  Returns (outcome, stamp, writes kept):
        outcome is "written", "dropped" (step 1 left nothing) or "refused"
        (step 3).  With a folder (storage.py) there are more outcomes; for
        every outcome but "written" no stamp and no writes are returned."""
        cache = self.cache()
        kept = self._kept(cache, writes)                                # step 1
        if not kept:
            return "dropped", None, []
        stamp, line = self._stamped(cache, now, kept)                   # steps 3, 4
        if stamp is None:
            return "refused", None, []
        self.log += line                                                # step 5
        self.edits.append(parse_line(line))                             # step 6
        return "written", stamp, kept

    @staticmethod
    def _kept(cache, writes):
        """1.12 step 1: the writes whose value does not equal the raw
        cache value (the default where the cache has none)."""
        kept = []
        for item, field, value in writes:
            entry = cache.get((item, field))
            raw = entry[1].value if entry else items.default(item, field)
            if not equal(value, raw):
                kept.append((item, field, value))
        return kept

    def _stamped(self, cache, now, kept):
        """1.12 steps 3 and 4: (stamp, line), or (None, None) when step 3
        stops.  Used by `App.edit` too, so each step is written once."""
        stamp = next_stamp(cache, now, self.id)
        if stamp is None:
            return None, None
        return stamp, write_line(stamp[0], stamp[1], stamp[2], kept)

    # ---- undo (section 7) ------------------------------------------------

    def _slots(self):
        """The undo slots, emptied when the local date has changed, and
        each emptied once the clock is UNDO_MS past its stamp's `l` (7.4)."""
        if self._slot_day != self.today():
            self._slot_day = self.today()
            self._slot = {}
        self._expire_old_slots()
        return self._slot

    def _expire_old_slots(self):
        """7.4: a slot goes once the clock is UNDO_MS past its stamp's l."""
        now = self.now()
        for key in [k for k, slot in self._slot.items()
                    if slot[2] is not None and slot[2][0] + UNDO_MS <= now]:
            del self._slot[key]

    def undo_expiry(self):
        """The clock time at which the next undo slot is emptied (7.4), or
        None when there is no slot."""
        slots = self._slots()
        ls = [slot[2][0] for slot in slots.values() if slot[2] is not None]
        return min(ls) + UNDO_MS if ls else None

    def _act(self, now, writes, creating=False, fill_slots=True):
        """A user action's edit, filling undo slots as 7.1 says (the edit
        of 3.11 that adds a suggested task fills and empties none)."""
        slots = self._slots()
        writes = self.with_occ(writes)                                  # 2.7
        before = {(i, f): self.value(i, f) for i, f, _ in writes}
        outcome, stamp, kept = self.edit(now, writes)
        self.last_outcome = outcome
        if outcome != "written":
            # Nothing was written: no slot is filled or emptied (1.12
            # steps 5 and 6, section 3 intro).
            return outcome
        if not fill_slots:
            return outcome
        for item, field, value in kept:
            if items.kind_of(item) == "g" and field == "seg" and value.get("typed") is True:
                # 7.1: the `seg` of a segment written by 6.6; before null.
                slots[item, field] = (None, value, stamp)
                continue
            if items.kind_of(item) != "t" or field not in ("place", "len", "deleted"):
                continue
            if creating and field == "len":
                continue                # 7.1: a `len` write made by 3.2 fills no slot
            was = before[item, field]
            if field == "place" and (creating or items.day_of(was) == items.day_of(value)):
                slots.pop((item, field), None)
            else:
                slots[item, field] = (was, value, stamp)
        return outcome

    def undo_offered(self, task, field):
        """7.2."""
        slot = self._slots().get((task, field))
        entry = self.cache().get((task, field))
        return (slot is not None and entry is not None
                and entry[0].stamp == slot[2] and equal(entry[1].value, slot[1]))

    def undo(self, task, field):
        """7.3.  The `len` offer on the card of an occurrence is its
        series' (7.5)."""
        if field == "len":
            task = self.series_of(task)
        if not self.undo_offered(task, field):
            return
        outcome, _, _ = self.edit(self.now(), self.with_occ(
            [(task, field, self._slots()[task, field][0])]))
        # The slot is emptied also when step 1 dropped the write (7.3); it
        # is kept when 1.12 stopped at step 2 or 3 or failed in step 5 or
        # 6 (section 3 intro).
        if outcome in ("written", "dropped"):
            del self._slots()[task, field]

    # ---- items -----------------------------------------------------------

    def task_ids(self):
        memo = getattr(self, "_value_memo", None)
        if memo is not None:
            if "task_ids" not in memo:
                memo["task_ids"] = sorted({i for i, _ in self.cache() if items.kind_of(i) == "t"})
            return list(memo["task_ids"])
        return sorted({i for i, _ in self.cache() if items.kind_of(i) == "t"})

    def visible(self, task):
        """2.6, 2.7."""
        if self.occurrence(task) is not None:
            return self.occurrence_visible(task)
        return (self.value(task, "title") != "" and not self.value(task, "deleted")
                and not self.is_series(task))

    def own_run(self):
        return self.value("r" + self.id, "run")

    # ---- user actions (section 3) ---------------------------------------

    def create_task(self, text, day=None, part=None, prio=0):
        """3.2: on the To-do list with priority `prio`, or in part `part`
        of `day`.  Returns the new id, or None when the text is empty."""
        title = items.clean_title(items.entered_text(text))
        if title == "":
            return None
        now = self.now()
        task = "t" + self.rng.bytes(8).hex()
        writes = [(task, "created", now), (task, "title", title)]
        if day is not None:
            writes.append((task, "place",
                           {"day": day, "part": part, "start": None, "at": now}))
        if prio > 0:
            writes.append((task, "prio", prio))
        usual = self.key_usually(title_key(title))     # 8.2: computed before the edit
        if usual is not None:
            writes.append((task, "len", usual))
        self._act(now, writes, creating=True)
        return task

    def set_length(self, task, minutes):
        """3.3."""
        self._act(self.now(), [(self.series_of(task), "len", min(max(minutes, 0), 1440))])

    def tick(self, task):
        """3.4."""
        now = self.now()
        self._act(now, [(task, "done", now)] + self._timer_rule(task, now))

    def untick(self, task):
        self._act(self.now(), [(task, "done", None)])

    def delete(self, task):
        """3.5."""
        now = self.now()
        self._act(now, [(task, "deleted", True)] + self._timer_rule(task, now))

    def put_on_todo(self, task):
        """3.6, with no position (the task view's "To-do" control)."""
        self._put(task, None, None, False, None)

    def put_on_day(self, task, day, part):
        """3.6, with no position."""
        self._put(task, day, part, False, None)

    def drop_on_todo(self, task, before):
        """3.6: a drop on the To-do list before the card of `before`, or
        at its end when `before` is None."""
        self._put(task, None, None, True, before)

    def drop_on_day(self, task, day, part, before):
        """3.6: a drop on part `part` of `day` before the card of `before`,
        or at the part's end when `before` is None."""
        self._put(task, day, part, True, before)

    def target_list(self, day, part):
        """3.6: the cards a target shows, in order: the To-do list (all
        its groups, 4.1) when `day` is None, else part `part` of `day`
        (4.2)."""
        if day is None:
            return [t for _, group in self.todo_list() for t in group]
        return self.day_parts(day)[part]

    def _put(self, task, day, part, positioned, before):
        """3.6.  `day` None is the To-do list."""
        place = self.value(task, "place")
        if day is None and self.occurrence(task) is not None:
            return                      # 3.6: never on the To-do list
        if not positioned and self.follows(task) and day == place["day"] \
                and part != place["part"]:
            # 3.6: the part of an occurrence that follows its series is
            # the series'.
            series = self.series_of(task)
            own = self.value(series, "place")
            start = own["start"] if own["start"] is not None \
                and items.part_of(own["start"]) == part else None
            self._act(self.now(), [(series, "place", {"day": own["day"], "part": part,
                                                      "start": start, "at": own["at"]})])
            return
        if day is None:
            there = place is None
            new = None
        else:
            there = place is not None and place["day"] == day and place["part"] == part
            if there:
                new = place
            else:
                start = place["start"] if place is not None else None
                if start is not None and items.part_of(start) != part:
                    start = None
                new = {"day": day, "part": part, "start": start, "at": None}
        if not positioned or (new is not None and new["start"] is not None):
            if there:
                return
            now = self.now()
            if new is not None:
                new["at"] = now
            self._act(now, [(task, "place", new), (task, "pos", 0)])
            return
        shown = self.target_list(day, part)
        prio = self.value(task, "prio")
        if day is None:
            def in_hand(t):
                return self.value(t, "prio") == prio
        else:
            def in_hand(t):
                return self.value(t, "place")["start"] is None
        hand = [t for t in shown if t != task and in_hand(t)]
        if before is None:
            k = len(hand)
        else:
            if before not in shown:
                return                  # 0.1: not carried out
            k = len([t for t in shown[:shown.index(before)] if t != task and in_hand(t)])
        order = hand[:k] + [task] + hand[k:]
        if there and order == [t for t in shown if t == task or in_hand(t)]:
            return
        now = self.now()
        writes = []
        if not there:
            if new is not None:
                new["at"] = now
            writes.append((task, "place", new))
        writes += [(t, "pos", n + 1) for n, t in enumerate(order)]
        self._act(now, writes)

    def set_start(self, task, start):
        """3.7.  `start` is a time of day, or None to clear it."""
        place = self.value(task, "place")
        if place is None:
            return
        if self.follows(task):
            task = self.series_of(task)     # 3.7: the series' place
            place = self.value(task, "place")
        part = place["part"] if start is None else items.part_of(start)
        self._act(self.now(), [(task, "place",
                                {"day": place["day"], "part": part,
                                 "start": start, "at": place["at"]})])

    # ---- devices (1.15) --------------------------------------------------

    def set_device_name(self, text):
        """1.15: the interface gives the device's name after a start.  Not
        a user action: one edit with its own "now" when the cleaned name is
        not empty and differs from the effective `name` of this install's
        device item (2.5a); it fills no undo slot and closes nothing.  In
        "Folder unavailable" mode `App.edit` makes no edit."""
        name = items.clean_title(items.entered_text(text))
        item = "d" + self.id
        if name == "" or name == self.value(item, "name"):
            return
        self.edit(self.now(), [(item, "name", name)])

    def device_name(self, install_id):
        """1.15: the effective `name` of the device item of an install id,
        or its first 8 characters when that is ""."""
        return self.value("d" + install_id, "name") or install_id[:8]

    def other_devices(self):
        """1.15: the other devices, ordered by last change descending, then
        id, as (install id, last change)."""
        memo = getattr(self, "_value_memo", None)
        if memo is not None and "other_devices" in memo:
            return memo["other_devices"]
        last = {}
        for edit, _ in self.cache().values():
            if edit.d != self.id and edit.l > last.get(edit.d, -1):
                last[edit.d] = edit.l
        out = sorted(last.items(), key=lambda dl: (-dl[1], dl[0].encode("ascii")))
        if memo is not None:
            memo["other_devices"] = out
        return out

    def last_change_text(self, l):
        """1.15: R of a last change at `l`."""
        return last_change_text(l, self.today_start())

    def device_lines(self):
        """1.15: "This device: <name>", then one line per other device."""
        return ("This device: " + self.device_name(self.id),
                ["%s · last change %s" % (self.device_name(d), self.last_change_text(l))
                 for d, l in self.other_devices()])

    def change_budget(self, index, minutes):
        """3.9.  `index` 0 is Monday."""
        budget = list(self.value("settings", "budget"))
        budget[index] = min(max(minutes, 0), 1440)
        self._act(self.now(), [("settings", "budget", budget)])

    # ---- does the day fit (section 5) -----------------------------------

    def tasks_on(self, day):
        out = []
        for task in self.task_ids() + self.occurrences_on(day):
            place = self.value(task, "place")
            if self.visible(task) and place is not None and place["day"] == day:
                out.append(task)
        return out

    def free(self, day):
        """5.1."""
        budget = self.value("settings", "budget")[items.to_date(day).weekday()]
        return budget - sum(self.value(t, "len") for t in self.tasks_on(day))

    def day_line(self, day):
        """5.2.  Returns (text, amber)."""
        free = self.free(day)
        if free > 0:
            return items.minutes_text(free) + " free", False
        if free == 0:
            return "Fits exactly", False
        return items.minutes_text(-free) + " over", True

    def offers(self, day):
        """5.3-5.5: the panel of a day, in the order shown."""
        after = items.day_after(day)
        if day < self.today() or after is None or self.free(day) >= 0:
            return []
        run = self.own_run()
        out = []
        for task in self.tasks_on(day):
            length = self.value(task, "len")
            if (self.value(task, "done") is not None
                    or self.value(task, "place")["start"] is not None
                    or length == 0 or (run is not None and run["task"] == task)):
                continue
            src = self.free(day) + length
            dst = self.free(after) - length
            name = items.weekday(day)
            if src > 0:
                first = "%s then has %s free" % (name, items.minutes_text(src))
            elif src == 0:
                first = "%s then fits exactly" % name
            else:
                first = "%s is still %s over" % (name, items.minutes_text(-src))
            second = None
            if dst < 0:
                second = "%s would be %s over" % (items.weekday(after),
                                                  items.minutes_text(-dst))
            out.append({"task": task, "title": self.value(task, "title"),
                        "length": items.minutes_text(length), "len": length,
                        "first": first, "first_amber": src < 0,
                        "second": second, "blue": src >= 0 and dst >= 0})
        out.sort(key=lambda o: (not o["blue"], -o["len"], o["task"].encode()))
        return out

    def move(self, task, day):
        """5.6: a tap on Move for `task` in the panel of `day`."""
        if all(o["task"] != task for o in self.offers(day)):
            return
        place = self.value(task, "place")
        now = self.now()
        self._act(now, [(task, "place",
                         {"day": items.day_after(day), "part": place["part"],
                          "start": None, "at": now}),
                        (task, "pos", 0)])
