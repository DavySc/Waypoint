"""Reference for the views and what is open on top of them: SPEC.md 10.1,
10.2, the opening and closing parts of 5.3, 8.5 and 10.7, section 9, and
the user-action half of 0.7.

A mixin for `Install` (install.py).  `Ui` is the view state an install
keeps in memory: which view and day, which task view, panel and note are
open, the content of the dirty fields.  It is not derived from the cache,
because the rule book makes it depend on what the user did; everything
else is recomputed on each question.

`press(control, ...)` is one user action other than a field event
(fields.py), as a shell reports it: the action, the item, and for "Undo"
the stamp of the slot (STACK.md).  The controls are
named after the draft core API (`wp_tick` is "tick"):

    show_view(view)                 "day", "todo", "settings" or
                                    "month" (10.2)
    show_previous_day()  show_next_day()  show_today()
    set_day_count(n)                1, 3 or 14 days shown (10.2)
    show_previous_month()  show_next_month()  show_this_month()
    show_day(day)                   a tap on a day of the Month view
                                    (10.9)
    open_add(day, part)             an "Add task" control (10.2); day
                                    None: on the To-do list
    add_set_icon(icon)  add_set_priority(prio)  add_put_on_todo()
    add_put_on_day(day, part)  add_set_start(start)  add_clear_start()
    add_delete_step(key)  add_save()  add_cancel()
                                    the controls of the add sheet (3.12)
    open_task(task)   close_task(task)                          (10.7)
    open_panel(day)   close_panel()  the panel of a day shown   (5.3)
    open_note(task, in_task_view=False)   close_note(task)      (8.5)
    fold_steps(task)   unfold_steps(task)   the card of `task`  (10.7)
    set_icon(task, icon)   set_priority(task, prio)             (3.3)
    tick(task)   untick(task)   delete_task(task)               (3.4, 3.5)
    put_on_todo(task)   put_on_day(task, day, part)             (3.6)
    drop_on_todo(task, before)   drop_on_day(task, day, part, before)
                                    a drag dropped before the card of
                                    `before`, or at the end when it
                                    is None                      (3.6)
    set_start(task, start)   clear_start(task)                  (3.7)
    tick_step(step)   untick_step(step)   in the task view, or
                                    on an unfolded card (10.7): of the
                                    task view when it shows the step,
                                    else of the step's own task
    tick_step_of(task, step)   untick_step_of(task, step)
                                    the same on the card or task view
                                    of `task` (an occurrence, 2.7)
    set_repeat(task, every)         an `every` of 2.1, or None for
                                    Never                       (3.13)
    delete_step(step)   set_step_icon(step, icon)   in the task view
    move_step(step, before)         before the step `before`, or
                                    at the end when it is None   (3.8)
    change_folder_tapped()    change_folder(path)               (3.10)
    move_to_next_day(task)                                      (5.6)
    start_timer(task)   stop_timer(task)                        (6.1, 6.2)
    still_working()   stop_now()   save_minutes_spent()         (6.5)
    save_typed_minutes(task, done)  the "Save" of the open task view's
                                    "How long did it take?", with the
                                    task's `done` as shown       (6.6)
    undo(task, field, stamp)        "place", "len" or "deleted"; "seg"
                                    with a segment id as `task`  (7.3)
    use_usual(task, n)   keep_length(task)   of the note of `task`,
                                    "Use N" with its N           (8.5)
    add_suggestion(title, reason)   take_back_suggestion(title, reason)
                                    the "+" or the check of a
                                    suggested task                (3.11)
    show_other_suggestions()        the next page of them        (4.5)
    set_device_name(text)           no control: the device's name, which
                                    the interface gives after a start
                                    (1.15)

An action can have had to wait for a read pass or another action (0.1):
the press then names a control of an earlier screen.  It is carried out
only if, when its turn comes, a control that stands for the same action
on the same item is shown and enabled: a tick control and not an un-tick
control, the Stop control of that task's card, the "Undo" of the slot
with that stamp, a step and the step it was dropped before that are both
steps of the open task view, a step's tick control of the task view or
of an unfolded card, a card's control on the glance (10.8: tick, a
step's tick, Start or Stop, open its task view, while the glance still
shows that card with that control), a fold control and not an unfold control, "Use N" of that task's note with the same
N, the close control of that task's view or note.  The commit of 0.7 is made first, also
before a press that is then not carried out, and the test is made once,
after it.

`stop_timer()`, `undo(task, field)`, `use_usual()`, `use_usual(task)`,
`keep_length()`, `close_task()`, `close_note()` and `open_panel()` (the
first day shown), without their last
arguments, are the control as the screen shows it at that moment: the
press of a user who did not have to wait.
`chosen(control, ...)` gives the complete press for the screen as it is,
to be made later: `press(*chosen)`.

`refresh()` is the display being refreshed: it applies what the rule book
says happens by itself (the date changed, a task view, panel or note
closes, a field is discarded).  Every event starts and ends with it, a
read pass of an `App` ends with it, and `screen()` starts with it.
"""

