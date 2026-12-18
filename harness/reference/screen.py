"""Reference for what is shown: SPEC.md 10.6, 10.7 and, as one value, the
whole of section 10 with every text the other sections define.

A mixin for `Install` (install.py).  `screen()` is the whole visible
state as plain data (dicts, lists, strings, numbers, booleans, None), for
HARNESS.md layer 3 to compare with the core after every step.  It holds
what the rule book fixes and nothing of the layout.

The shape, with `text` = {"text": str, "colour": "plain" | "amber" |
"grey", "tappable": bool} and `field` = {"content": str, "enabled": bool}:

    {"view": "day" | "todo" | "settings" | "month",
     "banner": "Folder unavailable" | None,                         1.10
     "can_edit": bool,              False: every control that makes an
                                    edit is disabled (1.10)
     "day": None, or in the Day view its first day                  10.2
        {"day": "2026-12-07", "weekday": "Monday",
         "date": "7 December 2026",
         "line": text,              5.2; tappable opens its panel (5.3)
         "moved": undo line | None, 7.5, the top of the day
         "next": None, or on today while there is a next task      10.10
            {"task": id, "text": "Next: <title>"}   its Start control
                                    is start_timer(task)
         "parts": [{"heading": "Anytime", "cards": [card, ...],
                    "create": field}, ... four of them]},
     "next_days": None, or in the Day view the days after the first,
                    each as "day": [] with one day shown, two with
                    three, 13 with 14 (fewer only before
                    9999-12-31)                                     10.2
     "todo": None, or in the To-do view and beside the days in the
             Day view                                               4.1
        {"moved": undo line | None,
         "groups": [{"heading": "High", "cards": [card, ...],
                     "create": field}, ... "Low", "To-do" always,
                    then "Done" if it has a task, with "create": None],
         "suggested": [{"title": str, "icon": name of 10.6,
                        "reason": "Usual on Sundays", "added": bool},
                       ...]   4.5: the page shown, at most three; [] when
                              there is no suggestion (nothing is shown)},
     "month": None, or in the Month view                            10.9
        {"month": "2026-12", "title": "December 2026",
         "days": [{"day": day | None,   None: an empty place
                   "number": "7" | None, "in_month": bool, "today": bool,
                   "chips": [{"task": id, "icon": name of 10.6,
                              "title": str, "ticked": bool}, ...]},
                  ... whole weeks, Monday first]},
     "add": None, or the open add sheet                             3.12
        {"title": field, "icon": name of 10.6, "prio": 0-3,
         "day": day | None, "date": "7 December 2026" | None,
         "part": 0-3 | None, "start": time of day | None,
         "length": field, "steps": [{"key": int, "title": str}, ...],
         "create_step": field,
         "can_save": bool},         "Save" would write (enabled, and the
                                    title cleaned is not empty)
     "settings": None, or in Settings
        {"budgets": [field, ... seven, Monday first],
         "folder": absolute path,
         "folder_error": "Cannot use this folder" | None,           3.10
         "damaged": "N damaged lines skipped" | None,               1.9
         "clock_warning": "A device clock looks wrong" | None,      1.14
         "this_device": "This device: <name>",   1.15, under the heading
                                    "Devices", then
         "devices": ["<name> · last change today", ...],   the other
                                    devices, by last change descending
         "conflict_copies": "N conflict copies in the folder" | None},  1.15
     "deleted": undo line | None,   7.5, the bottom of the screen
     "task": None, or the open task view                            10.7
        {"card": card, "title": field, "length": field,
         "start": time of day | None,
         "has_start_control": bool,                                 3.7
         "has_repeat_control": bool, "repeat": as on a card,       3.13
         "steps": [{"step": id, "title": field, "ticked": bool,
                    "icon": name of 10.6}, ...],                     3.8
         "create_step": field,
         "typed": None, or for a task that is untimed today          6.6
            {"text": "How long did it take?", "minutes": field,
             "done": int}},     its "Save" is save_typed_minutes(task,
                                done): the task's `done`, not drawn,
                                which the press reports back (0.1)
     "panel_day": None, or the day of the open panel                5.3
     "panel": None, or the offers of the open panel                 5.3-5.5
        [{"task": id, "title": str, "length": str,
          "lines": [text, ...], "primary": bool}, ...],
     "note": None, or the opened note                               8.5
        {"task": id, "use": "Use 45 min", "keep": "Keep 1 h",
         "minutes": 45,      the N of "Use N", which its press names (0.1)
         "lines": [text, ...]},   8.6: "Last three times: ...", then
                                  "<weekday> would ..." for a task on a day
     "question": None, or                                           6.5
        {"text": "Did you forget this timer?", "minutes_spent": field},
     "glance": in every view                                         10.8
        {"days": [{"day", "weekday", "date",   today, then the day after
                                    (today alone on 9999-12-31)
                   "line": text,    5.2, never tappable here
                   "cards": [{"card": card, "part": 0-3,
                              "start": time of day | None, "len": int},
                             ...]}, ...],   the Day view's order
         "running": card | None,    this install's running card (10.3),
                                    wherever its task is
         "run_start": int | None,   its run's `start`
         "next": id | None},        the next task (10.10)
        A card of the glance has "fold" None and "steps" all its
        visible steps (4.3).  Its controls are tick, the tick of a step,
        Start or Stop, and opening its task view; 0.1 finds them there.
     "next_change": None, or the clock time (0.1) at which this value
                    next changes with no event but time passing: see
                    `next_change()`}

    card = {"task": id, "icon": name of 10.6, "title": str,
            "ticked": bool, "priority": "High" | "Medium" | "Low" | None,
            "texts": [text, ...],   10.7, to be joined by " · "
            "timer": "start" | "stop" | None,                       10.3
            "timer_display": "M:SS" | None,                         10.4
            "len_undo": "Changed from ... · Undo" | None,           7.5
            "len_undo_stamp": stamp | None,
            "typed_undo": None, or the offer of 7.5 for a typed segment
                of the task (6.6)                                   7.5
                {"item": segment id, "text": "Saved 30 min · Undo",
                 "stamp": stamp}    its Undo is undo(item, "seg", stamp)
            "fold": "folded" | "unfolded" | None,                   10.7
            "steps": [{"step": id, "title": str, "ticked": bool,
                       "icon": name of 10.6}, ...],
                                    the steps of an unfolded card (4.3);
                                    [] when folded, with no step, and on
                                    the card of the task view
            "repeat": "day" | "weekday" | "week" | "month" | None}
                                    3.13: the rule of an occurrence's
                                    series; None for Never
    undo line = {"task": id, "text": "... · Undo", "stamp": stamp}
    stamp = [l, c, d]: the stamp of the slot an "Undo" control offers
            (7.1).  It is not drawn; a shell reports it back with a tap
            on that control (0.1, STACK.md).

When the app has ended (1.9, 1.13, 3.10) the value is {"exit": reason}
and nothing else.
"""

