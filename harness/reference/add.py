"""Reference for the add sheet: SPEC.md 3.12 (and its parts of 0.7 and
10.2).

A mixin for `Install` (install.py).  `ui.add` (views.py) is the draft of
the open add sheet, or None when it is closed:

    {"day": day | None,         None: the To-do list
     "part": 0-3 | None,
     "start": time of day | None,
     "icon": name of 10.6, "prio": 0-3,
     "steps": [(key, title), ...],   the draft steps, in order
     "next_key": int}           the key of the next draft step

Its three inputs are fields of fields.py: ("add_title", None),
("add_length", None) and ("add_step", None); their content is in
`ui.dirty` while dirty, and they are empty otherwise.
"""

from harness.reference import items

ADD_TITLE = ("add_title", None)
ADD_LENGTH = ("add_length", None)
ADD_STEP = ("add_step", None)
ADD_FIELDS = (ADD_TITLE, ADD_LENGTH, ADD_STEP)
MAX_DRAFT_STEPS = 100                                               # 3.12


def new_draft(day, part):
    """3.12: the draft of a sheet opened on `day` and `part`, or on the
    To-do list when `day` is None."""
    return {"day": day, "part": None if day is None else part, "start": None,
            "icon": "task", "prio": 0, "steps": [], "next_key": 1}


class AddSheet:

    def _open_add(self, day, part):
        """10.2: nothing while one is open; otherwise the task view, the
        panel and an opened note close and the sheet opens."""
        ui = self.ui
        if ui.add is not None:
            return
        self._close_task()
        ui.panel = None
        ui.note = None
        ui.add = new_draft(day, part)

    # ---- the controls of the draft (3.12) -------------------------------------

    def add_set_icon(self, icon):
        self.ui.add["icon"] = icon

    def add_set_priority(self, prio):
        self.ui.add["prio"] = prio

    def add_put_on_todo(self):
        draft = self.ui.add
        draft["day"], draft["part"], draft["start"] = None, None, None

    def add_put_on_day(self, day, part):
        draft = self.ui.add
        start = draft["start"]
        if start is None or items.part_of(start) != part:
            start = None
        draft["day"], draft["part"], draft["start"] = day, part, start

    def add_set_start(self, start):
        draft = self.ui.add
        draft["start"], draft["part"] = start, items.part_of(start)

    def add_clear_start(self):
        self.ui.add["start"] = None

    def add_delete_step(self, key):
        draft = self.ui.add
        draft["steps"] = [(k, t) for k, t in draft["steps"] if k != key]

    def _add_step(self, content):
        """Enter in the step input: returns True when a draft step was
        added (the input is then empty again)."""
        draft = self.ui.add
        title = items.clean_title(items.entered_text(content))
        if title == "" or len(draft["steps"]) >= MAX_DRAFT_STEPS:
            return False
        draft["steps"].append((draft["next_key"], title))
        draft["next_key"] += 1
        return True

    def add_title_text(self):
        """The title "Save" would write: the title input's content, cleaned."""
        return items.clean_title(items.entered_text(self.field_content(ADD_TITLE)))

    def add_save(self):
        """3.12 "Save": one edit that makes the task and its steps; the
        sheet closes when steps 5 and 6 of 1.12 succeeded."""
        draft = self.ui.add
        title = self.add_title_text()
        if title == "":
            return None
        length = self.field_content(ADD_LENGTH)
        minutes = min(int(length), 1440) if length else 0
        now = self.now()
        task = "t" + self.rng.bytes(8).hex()
        writes = [(task, "created", now), (task, "title", title),
                  (task, "icon", draft["icon"]), (task, "prio", draft["prio"]),
                  (task, "len", minutes)]
        if draft["day"] is not None:
            writes.append((task, "place", {"day": draft["day"], "part": draft["part"],
                                           "start": draft["start"], "at": now}))
        for pos, (_, step_title) in enumerate(draft["steps"], 1):
            step = "s" + self.rng.bytes(8).hex()
            writes += [(step, "task", task), (step, "title", step_title),
                       (step, "pos", pos)]
        outcome = self._act(now, writes, creating=True, fill_slots=False)
        if outcome == "written":
            self._close_add()
        return task

    def _add_sheet(self):
        """The add sheet as screen() gives it."""
        draft = self.ui.add
        day = draft["day"]
        from harness.reference.screen import date_text
        return {"title": self.field(ADD_TITLE), "icon": draft["icon"], "prio": draft["prio"],
                "day": day, "date": None if day is None else date_text(day),
                "part": draft["part"], "start": draft["start"],
                "length": self.field(ADD_LENGTH),
                "steps": [{"key": k, "title": t} for k, t in draft["steps"]],
                "create_step": self.field(ADD_STEP),
                "can_save": not self.unavailable and self.exit is None
                and self.add_title_text() != ""}