import datetime

from harness.reference import items
from harness.reference.fields import OF_THE_ADD_SHEET, OF_THE_TASK_VIEW
from harness.reference.month import month_after, month_before, month_of
from harness.reference.timer import MINUTE

VIEWS = ("day", "todo", "settings")
# 10.2: with the Month view (10.9).  VIEWS stays the three of before, so
# that what draws from it (the vectors, the comparison) draws as it did.
ALL_VIEWS = VIEWS + ("month",)
LISTED = ("day", "todo", "month")         # the views with the To-do list
DAY_COUNTS = (1, 3, 14)                     # 10.2: the days the Day view shows
UNDO_FIELDS = ("place", "len", "deleted", "seg")

# The controls that make an edit: disabled in "Folder unavailable" mode
# (1.10).  The others move between views, open or close something, or
# choose another folder ("Settings stays usable").
EDITING = frozenset((
    "set_icon", "set_priority", "tick", "untick", "delete_task",
    "put_on_todo", "put_on_day", "drop_on_todo", "drop_on_day", "set_start", "clear_start", "tick_step",
    "untick_step", "tick_step_of", "untick_step_of", "set_repeat",
    "delete_step", "set_step_icon", "move_step", "move_to_next_day",
    "start_timer", "stop_timer", "still_working", "stop_now",
    "save_minutes_spent", "save_typed_minutes", "undo", "use_usual", "keep_length",
    "add_suggestion", "take_back_suggestion", "add_save"))
# The controls of the add sheet (3.12) other than "Save".
ADD_CONTROLS = ("add_set_icon", "add_set_priority", "add_put_on_todo", "add_put_on_day",
                "add_set_start", "add_clear_start", "add_delete_step", "add_cancel")


def day_before(day):
    """The previous calendar day, or None before 1970-01-01."""
    date = items.to_date(day)
    return None if date == items.FIRST_DAY else \
        items.to_day(date - datetime.timedelta(days=1))


class Ui:
    def __init__(self, day):
        self.view = "day"               # 10.1: a start opens the Day view
        self.day = day                  # the first day of the Day view
        self.days = 1                   # how many days it shows (10.1: 1)
        self.task = None                # the task whose task view is open
        self.panel = None               # the day whose panel (5.3) is open
        self.note = None                # the opened note: (task, N of 8.5)
        self.unfolded = set()           # tasks whose cards are unfolded (10.7)
        self.month = None               # the Month view's month (10.9), "YYYY-MM-01"
        self.add = None                 # the draft of the open add sheet (3.12)
        self.dirty = {}                 # field -> content (0.7)
        # 3.10: "Cannot use this folder" is shown in Settings until the
        # user's next action, whatever that action does.
        self.folder_error = None
        # 4.5: the page of suggested tasks and the added tasks, (task,
        # key), memory only; forgotten when the date changes (9.1).
        self.suggest_day = day
        self.suggest_page = 0
        self.suggest_added = []

    def clone(self):
        other = Ui(self.day)
        other.__dict__.update(self.__dict__)
        other.dirty = dict(self.dirty)
        other.unfolded = set(self.unfolded)
        other.suggest_added = list(self.suggest_added)
        if self.add is not None:
            other.add = dict(self.add, steps=list(self.add["steps"]))
        return other


