"""Reference for the lists and for where an undo offer is shown:
SPEC.md section 4 (4.1, 4.2, 4.4; 4.3 is in steps.py) and 7.5; the hand
list of 3.6.

A mixin for `Install` (install.py).  Everything is recomputed from the
cache on each question.
"""

from harness.reference import items

TODO_GROUPS = ((3, "High"), (2, "Medium"), (1, "Low"), (0, "To-do"))


class Lists:
    def todo_list(self):
        """4.1: [(heading, [task, ...]), ...] as shown: the priority groups
        of the tasks not done, then "Done", the tasks ticked since the
        start of today, the last ticked first.  The four priority groups
        are always there; "Done" only when it has a task."""
        out = []
        on_list = [t for t in self.task_ids()
                   if self.visible(t) and self.value(t, "place") is None]
        for prio, heading in TODO_GROUPS:
            group = [t for t in on_list
                     if self.value(t, "done") is None and self.value(t, "prio") == prio]
            group.sort(key=lambda t: self._hand_key(t, self.value(t, "created")))
            out.append((heading, group))
        start = self.today_start()
        done = [t for t in on_list
                if self.value(t, "done") is not None and self.value(t, "done") >= start]
        done.sort(key=lambda t: (-self.value(t, "done"), t.encode()))
        if done:
            out.append(("Done", done))
        return out

    def day_parts(self, day):
        """4.2: the four parts of a day (0 anytime, 1 morning, 2 afternoon,
        3 evening), each a list of tasks in the order shown."""
        def order(task):
            place = self.value(task, "place")
            if place["start"] is not None:
                return (0, (place["start"], place["at"], task.encode()))
            return (1, self._hand_key(task, place["at"]))

        parts = [[], [], [], []]
        for task in self.tasks_on(day):
            parts[self.value(task, "place")["part"]].append(task)
        return [sorted(part, key=order) for part in parts]

    def _hand_key(self, task, then):
        """4.1, 4.2: first the tasks with `pos` > 0, by `pos`, then by
        `then` (`created` or `place.at`), then id; then those with `pos` 0,
        by `then`, then id."""
        pos = self.value(task, "pos")
        return (pos == 0, pos, then, task.encode())

    def card(self, task):
        """4.4: what the card of a task shows of its start time and its
        length: {"start": time of day or None, "len": minutes or None}.
        None for a task that is not visible (it has no card).  The texts
        are 10.7."""
        if not self.visible(task):
            return None
        place = self.value(task, "place")
        length = self.value(task, "len")
        return {"start": None if place is None else place["start"],
                "len": length if length > 0 else None}

    # ---- where an undo offer is shown (7.5) ------------------------------

    def len_undo_line(self, task):
        """7.5: the line on the task's card, or None."""
        series = self.series_of(task)          # 7.5: an occurrence's is its series'
        if not self.visible(task) or not self.undo_offered(series, "len"):
            return None
        before = self._slots()[series, "len"][0]
        if before == 0:
            return "Changed from no length · Undo"
        return "Changed from %s · Undo" % items.minutes_text(before)

    def typed_undo_line(self, task):
        """7.5: the line on the card of a visible task for the typed
        segment (6.6) of `task` on offer with the greatest slot stamp:
        {"item": segment id, "text": "Saved N · Undo"}, or None.  Its Undo
        is `undo(item, "seg")`."""
        if not self.visible(task):
            return None
        mine = [o for o in self._offers("seg") if o[3]["task"] == task]
        if not mine:
            return None
        _, item, _, after = max(mine, key=lambda o: o[0])
        return {"item": item, "text": "Saved %s · Undo"
                % items.minutes_text((after["end"] - after["start"]) // 60000)}

    def _offers(self, field):
        """(slot stamp, task, before, after) of every offer for a field."""
        return [(stamp, task, before, after)
                for (task, f), (before, after, stamp) in self._slots().items()
                if f == field and self.undo_offered(task, field)]

    def moved_line(self, day=None):
        """7.5: the line at the top of a day, or of the To-do list when
        `day` is None: {"task": id, "text": ...}, or None.  Its Undo is
        `undo(task, "place")`."""
        left = [o for o in self._offers("place")
                if self.visible(o[1]) and items.day_of(o[2]) == day]
        if not left:
            return None
        _, task, _, after = max(left, key=lambda o: o[0])
        to = "To-do" if after is None else items.weekday(after["day"])
        return {"task": task,
                "text": "Moved %s to %s · Undo" % (self.value(task, "title"), to)}

    def deleted_line(self):
        """7.5: the line at the bottom of the screen: {"task": id,
        "text": ...}, or None.  Its Undo is `undo(task, "deleted")`."""
        # 7.5: "for the delete on offer with the greatest slot stamp"; a
        # filled slot that is no longer on offer is passed over.
        deletes = [o for o in self._offers("deleted") if o[2] is False]
        if not deletes:
            return None
        _, task, _, _ = max(deletes, key=lambda o: o[0])
        # The task is not visible; its title can be "" (2.1 default).
        return {"task": task,
                "text": "Deleted %s · Undo" % self.value(task, "title")}
