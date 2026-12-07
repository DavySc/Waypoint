"""Reference for the timer and measured time: SPEC.md section 6 and the
parts of 10.3-10.5 that are pure functions of timer state.

`Timer` is mixed into harness.reference.install.Install.  It uses the
install's `id`, `rng`, `now()`, `cache()`, `value()`, `entry()`,
`visible()`, `own_run()`, `edit()` and `_act()`, and two attributes of its
own: `private` (app-private storage, or None) and `_snooze` (the snooze
of an install that was given no storage).
"""

import json

from harness.reference import items

MINUTE = 60_000
SNOOZE_KEY = "snooze"


def union_ms(intervals):
    """The total length of the union of [start, end) intervals (6.4)."""
    total = 0
    reached = None                      # everything before this is counted
    for start, end in sorted(intervals):
        if reached is None or start > reached:
            total += end - start
            reached = end
        elif end > reached:
            total += end - reached
            reached = end
    return total


def minutes_seconds(ms):
    """`M:SS` of 10.4: whole minutes, two-digit seconds, rounded down."""
    seconds = ms // 1000
    return "%d:%02d" % (seconds // 60, seconds % 60)


class Timer:

    # ---- what the rules read ---------------------------------------------

    def segments(self):
        """Every segment (2.3) in the cache, from all installs."""
        out = []
        for item, field in sorted(self.cache()):
            if items.kind_of(item) == "g" and field == "seg":
                seg = self.value(item, "seg")
                if seg is not None:
                    out.append(seg)
        return out

    def last_end(self):
        """E of 6.1: the greatest `end` among this install's segments."""
        return max((seg["end"] for seg in self.segments() if seg["by"] == self.id),
                   default=0)

    # SPEC? 2.4, 6.3, 6.5, 10.3: `run.task` is any string, so a run (written
    # by a device sharing this install id, or by hand) can name something
    # that is not a task id.  Section 2 gives such an item no fields, and
    # the rules do not say what its `done`, `len` and visibility are.
    # Taken literally it has no `done` (rule 1 of 6.3 does not hold), is
    # not a visible task (rule 2 holds) and has no length (`len` 0).  The
    # other reading would be to treat such a run as no run at all.

    def _task_done(self, task):
        return self.value(task, "done") if items.kind_of(task) == "t" else None

    def _task_visible(self, task):
        return items.kind_of(task) == "t" and self.visible(task)

    def _task_len(self, task):
        return self.value(task, "len") if items.kind_of(task) == "t" else 0

    # ---- ending and starting (6.1, 6.2) ----------------------------------

    def _end_writes(self, run, now, x):
        """The writes that end this install's timer with wanted end `x`
        (6.2), in the order of 1.12 step 4: the segment, then `run`."""
        e = max(run["start"], min(x, now))
        writes = []
        if e > run["start"]:
            writes.append(("g" + self.rng.bytes(8).hex(), "seg",
                           {"task": run["task"], "by": self.id,
                            "start": run["start"], "end": e}))
        writes.append(("r" + self.id, "run", None))
        return writes

    def _timer_rule(self, task, now):
        """The timer rule of section 3: the writes a tick or delete of
        `task` adds to its edit (6.2, `x` = now)."""
        run = self.own_run()
        if run is None or run["task"] != task:
            return []
        return self._end_writes(run, now, now)

    def start_timer(self, task):
        """6.1."""
        if not self._task_visible(task) or self._task_done(task) is not None:
            return
        run = self.own_run()
        if run is not None and run["task"] == task:
            return
        now = self.now()
        last = self.last_end()
        writes = []
        if run is not None:
            # The old timer ends in the same edit; its `run = null` is
            # left out.
            writes = self._end_writes(run, now, now)[:-1]
            for _, _, seg in writes:
                last = max(last, seg["end"])
        writes.append(("r" + self.id, "run", {"task": task, "start": max(now, last)}))
        self._act(now, writes)

    def stop_timer(self):
        """6.2, "The user stops it"."""
        run = self.own_run()
        if run is None:
            return
        now = self.now()
        self._act(now, self._end_writes(run, now, now))

    # ---- after a read pass (6.3) -----------------------------------------

    def _newer_run(self):
        """Rule 3 of 6.3: the other install's run that ends this install's
        timer, or None."""
        cache = self.cache()
        own = cache["r" + self.id, "run"][0].stamp
        best = None
        for item, field in cache:
            if items.kind_of(item) != "r" or field != "run" or item == "r" + self.id:
                continue
            edit, write = cache[item, field]
            if self.value(item, "run") is None or not edit.stamp > own:
                continue
            # SPEC? 6.3 rule 3: "the one with the greatest stamp" does not
            # say which when two other runs carry the same stamp (one line
            # that writes two run items; no install writes such a line).
            # Taken here: the greater by the order of 1.5, stamp then the
            # bytes of the value.  The other reading would be the order of
            # the item ids.
            rank = (edit.stamp, write.value_bytes)
            if best is None or rank > best[0]:
                best = (rank, write.value)
        return None if best is None else best[1]

    def end_after_read_pass(self, now):
        """6.3: the three tests, in order; the timer ends at the first
        that holds."""
        run = self.own_run()
        if run is None:
            return
        done = self._task_done(run["task"])
        if done is not None:                                    # rule 1
            x = done
        elif not self._task_visible(run["task"]):               # rule 2
            x = now
        else:                                                   # rule 3
            other = self._newer_run()
            if other is None:
                return
            x = other["start"]
        self.edit(now, self._end_writes(run, now, x))

    # ---- measured minutes (6.4) ------------------------------------------

    def measured_minutes(self, task):
        """6.4."""
        return union_ms((seg["start"], seg["end"]) for seg in self.segments()
                        if seg["task"] == task) // MINUTE

    # ---- forgotten timer (6.5) -------------------------------------------

    def _elapsed(self, run, now):
        return max(0, (now - run["start"]) // MINUTE)

    def elapsed_minutes(self):
        """Elapsed minutes of the running timer (6.5), or None."""
        run = self.own_run()
        return None if run is None else self._elapsed(run, self.now())

    def threshold(self, task):
        """T of 6.5."""
        length = self._task_len(task)
        return max(2 * length, length + 30) if length > 0 else 120

    def _stored_snooze(self):
        if self.private is None:
            return self._snooze
        raw = self.private.get(SNOOZE_KEY)
        return None if raw is None else tuple(json.loads(raw))

    def _store_snooze(self, pair):
        if self.private is None:
            self._snooze = pair
        else:
            self.private.put(SNOOZE_KEY, json.dumps(list(pair)).encode("ascii"))

    def snooze(self):
        """The snooze (start, minutes) while it counts (6.5), else None."""
        # SPEC? 6.5: the snooze is compared with `run.start` only and is
        # never cleared.  A new run can have the `start` of the run the
        # snooze was made for (the clock went back, the old timer ended at
        # its start, the new run starts at max(now, E) = that same time).
        # Taken literally the old snooze then counts for the new run.  The
        # other reading would be that a snooze ends with its timer.
        run = self.own_run()
        pair = self._stored_snooze()
        if run is None or pair is None or pair[0] != run["start"]:
            return None
        return pair

    def _question(self, run, now):
        if run is None:
            return False
        snooze = self.snooze()
        limit = snooze[1] if snooze is not None else self.threshold(run["task"])
        return self._elapsed(run, now) >= limit

    def question_shown(self):
        """6.5: is "Did you forget this timer?" shown now."""
        return self._question(self.own_run(), self.now())

    def still_working(self):
        """6.5, "Still working"."""
        run = self.own_run()
        now = self.now()
        if not self._question(run, now):
            return
        self._store_snooze((run["start"],
                            self._elapsed(run, now) + self.threshold(run["task"])))

    def stop_now(self):
        """6.5, "Stop now"."""
        run = self.own_run()
        now = self.now()
        if not self._question(run, now):
            return
        self._act(now, self._end_writes(run, now, now))

    def save_minutes(self, m):
        """6.5, "Save".  `m` is the value of the number field (0.7), or
        None when the field is empty."""
        run = self.own_run()
        now = self.now()
        if not self._question(run, now):
            return
        if m is None or not 0 <= m <= self._elapsed(run, now):
            return
        self._act(now, self._end_writes(run, now, run["start"] + m * MINUTE))

    # ---- what is shown (10.3-10.5) ---------------------------------------

    def running_card(self):
        """10.3: the task whose card is the running card, or None."""
        run = self.own_run()
        if run is None or not self._task_visible(run["task"]):
            return None                 # only a visible task has a card (10.7)
        return run["task"] if self._task_done(run["task"]) is None else None

    def timer_control(self, task):
        """10.3: "start", "stop" or None for the card of `task`."""
        if not self._task_visible(task) or self._task_done(task) is not None:
            return None
        return "stop" if task == self.running_card() else "start"

    def running_text(self):
        """10.4: text 2 on the running card as (text, amber), or None when
        there is no running card."""
        task = self.running_card()
        if task is None:
            return None
        e = self.elapsed_minutes()
        length = self._task_len(task)
        if length == 0:
            return "Now · " + items.minutes_text(e), False
        if e < length:
            return "Now · " + items.minutes_text(length - e) + " left", False
        if e == length:
            return "Now · time is up", False
        return "Now · " + items.minutes_text(e - length) + " over", True

    def timer_display(self, task):
        """10.4: the large timer display on the card and task view of
        `task`, or None when it is not the running card's task."""
        if task != self.running_card() or task is None:
            return None
        run = self.own_run()
        gone = self.now() - run["start"]
        left = self._task_len(task) * MINUTE - gone
        if self._task_len(task) > 0 and left > 0:
            return minutes_seconds(left)
        return minutes_seconds(max(0, gone))

    def took_text(self, task):
        """10.5: text 2 on the card of a done task with measured time, or
        None."""
        if not self._task_visible(task) or self._task_done(task) is None:
            return None
        n = self.measured_minutes(task)
        if n < 1:
            return None
        length = self._task_len(task)
        if length > 0:
            return items.minutes_text(length) + " · took " + items.minutes_text(n)
        return "took " + items.minutes_text(n)
