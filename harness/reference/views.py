"""Reference for the views and what is open on top of them: SPEC.md 10.1,
10.2, the opening and closing parts of 5.3, 8.5 and 10.7, section 9, and
the user-action half of 0.7.

A mixin for `Install` (install.py).  `Ui` is the view state an install
keeps in memory: which view and day, which task view, panel and note are
open, the content of the dirty fields.  It is not derived from the cache,
because the rule book makes it depend on what the user did; everything
else is recomputed on each question.

`press(control, ...)` is one user action other than a field event
(fields.py).  The controls are named after the draft core API
(`wp_tick` is "tick"):

    show_view(view)                 "day", "todo" or "settings" (10.2)
    show_previous_day()  show_next_day()  show_today()
    open_task(task)   close_task()                              (10.7)
    open_panel()      close_panel()                             (5.3)
    open_note(task, in_task_view=False)   close_note()          (8.5)
    set_icon(task, icon)   set_priority(task, prio)             (3.3)
    tick(task)   untick(task)   delete_task(task)               (3.4, 3.5)
    put_on_todo(task)   put_on_day(task, day, part)             (3.6)
    set_start(task, start)   clear_start(task)                  (3.7)
    tick_step(step)   untick_step(step)   delete_step(step)
    move_step(step, index)                                      (3.8)
    change_folder(path)                                         (3.10)
    move_to_next_day(task)                                      (5.6)
    start_timer(task)   stop_timer()                            (6.1, 6.2)
    still_working()   stop_now()   save_minutes_spent()         (6.5)
    undo(task, field)               "place", "len" or "deleted" (7.3)
    use_usual()   keep_length()                                 (8.5)

A press of a control that is not shown, or is disabled (1.10), cannot
come from a user and does nothing at all: no commit either.

`refresh()` is the display being refreshed: it applies what the rule book
says happens by itself (the date changed, a task view, panel or note
closes, a field is discarded).  Every event starts and ends with it, a
read pass of an `App` ends with it, and `screen()` starts with it.
"""

import datetime

from harness.reference import items
from harness.reference.fields import OF_THE_TASK_VIEW

VIEWS = ("day", "todo", "settings")
UNDO_FIELDS = ("place", "len", "deleted")

# The controls that make an edit: disabled in "Folder unavailable" mode
# (1.10).  The others move between views, open or close something, or
# choose another folder ("Settings stays usable").
EDITING = frozenset((
    "set_icon", "set_priority", "tick", "untick", "delete_task",
    "put_on_todo", "put_on_day", "set_start", "clear_start", "tick_step",
    "untick_step", "delete_step", "move_step", "move_to_next_day",
    "start_timer", "stop_timer", "still_working", "stop_now",
    "save_minutes_spent", "undo", "use_usual", "keep_length"))


def day_before(day):
    """The previous calendar day, or None before 1970-01-01."""
    date = items.to_date(day)
    return None if date == items.FIRST_DAY else \
        items.to_day(date - datetime.timedelta(days=1))


class Ui:
    def __init__(self, day):
        self.view = "day"               # 10.1: a start opens the Day view
        self.day = day                  # the day of the Day view
        self.task = None                # the task whose task view is open
        self.panel = False              # the panel (5.3) is open
        self.note = None                # the opened note: (task, N of 8.5)
        self.dirty = {}                 # field -> content (0.7)
        # SPEC? 3.10 says "show 'Cannot use this folder'" and not for how
        # long.  Reading 1 (taken): it is part of what Settings shows, from
        # the failed change until the user's next action of any kind.
        # Reading 2: it is a passing message outside the screen's state.
        self.folder_error = None

    def clone(self):
        other = Ui(self.day)
        other.__dict__.update(self.__dict__)
        other.dirty = dict(self.dirty)
        return other


