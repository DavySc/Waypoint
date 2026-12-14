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
    ("create_task", place)   place 0-11: part place % 4 of the day
                             number place // 4 of the days the Day view
                             shows (0 the first, 10.2);
                             place "todo3" ... "todo0": the input of the
                             To-do group with that priority (3.2, 4.1)
    ("create_step", None)    of the open task (3.8)
    ("minutes_spent", None)  "Minutes actually spent" (6.5)
    ("typed_minutes", None)  "How long did it take?" of the open task (6.6)
    ("add_title", None)      the title input of the add sheet (3.12)
    ("add_length", None)     its length input, a number field
    ("add_step", None)       its step input

The fields of the open task view can also be named with their task,
("title", task), ("length", task), ("create_step", task),
("typed_minutes", task): an event that
had to wait (0.1) and names another task than the one whose task view is
open then is for a field that is no longer shown.

Two events, as the shell reports them: `field_changed(field, content)`,
the user did something in the field and an ordinary text field would now
hold `content`; and `field_enter(field)`, the user pressed Enter in it.
Every other user action goes through `press` (views.py).  Whether what
the user did is input is decided here (0.7); when it is not, it is not a
user action and nothing happens at all.  Input and Enter are user
actions: the commit of 0.7 comes first, also when the field is no longer
shown or not enabled and the event is then not carried out (0.1).
"""

from harness.reference import items

TITLE = ("title", None)
LENGTH = ("length", None)
CREATE_STEP = ("create_step", None)
MINUTES_SPENT = ("minutes_spent", None)
TYPED_MINUTES = ("typed_minutes", None)

# The fields that edit an existing value; the others are the create
# inputs and the fields of 6.5 and 6.6.
EXISTING = ("title", "length", "step_title", "budget")
NUMBER = ("length", "budget", "minutes_spent", "add_length", "typed_minutes")
OF_THE_ADD_SHEET = ("add_title", "add_length", "add_step")      # 3.12
OF_THE_TASK_VIEW = ("title", "length", "step_title", "create_step", "typed_minutes")
# The fields committed only by their "Save" (0.7: Enter in them does nothing).
SAVED = ("minutes_spent", "typed_minutes")

# The outcomes of an edit (Install.edit, App.edit) that are 1.12 stopping
# at step 2 or 3.
STOPPED = ("behind", "refused")


def step_title(step):
    return ("step_title", step)


def budget(weekday):
    return ("budget", weekday)


TODO_INPUTS = ("todo0", "todo1", "todo2", "todo3")   # by priority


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
            # 10.2: the To-do list is beside the days in the Day view.
            if which in TODO_INPUTS:
                return ui.view in ("todo", "day", "month")     # beside the days and the month (10.2)
            return ui.view == "day" and items.is_int(which, 0, 4 * len(self.shown_days()))
        if kind == "budget":
            return ui.view == "settings" and items.is_int(which, 0, 7)
        if kind == "step_title":
            return ui.task is not None and which in self.steps(ui.task)
        if kind == "minutes_spent":
            return self.question()
        if kind == "typed_minutes":                                         # 6.6
            return which is None and ui.task is not None and self.untimed_today(ui.task)
        if kind in OF_THE_ADD_SHEET:
            return which is None and ui.add is not None
        return kind in OF_THE_TASK_VIEW and which is None and ui.task is not None

    def _plain(self, field):
        """A field of the open task view that was named with its task, by
        its plain name; any other field as it is.  One named with another
        task stays as it is, and is not shown."""
        kind, which = field
        if kind in ("title", "length", "create_step", "typed_minutes") and which is not None \
                and which == self.ui.task:
            return (kind, None)
        return field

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
            # 0.7: "in plain decimal digits ('480'; a length of 0 shows
            # '0')".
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
        elif kind == "create_task" and which in TODO_INPUTS:
            self.create_task(content, prio=TODO_INPUTS.index(which))
        elif kind == "create_task":
            # 0.7: "the day shown in its place at that moment".
            self.create_task(content, self.shown_days()[which // 4], which % 4)
        elif kind == "create_step":
            self.create_step(ui.task, content)
        elif kind == "add_title":
            self.add_save()             # 0.7: Enter in it is "Save" (3.12)
        elif kind == "add_step":
            self._add_step(content)
        elif value is None:
            pass                        # an empty number field has no value
        elif kind == "length":
            self.set_length(ui.task, value)
        elif kind == "budget":
            self.change_budget(which, value)
        elif kind == "minutes_spent":
            self.save_minutes(value)
        elif kind == "typed_minutes":
            self.save_typed(ui.task, value)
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
            elif kind in SAVED and not self.field_shown(field):
                # 6.5; 6.6: also when the task stops being untimed today.
                del ui.dirty[field]
            elif kind in OF_THE_ADD_SHEET and ui.add is None:
                del ui.dirty[field]

    # ---- the two events --------------------------------------------------

    def _usable(self, field):
        return self.field_enabled() and self.field_shown(field)

    def _entered(self, field, content):
        """What the field holds when an ordinary text field would hold
        `content`."""
        content = items.entered_text(content)                           # 0.3
        return number_content(content) if field[0] in NUMBER else content

    def is_input(self, field, content, before=None):
        """0.7, the test: the whole text an ordinary text field would hold
        after what the user did, cleaned as a whole by 0.3, differs from
        the content the field had before.  `before` is the text the field
        held when the user did it, for something that had to wait (0.1:
        "as made when the user made it"); None: the user does it now, and
        a field that is not shown holds nothing."""
        field = self._plain(field)
        if before is not None:
            was = self._entered(field, before)
        else:
            was = self.field_content(field) if self.field_shown(field) else ""
        return items.entered_text(content) != was

    def field_changed(self, field, content, before=None):
        """The user did something in a field that changes the text an
        ordinary text field would hold, to `content`.  `before`: see
        `is_input`."""
        self.refresh()
        if self.exit is not None or not self.is_input(field, content, before):
            return                      # not input: not a user action
        field = self._plain(field)
        self.ui.folder_error = None     # 3.10: the user's next action
        # 0.7: input in another field commits a dirty field that edits an
        # existing value first, "also input that leaves its content as it
        # was"; 0.1: then the test, once.
        if not self._commit_before(field) or not self._usable(field):
            return
        content = self._entered(field, content)
        # Input that leaves the content as it was does not make a field
        # dirty; a dirty field stays dirty whatever its content.  Input
        # that had to wait "makes the field dirty when that content
        # differs from the text the field showed when the user made it"
        # (0.7), whatever the field shows now.
        was = self.field_content(field) if before is None else self._entered(field, before)
        if field in self.ui.dirty or content != was:
            self.ui.dirty[field] = content

    def field_enter(self, field):
        """The user pressed Enter in a field: a user action (0.7)."""
        self.refresh()
        if self.exit is not None:
            return
        field = self._plain(field)
        self.ui.folder_error = None     # 3.10: the user's next action
        if not self._commit_before(field) or not self._usable(field):
            return
        # 0.7: "the fields of 6.5 and 6.6 instead by their 'Save' controls
        # (Enter in it does nothing)".
        if field[0] == "add_title" and field not in self.ui.dirty:
            # Enter in the title input is "Save" (3.12), which reads the
            # input dirty or not; one that is not dirty is empty (0.7), so
            # "Save" does nothing.
            pass
        elif field[0] not in SAVED + ("add_length",):
            self._commit(field)
        self.refresh()