from harness.reference import items
from harness.reference.fields import (
    CREATE_STEP, LENGTH, MINUTES_SPENT, TITLE, TYPED_MINUTES, budget, create_task, step_title)
from harness.reference.timer import MINUTE
from harness.reference.usually import AMBER, GREY, PLAIN

MONTHS = ("January", "February", "March", "April", "May", "June", "July",
          "August", "September", "October", "November", "December")
PART_HEADINGS = ("Anytime", "Morning", "Afternoon", "Evening")          # 10.2
PRIORITIES = {3: "High", 2: "Medium", 1: "Low"}                         # 10.7
QUESTION = "Did you forget this timer?"                                 # 6.5
HOW_LONG = "how long?"                                                  # 10.7 text 5
HOW_LONG_FIELD = "How long did it take?"                                # 6.6
SEPARATOR = " · "                                                       # 10.7


def text(words, colour=PLAIN, tappable=False):
    return {"text": words, "colour": colour, "tappable": tappable}


def date_text(day):
    """10.2: "7 December 2026"."""
    date = items.to_date(day)
    return "%d %s %04d" % (date.day, MONTHS[date.month - 1], date.year)


def keep_text(length):
    """8.5: "Keep N'", or "Keep no length" when `len` is 0."""
    return "Keep " + (items.minutes_text(length) if length > 0 else "no length")