class Views:
    # An install without a folder (install.py) never ends, is never in
    # "Folder unavailable" mode and has no folder to show.
    exit = None
    unavailable = False
    folder_path = None

    # ---- what is on the screen -------------------------------------------

    def view_tasks(self):
        """The tasks whose cards the view shows, in the order shown."""
        ui = self.ui
        if ui.view == "day":
            return [t for part in self.day_parts(ui.day) for t in part]
        if ui.view == "todo":
            return [t for _, group in self.todo_list() for t in group]
        return []

    def card_shown(self, task):
        """True when the card of `task` is on the screen: in the view, or
        as the open task view, which shows everything the card shows
        (10.7)."""
        return task is not None and (task == self.ui.task or task in self.view_tasks())

    def question(self):
        """6.5, 1.10: "Did you forget this timer?" is shown."""
        return self.exit is None and not self.unavailable and self.question_shown()

    def panel_offers(self):
        """5.3: the offers of the day shown."""
        return self.offers(self.ui.day) if self.ui.view == "day" else []

    def shown_moved_line(self):
        """7.5: the `place` line at the top of the view shown, or None."""
        if self.ui.view == "day":
            return self.moved_line(self.ui.day)
        if self.ui.view == "todo":
            return self.moved_line(None)
        return None

    def card_note(self, task):
        """The note of 8.4 as a card shows it: not on the running card
        (10.4)."""
        return None if task == self.running_card() else self.note(task)

    # ---- by itself ---------------------------------------------------------

    def refresh(self):
        """What happens without a user action: section 9 and 7.4; the
        task view closes when its task is no longer visible (10.7), the
        panel when no task is offered (5.3), the note when 8.4 gives the
        task no "usually" note or its card is the running card (8.5);
        fields are discarded (0.7)."""
        if self.exit is not None:
            return
        ui = self.ui
        self._slots()                   # emptied when the date has changed
        if ui.task is not None and not self.visible(ui.task):
            self._close_task()
        if ui.panel and not self.panel_offers():
            ui.panel = False
        if ui.note is not None and not self._note_stays(ui.note[0]):
            ui.note = None
        self._discard()

    def _note_stays(self, task):
        """8.5: False when 8.4 no longer gives the task a "usually" note
        or the task's card is the running card."""
        note = self.note(task)
        return note is not None and note["tappable"] and task != self.running_card()

    # ---- opening and closing (10.2) ----------------------------------------

    def _close_task(self):
        """Close the task view.  A note opened in it closes with it (a
        note that is open while a task view is was opened in it), and its
        dirty fields are discarded (0.7)."""
        ui = self.ui
        if ui.task is None:
            return
        ui.task = None
        ui.note = None
        for field in list(ui.dirty):
            if field[0] in OF_THE_TASK_VIEW:
                del ui.dirty[field]

    def _go(self, view, day):
        """Go to a view and day.  Going where the user already is does
        nothing; anything else closes the task view, the panel and an
        opened note."""
        ui = self.ui
        if (view, day) == (ui.view, ui.day):
            return
        self._close_task()
        ui.panel = False
        ui.note = None
        ui.view, ui.day = view, day

    def _open_task(self, task):
        ui = self.ui
        if ui.task == task:
            return                      # does nothing
        self._close_task()              # any other open task view
        ui.panel = False
        ui.note = None
        ui.task = task

    def _open_panel(self):
        ui = self.ui
        if ui.panel:
            return                      # does nothing
        self._close_task()
        ui.note = None
        ui.panel = True

    def _open_note(self, task, in_task_view):
        ui = self.ui
        if ui.note is not None and ui.note[0] == task:
            return                      # does nothing; its N stays
        if not in_task_view:
            self._close_task()
        ui.panel = False
        ui.note = (task, self.usually(task))    # the U shown when opened

    def _note_tap(self, action):
        """8.5: "Use N" or "Keep".  The note closes after the tap, also
        when 1.12 step 1 dropped the write; not when 1.12 stopped at step
        2 or 3 or failed in step 5 or 6 (section 3)."""
        task, n = self.ui.note
        self.last_outcome = None
        action(task, n)
        if self.last_outcome in ("written", "dropped"):
            self.ui.note = None

    # ---- controls ----------------------------------------------------------

    def _control(self, name, args):
        """None when the control is not shown or not enabled; otherwise a
        value that says which control it is.  Two presses are of the same
        control when these values are equal: True for every control but
        "Undo", whose value is the stamp of its slot (0.7)."""
        ui = self.ui
        if self.exit is not None or (name in EDITING and self.unavailable):
            return None
        task = args[0] if args else None
        shown = False
        if name == "show_view":
            shown = True
        elif name in ("show_previous_day", "show_next_day", "show_today"):
            shown = ui.view == "day"
        elif name in ("open_task", "tick", "untick", "put_on_todo", "put_on_day"):
            shown = self.card_shown(task)
        elif name in ("close_task", "close_panel", "close_note"):
            shown = {"close_task": ui.task is not None, "close_panel": ui.panel,
                     "close_note": ui.note is not None}[name]
        elif name == "open_panel":
            shown = bool(self.panel_offers())
        elif name == "open_note":
            note = self.card_note(task)
            where = task == ui.task if args[1] else task in self.view_tasks()
            shown = where and note is not None and note["tappable"]
        elif name in ("set_icon", "set_priority", "delete_task"):
            shown = task is not None and task == ui.task
        elif name in ("set_start", "clear_start"):                      # 3.7
            shown = task is not None and task == ui.task \
                and self.value(task, "place") is not None
        elif name in ("tick_step", "untick_step", "delete_step", "move_step"):
            shown = ui.task is not None and task in self.steps(ui.task)
        elif name == "change_folder":
            shown = ui.view == "settings" and self.folder_path is not None
        elif name == "move_to_next_day":
            shown = ui.panel and any(o["task"] == task for o in self.panel_offers())
        elif name == "start_timer":
            shown = self.card_shown(task) and self.timer_control(task) == "start"
        elif name == "stop_timer":
            shown = self.card_shown(self.running_card())
        elif name in ("still_working", "stop_now", "save_minutes_spent"):
            shown = self.question()
        elif name == "undo":
            return self._undo_control(task, args[1])
        elif name in ("use_usual", "keep_length"):
            shown = ui.note is not None
        else:
            raise ValueError("no such control: %r" % (name,))
        return True if shown else None

    def _undo_control(self, task, field):
        """7.5: the stamp of the slot whose offer is shown, or None."""
        if field == "len":
            shown = self.card_shown(task) and self.len_undo_line(task) is not None
        elif field == "place":
            line = self.shown_moved_line()
            shown = line is not None and line["task"] == task
        else:
            line = self.deleted_line()
            shown = line is not None and line["task"] == task
        return self._slots()[task, field][2] if shown else None

    @staticmethod
    def _checked(name, args):
        """The arguments of a press, complete; a value its control cannot
        give is an error of the caller."""
        counts = {"show_view": 1, "open_task": 1, "open_note": 2, "set_icon": 2,
                  "set_priority": 2, "tick": 1, "untick": 1, "delete_task": 1,
                  "put_on_todo": 1, "put_on_day": 3, "set_start": 2,
                  "clear_start": 1, "tick_step": 1, "untick_step": 1,
                  "delete_step": 1, "move_step": 2, "change_folder": 1,
                  "move_to_next_day": 1, "start_timer": 1, "undo": 2}
        if name == "open_note" and len(args) == 1:
            args = args + (False,)
        if len(args) != counts.get(name, 0):
            raise ValueError("wrong arguments for %r: %r" % (name, args))
        bad = (name == "show_view" and args[0] not in VIEWS
               or name == "undo" and args[1] not in UNDO_FIELDS
               or name == "put_on_day" and (items.to_date(args[1]) is None
                                            or not items.is_int(args[2], 0, 4))
               or name == "set_start" and not items.is_int(args[1], 0, 1440)
               # 3.3: the controls offer only these.
               or name == "set_icon" and args[1] not in items.ICONS
               or name == "set_priority" and not items.is_int(args[1], 0, 4))
        if bad:
            raise ValueError("wrong arguments for %r: %r" % (name, args))
        return args

    def press(self, name, *args):
        """One user action: a tap on, or a drop that uses, the control
        `name`.  Returns what the action's rule returns (for
        "change_folder": see App.change_folder)."""
        args = self._checked(name, args)
        self.refresh()
        control = self._control(name, args)
        if control is None:
            return None
        self.ui.folder_error = None
        # 0.7: the commit first, as an action of its own; then this action
        # only if the commit did not stop and the control is still shown
        # and enabled (for "Undo": still offers the same change).
        if not self._commit_before() or self._control(name, args) != control:
            return None
        result = self._perform(name, args)
        self.refresh()
        return result

    def _perform(self, name, args):
        ui = self.ui
        if name == "show_view":
            return self._go(args[0], ui.day)
        if name == "show_previous_day":
            return self._go("day", day_before(ui.day) or ui.day)
        if name == "show_next_day":
            return self._go("day", items.day_after(ui.day) or ui.day)
        if name == "show_today":
            return self._go("day", self.today())
        if name == "open_task":
            return self._open_task(args[0])
        if name == "close_task":
            return self._close_task()
        if name == "open_panel":
            return self._open_panel()
        if name == "close_panel":
            ui.panel = False
            return None
        if name == "open_note":
            return self._open_note(*args)
        if name == "close_note":
            ui.note = None
            return None
        if name == "use_usual":
            return self._note_tap(self.use_usual)
        if name == "keep_length":
            return self._note_tap(self.keep_length)
        if name == "change_folder":
            result = self.change_folder(args[0])
            if self.exit is None and result is not None:
                ui.folder_error = result
            return result
        if name == "move_to_next_day":
            return self.move(args[0], ui.day)
        rule = {"delete_task": self.delete, "save_minutes_spent": self._save,
                "clear_start": lambda task: self.set_start(task, None)}
        return (rule[name] if name in rule else getattr(self, name))(*args)

    def _save(self):
        """6.5, "Save": the commit of the field "Minutes actually spent"."""
        self._commit(("minutes_spent", None))
