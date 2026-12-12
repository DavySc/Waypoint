"""Reference for repeating tasks: SPEC.md 2.7 and 3.12 (docs/PLAN.md
"Repeating tasks", D-R-1 to D-R-14).

A mixin for `Install` (install.py).  A series is a hidden task; its
occurrences are task items whose ids are a function of the series and the
day (`items.occ_id`), so nothing is ever created ahead and two devices
never make two tasks of one day.  `Install.value` reads an occurrence's
shared fields from its series and its place, while it follows the
series, from the series' place; everything else here is which item an
action writes.
"""

from harness.reference import items

# 2.7: the fields an occurrence reads from its series.
SERIES_FIELDS = frozenset(("title", "created", "icon", "prio", "len", "kept", "repeat"))


class Repeat:
    def _own(self, item, field):
        """The effective value of an item's own field (1.6)."""
        entry = self.cache().get((item, field))
        if entry is not None and items.allowed(item, field, entry[1].value):
            return entry[1].value
        return items.default(item, field)

    def occurrence(self, task):
        """2.7: (S, R) when `task` is the occurrence of series-to-be S on
        rule day R by its id, else None.  Whether S is a series and R a
        rule day decides only whether it is visible."""
        if not isinstance(task, str) or items.kind_of(task) != "t":
            return None
        occ = self._own(task, "occ")
        if occ is not None and items.occ_id(occ["task"], occ["day"]) == task:
            return occ["task"], occ["day"]
        return items.occ_known(task)

    def is_series(self, task):
        """2.7: a task that is not an occurrence, repeats and is on a day
        (docs/PLAN.md D-R-15: with no day it is a task of the To-do list
        that keeps its rule)."""
        return (items.kind_of(task) == "t" and self.occurrence(task) is None
                and self._own(task, "repeat") is not None
                and self._own(task, "place") is not None)

    def series_of(self, task):
        """The item that holds what `task` shows of its content: its series
        for an occurrence, else itself."""
        occ = self.occurrence(task)
        return task if occ is None else occ[0]

    def live_series(self, task):
        """A series whose occurrences can be visible (2.6, 2.7)."""
        return (self.is_series(task) and self._own(task, "title") != ""
                and not self._own(task, "deleted"))

    def still_repeats(self, series, today):
        """4.5 (docs/PLAN.md D-R-17): a series with no `until`, or whose
        `until` or first day is not before `today`."""
        until = self._own(series, "repeat")["until"]
        return (until is None or until >= today
                or self._own(series, "place")["day"] >= today)

    def is_rule_day(self, series, day):
        return self.is_series(series) and items.rule_day(
            self._own(series, "repeat"), self._own(series, "place")["day"], day)

    def follows(self, task):
        """2.7: an occurrence with no allowed `place` entry."""
        if self.occurrence(task) is None:
            return False
        entry = self.cache().get((task, "place"))
        return entry is None or not items.allowed(task, "place", entry[1].value)

    def occurrence_value(self, task, field):
        """`Install.value` of an occurrence (2.7)."""
        series, day = self.occurrence(task)
        if field in SERIES_FIELDS:
            return self._own(series, field)
        if field == "place" and self.follows(task):
            place = self._own(series, "place")
            if place is None:
                return {"day": day, "part": 0, "start": None, "at": 0}
            return {"day": day, "part": place["part"], "start": place["start"],
                    "at": place["at"]}
        return self._own(task, field)

    def occurrence_visible(self, task):
        series, day = self.occurrence(task)
        return (self.live_series(series) and self.is_rule_day(series, day)
                and not self._own(task, "deleted"))

    def occurrences_on(self, day):
        """4.2: the occurrences of rule day `day` that have no entry at all
        (those that have one are tasks of `task_ids`)."""
        have = set(self.task_ids())
        out = []
        for series in have:
            if self.is_series(series) and self.is_rule_day(series, day):
                task = items.occ_id(series, day)
                if task not in have:
                    out.append(task)
        return out

    def step_ticked(self, task, step):
        """4.3: a step ticked on `task`: its tick on an occurrence, else its
        `done`."""
        if self.occurrence(task) is not None:
            return self._own(task, step)
        return self.value(step, "done")

    def occ_writes(self, task):
        """2.7: the `occ` write that comes right before an edit's first
        write naming an occurrence; none for another task."""
        occ = self.occurrence(task)
        if occ is None:
            return []
        return [(task, "occ", {"task": occ[0], "day": occ[1]})]

    def with_occ(self, writes):
        """`writes` with the `occ` write of each occurrence they name put
        right before its first write."""
        out, seen = [], set()
        for write in writes:
            if write[0] not in seen and items.kind_of(write[0]) == "t":
                seen.add(write[0])
                if write[1] != "occ":
                    out += self.occ_writes(write[0])
            out.append(write)
        return out

    # ---- 3.12 ----------------------------------------------------------------

    def repeat_shown(self, task):
        """3.12: the rule the control shows: an `every` of 2.1, or None for
        Never."""
        occ = self.occurrence(task)
        if occ is None:
            return None
        repeat = self._own(occ[0], "repeat")
        if repeat is None or (repeat["until"] is not None and repeat["until"] <= occ[1]):
            return None
        return repeat["every"]

    def has_repeat_control(self, task):
        """3.12: shown for a task on a day and for an occurrence."""
        return self.occurrence(task) is not None or self.value(task, "place") is not None

    def set_repeat(self, task, every):
        """3.12.  `every` one of items.REPEATS, or None for Never."""
        if every is not None and every not in items.REPEATS:
            raise ValueError("not a repeat of 3.12: %r" % (every,))
        now = self.now()
        occ = self.occurrence(task)
        if occ is not None:
            series, day = occ
            repeat = self._own(series, "repeat")
            if every is None:
                if repeat is None:
                    return
                new = {"every": repeat["every"], "until": day}
            else:
                new = {"every": every, "until": None}
            self._act(now, [(series, "repeat", new)])
            return
        place = self.value(task, "place")
        if every is None or place is None:
            return
        first = items.occ_id(task, place["day"])
        writes = [(task, "repeat", {"every": every, "until": None}),
                  (first, "occ", {"task": task, "day": place["day"]}),
                  (first, "done", self.value(task, "done")),
                  (first, "pos", self.value(task, "pos"))]
        writes += [(first, s, True) for s in self.steps(task) if self.value(s, "done")]
        self._act(now, writes + self._timer_rule(task, now))
