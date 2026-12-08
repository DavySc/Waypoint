"""Reference for fields: SPEC.md 0.7.

A mixin for `Install` (install.py).  The reference keeps, in `ui.dirty`
(views.py), the content of every dirty field; a field that is not dirty
has no state and its content is recomputed on each question.

A field is named by a pair `(kind, which)`, after `wp_field` of the draft
core API:

    ("title", None)          the title of the open task (3.3)
    ("length", None)         the length of the open task (3.3)
    ("step_title", step)     the title of a step of the open task (3.8)
    ("budget", weekday)      0 Monday ... 6 Sunday (3.9)
    ("create_task", place)   place 0-3: that part of the Day view;
                             place "todo": the To-do view (3.2)
    ("create_step", None)    of the open task (3.8)
    ("minutes_spent", None)  "Minutes actually spent" (6.5)

Two events, as the shell reports them: `field_changed(field, content)`,
the user changed the field and an ordinary text field would now hold
`content`; and `field_enter(field)`, the user pressed Enter in it.  Every
other user action goes through `press` (views.py).  An event on a field
that is not shown or not enabled cannot come from a user and does
nothing at all.
"""

from harness.reference import items

TITLE = ("title", None)
LENGTH = ("length", None)
CREATE_STEP = ("create_step", None)
MINUTES_SPENT = ("minutes_spent", None)

# The fields that edit an existing value; the others are the create
# inputs and the field of 6.5.
EXISTING = ("title", "length", "step_title", "budget")
NUMBER = ("length", "budget", "minutes_spent")
OF_THE_TASK_VIEW = ("title", "length", "step_title", "create_step")

# The outcomes of an edit (Install.edit, App.edit) that are 1.12 stopping
# at step 2 or 3.
STOPPED = ("behind", "refused")


def step_title(step):
    return ("step_title", step)


def budget(weekday):
    return ("budget", weekday)


def create_task(place):
    return ("create_task", place)


def number_content(content):
    """0.7: what a number field holds when an ordinary text field would
    hold `content`."""
    return "".join(ch for ch in content if ch in "0123456789")[:4]


def number_value(content):
    """0.7: the value of a number field; None when it is empty."""
    return int(content) if content else None


class Fields:

    # ---- what a field is, now --------------------------------------------

    def field_shown(self, field):
        """True when the field is on the screen."""
        kind, which = field
        ui = self.ui
        if kind == "create_task":
            return ui.view == "todo" if which == "todo" else \
                ui.view == "day" and items.is_int(which, 0, 4)
        if kind == "budget":
            return ui.view == "settings" and items.is_int(which, 0, 7)
        if kind == "step_title":
            return ui.task is not None and which in self.steps(ui.task)
        if kind == "minutes_spent":
            return self.question()
        return kind in OF_THE_TASK_VIEW and which is None and ui.task is not None

    def field_enabled(self):
        """1.10: in "Folder unavailable" mode every field is disabled."""
        return self.exit is None and not self.unavailable

    def field_dirty(self, field):
        return field in self.ui.dirty

    def field_content(self, field):
        """0.7: what the field shows.  A dirty field keeps its content; one
        that edits an existing value shows that value; the others are
        empty."""
        if field in self.ui.dirty:
            return self.ui.dirty[field]
        kind, which = field
        if kind == "title":
            return self.value(self.ui.task, "title")
        if kind == "length":
            # SPEC? 0.7 "a field that edits an existing number of minutes
            # ... shows it in plain decimal digits".  For a task with no
            # planned length (`len` 0), reading 1 (taken, the literal one):
            # "0".  Reading 2: the field is empty, as the card shows no
            # length (4.4).
            return "%d" % self.value(self.ui.task, "len")
        if kind == "step_title":
            return self.value(which, "title")
        if kind == "budget":
            return "%d" % self.value("settings", "budget")[which]
        return ""

    def field(self, field):
        """A shown field as the screen gives it."""
        return {"content": self.field_content(field), "enabled": self.field_enabled()}

    # ---- commit and discard ----------------------------------------------

    def _commit(self, field):
        """Commit a field: make its action once, with its content.
        Returns the outcome of the action's edit, or None when it made
        none.  Afterwards the field is not dirty, unless 1.12 stopped at
        step 2 or 3."""
        ui = self.ui
        if field not in ui.dirty:
            return None                 # not dirty: nothing
        content = ui.dirty[field]
        kind, which = field
        value = number_value(content) if kind in NUMBER else None
        self.last_outcome = None
        if kind == "title":
            self.set_title(ui.task, content)
        elif kind == "step_title":
            self.rename_step(which, content)
        elif kind == "create_task" and which == "todo":
            self.create_task(content)
        elif kind == "create_task":
            self.create_task(content, ui.day, which)    # the day shown now
        elif kind == "create_step":
            self.create_step(ui.task, content)
        elif value is None:
            pass                        # an empty number field has no value
        elif kind == "length":
            self.set_length(ui.task, value)
        elif kind == "budget":
            self.change_budget(which, value)
        elif kind == "minutes_spent":
            self.save_minutes(value)
        outcome = self.last_outcome
        if outcome not in STOPPED:
            ui.dirty.pop(field, None)
        return outcome

    def _commit_before(self, field=None):
        """0.7: a dirty field that edits an existing value is committed
        immediately before any other user action, as a user action of its
        own.  `field` is the field the other action is in, if any.  False
        when the other action must not be carried out because the commit
        stopped at step 2 or 3 of 1.12 (or ended the app)."""
        for dirty in list(self.ui.dirty):
            if dirty[0] in EXISTING and dirty != field:
                outcome = self._commit(dirty)
                self.refresh()
                if outcome in STOPPED or self.exit is not None:
                    return False
        return True

    def _discard(self):
        """0.7: drop the content of each dirty field whose owner is no
        longer shown.  (The fields of a task view that closes are dropped
        where it closes, views.py.)"""
        ui = self.ui
        if self.unavailable:
            ui.dirty.clear()            # 1.10, on entering the mode
        for field in list(ui.dirty):
            kind, which = field
            if kind == "step_title" and which not in self.steps(ui.task):
                del ui.dirty[field]
            elif kind == "minutes_spent" and not self.question():
                del ui.dirty[field]

    # ---- the two events --------------------------------------------------

    def _usable(self, field):
        return self.field_enabled() and self.field_shown(field)

    def _entered(self, field, content):
        """What the field holds when an ordinary text field would hold
        `content`."""
        content = items.entered_text(content)                           # 0.3
        return number_content(content) if field[0] in NUMBER else content

    def field_changed(self, field, content):
        """The user changed the content of a field."""
        self.refresh()
        if not self._usable(field):
            return
        self.ui.folder_error = None
        if not self._commit_before(field) or not self._usable(field):
            return
        content = self._entered(field, content)
        # Input that leaves the content as it was does not make a field
        # dirty; a dirty field stays dirty whatever its content.
        if field in self.ui.dirty or content != self.field_content(field):
            self.ui.dirty[field] = content

    def field_enter(self, field):
        """The user pressed Enter in a field."""
        self.refresh()
        if not self._usable(field):
            return
        self.ui.folder_error = None
        if not self._commit_before(field) or not self._usable(field):
            return
        # SPEC? 0.7 "A field is committed when the user presses Enter in
        # it; the field of 6.5 instead by its 'Save' control".  Reading 1
        # (taken, the literal one): Enter in the field of 6.5 commits
        # nothing; it is still a user action, so a dirty field that edits
        # an existing value was committed before it.  Reading 2: Enter
        # there is "Save".
        if field[0] != "minutes_spent":
            self._commit(field)
        self.refresh()