class Views:
    # An install without a folder (install.py) never ends, is never in
    # "Folder unavailable" mode and has no folder to show.
    exit = None
    unavailable = False
    folder_path = None

    # ---- what is on the screen -------------------------------------------

    def shown_days(self):
        """10.2: the days of the Day view, first its day, then the days
        after it up to 9999-12-31, `ui.days` in all at most."""
        days = [self.ui.day]
        while len(days) < self.ui.days and items.day_after(days[-1]) is not None:
            days.append(items.day_after(days[-1]))
        return days

    def view_tasks(self):
        """The tasks whose cards the view shows, in the order shown: in
        the Day view its days and the To-do list beside them (10.2)."""
        ui = self.ui
        if ui.view not in LISTED:
            return []
        todo = [t for _, group in self.todo_list() for t in group]
        if ui.view != "day":
            return todo                 # the To-do view; beside the month (10.9)
        return [t for day in self.shown_days() for part in self.day_parts(day)
                for t in part] + todo

    def todo_tasks_shown(self):
        """The tasks whose cards the To-do list shows, in the To-do view and
        beside the days in the Day view (10.2)."""
        if self.ui.view not in LISTED:
            return []
        return [t for _, group in self.todo_list() for t in group]

    def card_shown(self, task):
        """True when the card of `task` is on the screen: in the view, or
        as the open task view, which shows everything the card shows
        (10.7)."""
        return task is not None and (task == self.ui.task or task in self.view_tasks())

    def fold(self, task):
        """10.7: "folded" or "unfolded" for the card of a task with a
        visible step, None for one with none.  The task view's card has no
        fold control (`shown_card`)."""
        if not self.steps(task):
            return None
        return "unfolded" if task in self.ui.unfolded else "folded"

    def step_task(self, step):
        """The task whose step control `tick_step(step)` is: the open task
        view's when it shows the step, else the step's own task."""
        ui = self.ui
        if ui.task is not None and step in self.steps(ui.task):
            return ui.task
        return self.value(step, "task")

    def step_shown(self, step, task):
        """True when `step` is shown with its tick control on `task`: a
        step of the open task view, or of an unfolded card in the view
        (10.7)."""
        ui = self.ui
        if step not in self.steps(task):
            return False
        return task == ui.task or (task in ui.unfolded and task in self.view_tasks())

    def step_on_glance(self, step, task):
        """10.8: `step` is a visible step of a card of the glance, the
        card of `task`."""
        return self.glance_shown(task) and step in self.steps(task)

    def glance_days(self):
        """10.8: today and the day after it (today alone on 9999-12-31)."""
        today = self.today()
        after = items.day_after(today)
        return [today] if after is None else [today, after]

    def glance_tasks(self):
        """10.8: the tasks whose cards the glance shows: those of its
        days in the order of the Day view, then the running card when its
        task is elsewhere."""
        tasks = [t for day in self.glance_days() for part in self.day_parts(day)
                 for t in part]
        running = self.running_card()
        return tasks + ([running] if running is not None and running not in tasks else [])

    def glance_shown(self, task):
        """10.8: True when the glance shows the card of `task`."""
        return task is not None and task in self.glance_tasks()

    def next_task(self):
        """10.10: the next task, or None: the first task of today not done
        whose start is not after the current time of day, else the first
        task of today not done, in the order of 4.2."""
        if self.running_card() is not None:
            return None
        now = self.time_of_day()
        first = None
        for part in self.day_parts(self.today()):
            for task in part:
                if self.value(task, "done") is not None:
                    continue
                start = self.value(task, "place")["start"]
                if start is None or start <= now:
                    return task
                if first is None:
                    first = task
        return first

    def later_starts(self):
        """10.10: the clock times (0.1) at which the start of a task of
        today not done is reached, for the starts after the current time
        of day; none while there is a running card (there is no next
        task then) or while today was replaced (the time of day stays)."""
        if self.running_card() is not None or not self.date_in_range():
            return []
        now = self.time_of_day()
        return [self.today_start() + start * MINUTE
                for part in self.day_parts(self.today()) for task in part
                if self.value(task, "done") is None
                for start in (self.value(task, "place")["start"],)
                if start is not None and start > now]

    def question(self):
        """6.5: "Did you forget this timer?" is shown (with a folder, not
        in "Folder unavailable" mode: 1.10, storage.py)."""
        return self.question_shown()

    def day_offers(self, day):
        """5.3: the offers of `day` while it is a day shown, else none."""
        shown = self.ui.view == "day" and day in self.shown_days()
        return self.offers(day) if shown else []

    def panel_offers(self):
        """5.3: the offers of the open panel's day."""
        return self.day_offers(self.ui.panel) if self.ui.panel is not None else []

    def shown_moved_lines(self):
        """7.5: the `place` lines at the top of each day shown and of the
        To-do list (None where there is none)."""
        if self.ui.view == "day":
            return [self.moved_line(day) for day in self.shown_days()] + [self.moved_line(None)]
        if self.ui.view in ("todo", "month"):
            return [self.moved_line(None)]
        return []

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
        if self._suggest_state().suggest_page > 0:     # 4.5, 9.1 (page 0 stays 0)
            self._page(len(self.suggestions()))
        if ui.task is not None and not self.visible(ui.task):
            self._close_task()
        if ui.panel is not None and not self.panel_offers():
            ui.panel = None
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

    def _close_add(self):
        """The add sheet closes: its draft is forgotten and its inputs are
        discarded (0.7, 3.12)."""
        ui = self.ui
        ui.add = None
        for field in list(ui.dirty):
            if field[0] in OF_THE_ADD_SHEET:
                del ui.dirty[field]

    def _go(self, view, day, days=None, month=None):
        """Go to a view and day (and number of days, and month of the
        Month view).  Going where the user already is does nothing;
        anything else closes the task view, the panel, an opened note and
        the add sheet.  The Month view shows `month`, by default the month
        of the Day view's first day (10.2); the other views no month."""
        ui = self.ui
        days = ui.days if days is None else days
        if view != "month":
            month = None
        elif month is None:
            # 10.2: showing the view already shown does nothing; in the
            # Month view that keeps the month it shows.
            month = ui.month if ui.view == "month" else month_of(day)
        if (view, day, days, month) == (ui.view, ui.day, ui.days, ui.month):
            return
        self._close_task()
        self._close_add()
        ui.panel = None
        ui.note = None
        ui.view, ui.day, ui.days, ui.month = view, day, days, month

    def _open_task(self, task):
        ui = self.ui
        if ui.task == task:
            return                      # does nothing
        self._close_task()              # any other open task view
        self._close_add()
        ui.panel = None
        ui.note = None
        ui.task = task

    def _open_panel(self, day):
        ui = self.ui
        if ui.panel == day:
            return                      # does nothing
        self._close_task()
        self._close_add()
        ui.note = None
        ui.panel = day                  # the panel of another day closes

    def _open_note(self, task, in_task_view):
        ui = self.ui
        if ui.note is not None and ui.note[0] == task:
            return                      # does nothing; its N stays
        if not in_task_view:
            self._close_task()
        self._close_add()
        ui.panel = None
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
        """0.1: True when a control that stands for this action on this
        item is shown and enabled now."""
        ui = self.ui
        if self.exit is not None or (name in EDITING and self.unavailable):
            return False
        task = args[0] if args else None
        if name == "show_view":
            return True
        if name in ("show_previous_day", "show_next_day", "show_today", "set_day_count"):
            return ui.view == "day"
        if name in ("show_previous_month", "show_next_month", "show_this_month"):
            return ui.view == "month"
        if name == "show_day":
            # 0.1: "a day of the Month view (10.9) only while that day is
            # shown in it".
            return args[0] in self.month_shown_days()
        if name == "open_add":
            return ui.view in LISTED    # 10.2; an open sheet: nothing, below
        if name in ADD_CONTROLS or name == "add_save":
            if ui.add is None:
                return False
            if name in ("add_set_start", "add_clear_start"):
                return ui.add["day"] is not None
            if name == "add_delete_step":
                # 0.1: "only for the same step".
                return any(k == args[0] for k, _ in ui.add["steps"])
            return True
        if name == "open_task":
            # 10.9: a chip counts as a card shown for this and 3.6 with no
            # position; 10.8: a card of the glance opens its task view too.
            return (self.card_shown(task) or self.chip_shown(task)
                    or self.glance_shown(task))
        if name in ("put_on_todo", "put_on_day"):
            # 10.9: a chip counts as a card shown for these, and only these.
            # 3.6: an occurrence's task view has no "To-do" control.
            return (self.card_shown(task) or self.chip_shown(task)) \
                and (name == "put_on_day" or self.occurrence(task) is None)
        if name in ("drop_on_todo", "drop_on_day"):
            # 0.1: "only if the task it was dropped before, if it was not
            # dropped at the end, is still a visible task on the target".
            before = args[-1]
            if before is None:
                return self.card_shown(task)
            day, part = (None, None) if name == "drop_on_todo" else args[1:3]
            return self.card_shown(task) and before in self.target_list(day, part)
        if name in ("tick", "untick"):
            # 0.1: "a tick control that has become an un-tick control
            # does not" stand for the same action.
            return (self.card_shown(task) or self.glance_shown(task)) \
                and (self.value(task, "done") is None) == (name == "tick")
        # 0.1: "a control that closes a task view or a note only if it
        # would close the same task's view or note".  The panel, the day
        # total and the three controls of the question of 6.5 name no
        # item: one of its kind that is shown is the same control.
        if name == "close_task":
            return ui.task is not None and ui.task == task
        if name == "close_note":
            return ui.note is not None and ui.note[0] == task
        if name == "close_panel":
            return ui.panel is not None
        if name == "open_panel":
            # 0.1: "a day total (5.3) only of the same day".
            return bool(self.day_offers(args[0]))
        if name == "open_note":
            note = self.card_note(task)
            where = task == ui.task if args[1] else task in self.view_tasks()
            return where and note is not None and note["tappable"]
        if name == "delete_task":
            # 10.7: in the task view, and on a card of the To-do list.
            return task is not None and (task == ui.task or task in self.todo_tasks_shown())
        if name in ("set_icon", "set_priority"):
            return task is not None and task == ui.task
        if name in ("set_start", "clear_start"):                        # 3.7
            return task is not None and task == ui.task \
                and self.value(task, "place") is not None
        if name in ("tick_step", "untick_step", "tick_step_of", "untick_step_of"):
            # 10.7: the task view's steps, and those of an unfolded card;
            # 0.1: "of the same task".
            step, on = (args[1], task) if name.endswith("_of") else (task, self.step_task(task))
            # 10.8: and the visible steps of a card of the glance.
            return (self.step_shown(step, on) or self.step_on_glance(step, on)) \
                and self.step_ticked(on, step) == name.startswith("untick")
        if name == "set_repeat":                                        # 3.13
            return task is not None and task == ui.task and self.has_repeat_control(task)
        if name in ("fold_steps", "unfold_steps"):
            # 0.1: a fold control that has become an unfold control does
            # not stand for the same action.  Only a card in the view has
            # them (10.7: not the task view's).
            return task in self.view_tasks() \
                and self.fold(task) == ("unfolded" if name == "fold_steps" else "folded")
        if name in ("delete_step", "set_step_icon"):
            return ui.task is not None and task in self.steps(ui.task)
        if name == "move_step":
            # 0.1: "only if the step and the step it was dropped before,
            # if it was not dropped at the end, are still visible steps of
            # the task".  Dropped before itself, it is moved to the place
            # it has, which 3.8 says does nothing.
            there = self.steps(ui.task) if ui.task is not None else []
            return task in there and (args[1] is None or args[1] in there)
        if name in ("change_folder", "change_folder_tapped"):
            return ui.view == "settings" and self.folder_path is not None
        if name == "move_to_next_day":
            return any(o["task"] == task for o in self.panel_offers())
        if name == "start_timer":
            # 10.8, 10.10: also on a card of the glance; the Start of the
            # next line is that of the next task, a card of the glance.
            return (self.card_shown(task) or self.glance_shown(task)) \
                and self.timer_control(task) == "start"
        if name == "stop_timer":
            # 10.3: the Stop control is the timer control of the running
            # card; on any other card it is a Start control or none.  The
            # glance always shows the running card (10.8).
            return (self.card_shown(task) or self.glance_shown(task)) \
                and self.timer_control(task) == "stop"
        if name in ("still_working", "stop_now", "save_minutes_spent"):
            return self.question()
        if name == "save_typed_minutes":
            # 6.6; 0.1: "only while that task's task view is open and the
            # task's effective `done` is the one it had when the control
            # was used".
            return task is not None and task == ui.task and self.untimed_today(task) \
                and self.value(task, "done") == args[1]
        if name == "undo":
            # 0.1: "an 'Undo' control only with the same slot stamp".
            stamp = self._undo_control(task, args[1])
            return stamp is not None and stamp == args[2]
        if name in ("add_suggestion", "take_back_suggestion"):
            # 0.1: "the control of a suggested task only for a suggestion
            # with the same key and reason that is still shown on the
            # page, added or not as it was".
            return ui.view in LISTED and self.suggestion_shown(
                args[0], args[1], name == "take_back_suggestion")
        if name == "show_other_suggestions":
            return ui.view in LISTED and bool(self.suggestions())
        if name == "use_usual":
            # 0.1: "a 'Use N' control (8.5) only with the same N".
            return ui.note is not None and ui.note == (task, args[1])
        if name == "keep_length":
            # SPEC? 8.5: "Keep" writes `kept = N`, the N of the note, and
            # 0.1 asks the same N only of "Use N", whose text shows it.
            # Reading taken: as written, "Keep N'" of the task's note
            # whatever its N; a Keep that waited while the note was
            # opened again with another N writes the new N.
            return ui.note is not None and ui.note[0] == task
        raise ValueError("no such control: %r" % (name,))

    def _undo_control(self, task, field):
        """7.5: the stamp of the slot whose offer is shown, or None."""
        if field == "len":
            shown = self.card_shown(task) and self.len_undo_line(task) is not None
            # 7.5: the slot is the series' for an occurrence.
            return self._slots()[self.series_of(task), field][2] if shown else None
        if field == "place":
            shown = any(line is not None and line["task"] == task
                        for line in self.shown_moved_lines())
        elif field == "seg":
            # 7.5: on the card of the segment's task (`task` is the
            # segment's id).
            after = self._slots().get((task, field), (None, None))[1]
            line = None if after is None or not self.card_shown(after["task"]) \
                else self.typed_undo_line(after["task"])
            shown = line is not None and line["item"] == task
        else:
            line = self.deleted_line()
            shown = line is not None and line["task"] == task
        return self._slots()[task, field][2] if shown else None

    # The controls whose last argument can be left out of a press: the
    # control is then the one the screen shows at that moment.
    SHORT = {"stop_timer": (0,), "undo": (2,), "use_usual": (0, 1), "keep_length": (0,),
             "save_typed_minutes": (1,),
             "close_task": (0,), "close_note": (0,), "open_panel": (0,)}

    def _complete(self, name, args):
        """The arguments of a press, completed from the screen as it is
        (STACK.md: a shell reports what was used as the core last
        described it)."""
        if len(args) not in self.SHORT.get(name, ()):
            if name == "undo" and args[2] is not None:
                args = args[:2] + (tuple(args[2]),)
            return args
        ui = self.ui
        if name == "stop_timer":
            return (self.running_card(),)
        if name == "undo":
            return args + (self._undo_control(*args),)
        if name == "close_task":
            return (ui.task,)
        if name == "open_panel":
            return (ui.day,)
        if name == "save_typed_minutes":
            return (args[0], self.value(args[0], "done") if isinstance(args[0], str)
                    and items.kind_of(args[0]) == "t" else None)
        task = args[0] if args else ui.note[0] if ui.note is not None else None
        if name == "use_usual":
            return (task, ui.note[1] if ui.note is not None and ui.note[0] == task else None)
        return (task,)

    def chosen(self, name, *args):
        """The user chooses a control from the screen as it is: the press
        to make when the action's turn comes (0.1), `press(*chosen)`."""
        args = self._checked(name, args)
        self.refresh()
        return (name,) + self._complete(name, args)

    @staticmethod
    def _checked(name, args):
        """The arguments of a press, complete; a value its control cannot
        give is an error of the caller."""
        counts = {"show_view": 1, "open_task": 1, "open_note": 2, "set_icon": 2,
                  "set_priority": 2, "tick": 1, "untick": 1, "delete_task": 1,
                  "put_on_todo": 1, "put_on_day": 3, "set_start": 2,
                  "drop_on_todo": 2, "drop_on_day": 4,
                  "clear_start": 1, "tick_step": 1, "untick_step": 1,
                  "delete_step": 1, "set_step_icon": 2, "move_step": 2, "change_folder": 1,
                  "move_to_next_day": 1, "start_timer": 1, "stop_timer": 1,
                  "save_typed_minutes": 2,
                  "undo": 3, "use_usual": 2, "keep_length": 1, "close_task": 1,
                  "close_note": 1, "set_day_count": 1, "open_panel": 1,
                  "fold_steps": 1, "unfold_steps": 1,
                  "tick_step_of": 2, "untick_step_of": 2, "set_repeat": 2,
                  "fold_steps": 1, "unfold_steps": 1,
                  "show_previous_month": 0, "show_next_month": 0, "show_this_month": 0,
                  "show_day": 1, "open_add": 2, "add_set_icon": 1, "add_set_priority": 1,
                  "add_put_on_todo": 0, "add_put_on_day": 2, "add_set_start": 1,
                  "add_clear_start": 0, "add_delete_step": 1, "add_save": 0, "add_cancel": 0,
                  "add_suggestion": 2, "take_back_suggestion": 2}
        if name == "open_note" and len(args) == 1:
            args = args + (False,)
        if len(args) != counts.get(name, 0) and len(args) not in Views.SHORT.get(name, ()):
            raise ValueError("wrong arguments for %r: %r" % (name, args))
        bad = (name == "show_view" and args[0] not in ALL_VIEWS
               or name in ("show_day", "add_put_on_day")
               and (not isinstance(args[0], str) or items.to_date(args[0]) is None)
               or name == "add_put_on_day" and not items.is_int(args[1], 0, 4)
               or name == "open_add" and not (
                   args[0] is None or isinstance(args[0], str)
                   and items.to_date(args[0]) is not None and items.is_int(args[1], 0, 4))
               or name == "add_set_icon" and args[0] not in items.ICONS
               or name == "add_set_priority" and not items.is_int(args[0], 0, 4)
               or name == "add_set_start" and not items.is_int(args[0], 0, 1440)
               or name == "add_delete_step" and not items.is_int(args[0], 1, 2 ** 31)
               or name == "undo" and args[1] not in UNDO_FIELDS
               or name == "move_step" and args[1] is not None
               and not isinstance(args[1], str)
               or name in ("put_on_day", "drop_on_day")
               and (items.to_date(args[1]) is None or not items.is_int(args[2], 0, 4))
               or name in ("drop_on_todo", "drop_on_day") and args[-1] is not None
               and not isinstance(args[-1], str)
               or name == "set_start" and not items.is_int(args[1], 0, 1440)
               or name == "set_day_count" and args[0] not in DAY_COUNTS
               or name in ("add_suggestion", "take_back_suggestion")
               and not (isinstance(args[0], str) and isinstance(args[1], str))
               or name == "open_panel" and len(args) == 1 and (not isinstance(args[0], str)
                                            or items.to_date(args[0]) is None)
               # 3.3: the controls offer only these.
               or name in ("set_icon", "set_step_icon") and args[1] not in items.ICONS
               or name == "set_priority" and not items.is_int(args[1], 0, 4)
               or name == "set_repeat" and args[1] is not None
               and args[1] not in items.REPEATS)
        if bad:
            raise ValueError("wrong arguments for %r: %r" % (name, args))
        return args

    def press(self, name, *args):
        """One user action: a tap on, or a drop that uses, the control
        `name`.  Returns what the action's rule returns (for
        "change_folder": see App.change_folder).

        "set_device_name"(text) is no control: the interface gives the
        device's name after a start (1.15), which is no user action (no
        commit of 0.7, no end of "Cannot use this folder")."""
        if name == "set_device_name":
            if len(args) != 1 or not isinstance(args[0], str):
                raise ValueError("wrong arguments for %r: %r" % (name, args))
            self.refresh()
            if self.exit is None:
                self.set_device_name(args[0])
                self.refresh()
            return None
        args = self._checked(name, args)
        self.refresh()
        if self.exit is not None:
            return None
        args = self._complete(name, args)
        # 3.10: "until the user's next action, whatever that action does".
        self.ui.folder_error = None
        # 0.1, 0.7: the commit first, as an action of its own, also when
        # this action then does nothing or is not carried out; then the
        # test, once: this action only if the commit did not stop and its
        # control is shown and enabled.
        if not self._commit_before() or not self._control(name, args):
            return None
        result = self._perform(name, args)
        self.refresh()
        return result

    def _perform(self, name, args):
        ui = self.ui
        if name == "show_view":
            return self._go(args[0], ui.day)
        if name in ("show_previous_month", "show_next_month"):
            step = month_before if name == "show_previous_month" else month_after
            return self._go("month", ui.day, month=step(ui.month) or ui.month)
        if name == "show_this_month":
            return self._go("month", ui.day, month=month_of(self.today()))
        if name == "show_day":
            return self._go("day", args[0])
        if name == "open_add":
            return self._open_add(*args)
        if name == "add_cancel":
            return self._close_add()
        if name == "show_previous_day":
            return self._go("day", day_before(ui.day) or ui.day)
        if name == "show_next_day":
            return self._go("day", items.day_after(ui.day) or ui.day)
        if name == "show_today":
            return self._go("day", self.today())
        if name == "set_day_count":
            return self._go(ui.view, ui.day, args[0])       # a control of the Day view
        if name == "open_task":
            return self._open_task(args[0])
        if name == "close_task":
            return self._close_task()
        if name == "open_panel":
            return self._open_panel(args[0])
        if name == "close_panel":
            ui.panel = None
            return None
        if name == "open_note":
            return self._open_note(*args)
        if name == "close_note":
            ui.note = None
            return None
        if name == "fold_steps":                                        # 10.7
            ui.unfolded.discard(args[0])
            return None
        if name == "unfold_steps":
            ui.unfolded.add(args[0])
            return None
        if name == "use_usual":
            return self._note_tap(self.use_usual)
        if name == "keep_length":
            return self._note_tap(self.keep_length)
        if name == "stop_timer":
            return self.stop_timer()
        if name == "undo":
            return self.undo(args[0], args[1])
        if name == "change_folder_tapped":
            # A tap on "Change" (Settings) is a user action of its own:
            # it commits a dirty field (0.7) and ends "Cannot use this
            # folder" (3.10), above.  The shell then shows its folder
            # picker; a picker the user cancels reaches the core as
            # nothing more, one that chooses F as change_folder(F).
            return None
        if name == "change_folder":
            result = self.change_folder(args[0])
            if self.exit is None and result is not None:
                ui.folder_error = result
            return result
        if name == "move_to_next_day":
            return self.move(args[0], ui.panel)
        if name in ("tick_step", "untick_step", "tick_step_of", "untick_step_of"):
            step, on = (args[1], args[0]) if name.endswith("_of") \
                else (args[0], self.step_task(args[0]))
            rule = getattr(self, name[:-3] if name.endswith("_of") else name)
            # The step's own task: the rule of 3.8 as it was.
            return rule(step) if self.occurrence(on) is None else rule(step, on)
        if name == "set_repeat":
            return self._set_repeat(*args)
        if name == "save_typed_minutes":
            # 6.6, "Save": the commit of the field "How long did it take?".
            return self._commit(("typed_minutes", None))
        rule = {"delete_task": self.delete, "save_minutes_spent": self._save,
                "clear_start": lambda task: self.set_start(task, None)}
        return (rule[name] if name in rule else getattr(self, name))(*args)

    def _set_repeat(self, task, every):
        """3.13; the task view (and the fold state) of a task that became a
        series is its first occurrence's."""
        ui = self.ui
        self.set_repeat(task, every)
        if self.is_series(task):
            first = items.occ_id(task, self.value(task, "place")["day"])
            if ui.task == task:
                ui.task = first
            if task in ui.unfolded:
                ui.unfolded.add(first)

    def _save(self):
        """6.5, "Save": the commit of the field "Minutes actually spent"."""
        self._commit(("minutes_spent", None))