def start_text(start):
    """10.7: `HH:MM`, 24-hour, two digits each."""
    return "%02d:%02d" % (start // 60, start % 60)


class Screen:

    # ---- a card (10.3-10.7) ------------------------------------------------

    def card_texts(self, task, typed=True):
        """10.7: the texts of a card, in order.  `typed` False: without
        text 5, as the task view shows them."""
        shown = self.card(task)                                     # 4.4
        texts = []
        if shown["start"] is not None:                              # text 1
            texts.append(text(start_text(shown["start"])))
        running = self.running_text() if task == self.running_card() else None
        took = self.took_text(task)
        if running is not None:                                     # text 2
            texts.append(text(running[0], AMBER if running[1] else PLAIN))  # 10.4
        elif took is not None:
            texts.append(text(took))                                # 10.5
        elif shown["len"] is not None:
            texts.append(text(items.minutes_text(shown["len"])))
        note = self.card_note(task)                                 # text 3
        if note is not None:
            texts.append(dict(note))
        steps = self.steps(task)                                    # text 4
        if steps:
            done = sum(1 for s in steps if self.step_ticked(task, s))
            texts.append(text("%d/%d" % (done, len(steps))))
        if typed and self.untimed_today(task):                      # text 5
            texts.append(text(HOW_LONG, GREY))
        return texts

    def shown_card(self, task, in_view=True):
        """10.7: everything the card of a visible task shows, or None for
        a task that has no card.  `in_view` False: the card of the task
        view, which has no fold control, no steps and no text 5;
        "glance": a card of the glance before its steps (10.8), with no
        fold control."""
        memo = getattr(self, "_card_memo", None)
        if memo is not None:
            if (task, in_view) not in memo:
                memo[task, in_view] = self._shown_card(task, in_view)
            card = memo[task, in_view]
            return None if card is None else dict(card)
        return self._shown_card(task, in_view)

    def _shown_card(self, task, in_view):
        if not self.visible(task):
            return None
        fold = self.fold(task) if in_view is True else None
        typed = self.typed_undo_line(task)
        return {"task": task,
                "icon": self.value(task, "icon"),                   # 10.6, 1.6
                "title": self.value(task, "title"),
                "ticked": self.value(task, "done") is not None,
                "priority": PRIORITIES.get(self.value(task, "prio")),
                "texts": self.card_texts(task, in_view is not False),
                "timer": self.timer_control(task),
                "timer_display": self.timer_display(task),
                "len_undo": self.len_undo_line(task),
                "len_undo_stamp": self._slot_stamp(
                    self.series_of(task), "len", self.len_undo_line(task) is not None),
                "typed_undo": None if typed is None else dict(
                    typed, stamp=self._slot_stamp(typed["item"], "seg")),  # 7.5
                "fold": fold,
                "steps": [{"step": s, "title": self.value(s, "title"),
                           "ticked": self.step_ticked(task, s),
                           "icon": self.value(s, "icon")}          # 10.6, 1.6
                          for s in self.steps(task)] if fold == "unfolded" else [],
                "repeat": self.repeat_shown(task)}                  # 3.13

    def glance_card(self, task):
        """10.8: the card of `task` on the glance: no fold control, and
        its visible steps in the order of 4.3 whether its card is folded
        or not."""
        shown = self.shown_card(task, in_view="glance")
        shown["steps"] = [{"step": s, "title": self.value(s, "title"),
                           "ticked": self.step_ticked(task, s),
                           "icon": self.value(s, "icon")} for s in self.steps(task)]
        return shown

    def _glance(self):
        """10.8: the glance."""
        days = []
        for day in self.glance_days():
            line, amber = self.day_line(day)
            parts = self.day_parts(day)
            days.append({"day": day, "weekday": items.weekday(day), "date": date_text(day),
                         "line": text(line, AMBER if amber else PLAIN),
                         "cards": [{"card": self.glance_card(t), "part": p,
                                    "start": self.value(t, "place")["start"],
                                    "len": self.value(t, "len")}
                                   for p in range(4) for t in parts[p]]})
        running = self.running_card()
        return {"days": days,
                "running": None if running is None else self.glance_card(running),
                "run_start": None if running is None else self.own_run()["start"],
                "next": self.next_task()}

    def _next_line(self, day):
        """10.10: the line of the next task on today in the Day view, or None."""
        task = self.next_task() if day == self.today() else None
        if task is None:
            return None
        return {"task": task, "text": "Next: " + self.value(task, "title")}

    def _slot_stamp(self, task, field, offered=True):
        """7.1: the stamp of an offer's slot as plain data, or None."""
        return list(self._slots()[task, field][2]) if offered else None

    def _undo_line(self, line, field):
        """An undo line of 7.5 with the stamp of its slot, or None."""
        if line is None:
            return None
        return dict(line, stamp=self._slot_stamp(line["task"], field))

    def card_line(self, task):
        """The texts of a card as one string, joined as 10.7 says."""
        return SEPARATOR.join(t["text"] for t in self.card_texts(task))

    # ---- the parts of the screen -------------------------------------------

    def _day_view(self, place=0):
        """The day in `place` (0 the first) of the days shown (10.2)."""
        day = self.shown_days()[place]
        line, amber = self.day_line(day)
        parts = self.day_parts(day)
        return {"day": day, "weekday": items.weekday(day), "date": date_text(day),
                "line": text(line, AMBER if amber else PLAIN, bool(self.offers(day))),
                "moved": self._undo_line(self.shown_moved_lines()[place]
                                         if self.ui.view == "day" else self.moved_line(day),
                                         "place"),
                "next": self._next_line(day),
                "parts": [{"heading": PART_HEADINGS[p],
                           "cards": [self.shown_card(t) for t in parts[p]],
                           "create": self.field(create_task(4 * place + p))}
                          for p in range(4)]}

    def _todo_view(self):
        lines = self.shown_moved_lines()
        return {"moved": self._undo_line(lines[-1] if lines else None, "place"),
                "groups": [{"heading": heading,
                            "cards": [self.shown_card(t) for t in group],
                            "create": self.field(create_task("todo%d" % prio))
                            if prio is not None else None}
                           for (heading, group), prio
                           in zip(self.todo_list(), (3, 2, 1, 0, None))],
                "suggested": [{"title": s["title"], "icon": s["icon"],
                               "reason": s["reason"], "added": s["added"]}
                              for s in self.shown_suggestions()]}

    def _settings(self):
        this_device, devices = self.device_lines()                  # 1.15
        return {"budgets": [self.field(budget(i)) for i in range(7)],
                "folder": self.folder_path,
                "folder_error": self.ui.folder_error,
                "damaged": self.damaged_text(),
                "clock_warning": self.clock_warning(),
                "this_device": this_device,
                "devices": devices,
                "conflict_copies": self.conflict_text()}

    def _task_view(self):
        task = self.ui.task
        place = self.value(task, "place")
        return {"card": self.shown_card(task, in_view=False),
                "title": self.field(TITLE),
                "length": self.field(LENGTH),
                "start": None if place is None else place["start"],
                "has_start_control": place is not None,
                "has_repeat_control": self.has_repeat_control(task),     # 3.13
                "repeat": self.repeat_shown(task),
                "steps": [{"step": s, "title": self.field(step_title(s)),
                           "ticked": self.step_ticked(task, s),
                           "icon": self.value(s, "icon")}
                          for s in self.steps(task)],
                "create_step": self.field(CREATE_STEP),
                "typed": {"text": HOW_LONG_FIELD, "minutes": self.field(TYPED_MINUTES),
                          "done": self.value(task, "done")}
                if self.untimed_today(task) else None}                # 6.6

    def _panel(self):
        out = []
        for offer in self.panel_offers():
            lines = [text(offer["first"], AMBER if offer["first_amber"] else PLAIN)]
            if offer["second"] is not None:
                lines.append(text(offer["second"], AMBER))
            out.append({"task": offer["task"], "title": offer["title"],
                        "length": offer["length"], "lines": lines,
                        "primary": offer["blue"]})
        return out

    def _note(self):
        task, n = self.ui.note
        return {"task": task,
                "use": "Use " + items.minutes_text(n),
                "keep": keep_text(self.value(task, "len")),
                "minutes": n,
                "lines": [text(words, colour) for words, colour in self.note_lines(task, n)]}

    # An install without a folder has none of the lines of section 1.

    def banner(self):
        return None

    def damaged_text(self):
        return None

    def clock_warning(self):
        return None

    def conflict_text(self):
        return None

    # ---- time ---------------------------------------------------------------

    def next_change(self):
        """The clock time, as the clock is read (0.1), at which what
        screen() gives next changes with nothing but time passing; None
        when nothing is due.  It is the earlier of: the moment the
        question of 6.5 comes ("elapsed minutes >= T", or the snooze),
        in Settings, the moment the warning of 1.14 goes ("more than
        600000 ahead"), and the moment the next undo slot is emptied
        (7.4: its stamp's `l` + 10000), and, while there is no running
        card, the first moment the current time of day reaches the start
        of a task of today that is not done (10.10: the next task can
        change).  Not in it, and left to the shell: the seconds of
        a timer display, which with the running card's text change while
        that card is on the screen (10.4: the shell asks once a second),
        and the local date (9.1: the shell says when it changes,
        `time_passed`).  None while the clock reads out of the range of
        0.1, whose readings are then all replaced by 0."""
        if self.exit is not None or self.now() != self.clock.now():
            return None                 # a reading out of range is 0 (0.1): time stands
        now = self.now()
        due = []
        run = self.own_run()
        if run is not None and not self.question() and not self.unavailable:
            snooze = self.snooze()
            limit = snooze[1] if snooze is not None else self.threshold(run["task"])
            if run["start"] + limit * MINUTE > now:
                due.append(run["start"] + limit * MINUTE)
        if self.ui.view == "settings" and self.clock_warning() is not None:
            due.append(self.newest_lc()[0] - 600000)
        expiry = self.undo_expiry()
        if expiry is not None:
            due.append(expiry)          # 7.4: the next undo slot to go
        due += self.later_starts()      # 10.10: a later start is reached
        return min(due) if due else None

    def time_passed(self):
        """The shell's clock has reached `next_change()`, or the local
        date, the time zone or the clock has changed: what happens by
        itself is applied now (9.1: undo slots emptied, offers of a day
        now in the past gone), not at the next event."""
        self.refresh()

    # ---- everything ---------------------------------------------------------

    def screen(self):
        """Everything shown, now (the shape is at the top of this file)."""
        if self.exit is not None:
            return {"exit": self.exit}
        self.refresh()
        # Nothing changes while the screen is built: what it asks many
        # times is computed once (speed only; no result changes).
        self._value_memo = {}
        self._sample_index = self.sample_index()
        self._card_memo = {}
        try:
            return self._screen()
        finally:
            self._sample_index = None
            self._card_memo = None
            self._value_memo = None

    def _screen(self):
        ui = self.ui
        return {"view": ui.view,
                "banner": self.banner(),
                "can_edit": not self.unavailable,
                "day": self._day_view(0) if ui.view == "day" else None,
                "next_days": [self._day_view(i) for i in range(1, len(self.shown_days()))]
                if ui.view == "day" else None,
                "todo": self._todo_view() if ui.view in ("day", "todo", "month") else None,
                "month": self._month() if ui.view == "month" else None,             # 10.9
                "settings": self._settings() if ui.view == "settings" else None,
                "deleted": self._undo_line(self.deleted_line(), "deleted"),
                "task": self._task_view() if ui.task is not None else None,
                "panel_day": ui.panel,
                "panel": self._panel() if ui.panel is not None else None,
                "note": self._note() if ui.note is not None else None,
                "add": self._add_sheet() if ui.add is not None else None,           # 3.12
                "question": {"text": QUESTION,
                             "minutes_spent": self.field(MINUTES_SPENT)}
                            if self.question() else None,
                "glance": self._glance(),
                "next_change": self.next_change()}
