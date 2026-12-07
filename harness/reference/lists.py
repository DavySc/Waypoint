"""Reference for the lists and for where an undo offer is shown:
SPEC.md section 4 (4.1, 4.2, 4.4; 4.3 is in steps.py) and 7.5.

A mixin for `Install` (install.py).  Everything is recomputed from the
cache on each question.
"""

from harness.reference import items

TODO_GROUPS = ((3, "High"), (2, "Medium"), (1, "Low"), (0, "No priority"))


def _day(place):
    return None if place is None else place["day"]


class Lists:
    def todo_list(self):
        """4.1: [(heading, [task, ...]), ...] as shown; a group with no
        task is left out."""
        out = []
        for prio, heading in TODO_GROUPS:
            group = [t for t in self.task_ids()
                     if self.visible(t) and self.value(t, "place") is None
                     and self.value(t, "prio") == prio]
            group.sort(key=lambda t: (self.value(t, "created"), t.encode()))
            if group:
                out.append((heading, group))
        return out

    def day_parts(self, day):
        """4.2: the four parts of a day (0 anytime, 1 morning, 2 afternoon,
        3 evening), each a list of tasks in the order shown."""
        def order(task):
            place = self.value(task, "place")
            if place["start"] is not None:
                return (0, place["start"], place["at"], task.encode())
            return (1, 0, place["at"], task.encode())

        parts = [[], [], [], []]
        for task in self.tasks_on(day):
            parts[self.value(task, "place")["part"]].append(task)
        return [sorted(part, key=order) for part in parts]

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
        if not self.visible(task) or not self.undo_offered(task, "len"):
            return None
        before = self._slots()[task, "len"][0]
        if before == 0:
            return "Changed from no length · Undo"
        return "Changed from %s · Undo" % items.minutes_text(before)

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
                if self.visible(o[1]) and _day(o[2]) == day]
        if not left:
            return None
        _, task, _, after = max(left, key=lambda o: o[0])
        to = "To-do" if after is None else items.weekday(after["day"])
        return {"task": task,
                "text": "Moved %s to %s · Undo" % (self.value(task, "title"), to)}

    def deleted_line(self):
        """7.5: the line at the bottom of the screen: {"task": id,
        "text": ...}, or None.  Its Undo is `undo(task, "deleted")`."""
        # SPEC? "for the delete with the greatest slot stamp".  Reading 1
        # (taken, as the `place` line says it outright): the greatest
        # among the deletes that are on offer.  Reading 2: the greatest
        # among all filled `deleted` slots, and no line when that one is
        # no longer on offer.
        deletes = [o for o in self._offers("deleted") if o[2] is False]
        if not deletes:
            return None
        _, task, _, _ = max(deletes, key=lambda o: o[0])
        # The task is not visible; its title can be "" (2.1 default).
        return {"task": task,
                "text": "Deleted %s · Undo" % self.value(task, "title")}
