"""What the simulator needs from an implementation of the rule book.

Two classes.  A `Host` knows how to start the implementation on the four
fake interfaces and how to look into its cache from outside.  `start`
returns an `Install`: one running process of the app.

The reference adapter is at the end.  The C core gets its own Host and
Install with the same methods; nothing else in harness/sim names the
reference.

Any call on an Install can raise harness.fakes.interfaces.Died when a
fake was told to kill the process there.  After that, and after `exit`
is no longer None, the simulator makes no more calls on the object.

What the checks do NOT take from the implementation: which lines it has
read (worked out from `positions` and the bytes in the folder), what the
cache then must hold, every effective value, the day totals, the offers,
which timer end is due and with which `x`, the snooze.  They take from it
only what it shows, to compare.
"""

from harness.reference.storage import ALREADY_RUNNING, NO_LOCAL_DATA, RESTART, App

__all__ = ["ALREADY_RUNNING", "NO_LOCAL_DATA", "RESTART", "Host", "Install",
           "ReferenceHost"]


class Host:
    """An implementation, not yet running."""

    def start(self, clock, rng, private, disk):
        """Start the app (SPEC.md 1.8) on a FakeClock, a FakeRandom, a
        FakePrivateStorage and a FakeDisk.  Returns an Install; look at
        its `exit`."""
        raise NotImplementedError

    def cache_token(self, private):
        """Something that is the same object (`is`) for as long as the
        cache in this app-private storage is the same cache, and another
        one once the cache was deleted and made anew (1.9).  None when
        there is no cache.  Read from the storage, not asked of the app:
        it is also called when no process runs."""
        raise NotImplementedError

    def positions(self, private):
        """{log name: (pos, head)} as the cache in this storage records
        them (1.7); None when there is no cache.  Read from the storage."""
        raise NotImplementedError


class Install:
    """One running process of the app."""

    exit = None     # None, ALREADY_RUNNING, NO_LOCAL_DATA or RESTART

    # ---- what the shell tells the core -----------------------------------

    def read_pass(self):
        """A file in the folder has changed (1.8)."""
        raise NotImplementedError

    def thirty_seconds(self):
        """30 seconds have passed (1.8, 1.10)."""
        raise NotImplementedError

    def time_passed(self):
        """The clock or the time zone changed: the local date may have
        changed, or the time the screen said it next changes has come
        (wp_time_passed)."""
        raise NotImplementedError

    def change_folder(self, path):
        """3.10.  Afterwards `exit` is RESTART when the folder was
        changed."""
        raise NotImplementedError

    # ---- user actions: each is at most one edit --------------------------

    def edit(self, writes):
        """One edit of raw writes [(item, field, value)] at the clock's
        now, as a user action (1.12; reference/storage.py App.edit,
        wp_test_edit).  The store-only runs (run kinds "store") use only
        this one."""
        raise NotImplementedError

    def create_task(self, text, day=None, part=None):       # 3.2
        raise NotImplementedError

    def set_title(self, task, text):                        # 3.3
        raise NotImplementedError

    def set_icon(self, task, icon):
        raise NotImplementedError

    def set_priority(self, task, prio):
        raise NotImplementedError

    def set_length(self, task, minutes):
        raise NotImplementedError

    def tick(self, task):                                   # 3.4
        raise NotImplementedError

    def untick(self, task):
        raise NotImplementedError

    def delete(self, task):                                 # 3.5
        raise NotImplementedError

    def put_on_todo(self, task):                            # 3.6
        raise NotImplementedError

    def put_on_day(self, task, day, part):
        raise NotImplementedError

    def set_start(self, task, start):                       # 3.7; None clears
        raise NotImplementedError

    def change_budget(self, index, minutes):                # 3.9
        raise NotImplementedError

    def create_step(self, task, text):                      # 3.8
        raise NotImplementedError

    def rename_step(self, step, text):
        raise NotImplementedError

    def tick_step(self, step):
        raise NotImplementedError

    def untick_step(self, step):
        raise NotImplementedError

    def delete_step(self, step):
        raise NotImplementedError

    def move_step(self, step, before):
        """Dropped before the step `before`, or at the end for None."""
        raise NotImplementedError

    def move(self, task, day):                              # 5.6
        """A tap on Move for `task` in the panel of `day`."""
        raise NotImplementedError

    def start_timer(self, task):                            # 6.1
        raise NotImplementedError

    def stop_timer(self):                                   # 6.2
        raise NotImplementedError

    def still_working(self):                                # 6.5
        raise NotImplementedError

    def stop_now(self):
        raise NotImplementedError

    def save_minutes(self, m):
        """6.5 "Save" with the value of the field; None for an empty one."""
        raise NotImplementedError

    def undo(self, task, field):                            # 7.3
        """`field` is "place", "len" or "deleted"."""
        raise NotImplementedError

    # ---- what the checks ask ---------------------------------------------

    def install_id(self):
        raise NotImplementedError

    def entries(self):
        """The cache (1.5): {(item, field): ((l, c, d), value bytes)}."""
        raise NotImplementedError

    def newest_lc(self):
        """(L, C) of 1.11."""
        raise NotImplementedError

    def unavailable(self):
        """True while the banner "Folder unavailable" shows (1.10)."""
        raise NotImplementedError

    def own_run(self):
        """The timer this install shows as its own (2.4): None or
        {"task": id, "start": time}."""
        raise NotImplementedError

    def question_shown(self):
        """6.5: "Did you forget this timer?" shows (not in "Folder
        unavailable" mode, 1.10)."""
        raise NotImplementedError

    def undo_offered(self, task, field):                    # 7.2
        raise NotImplementedError

    def day_line(self, day):
        """5.2: (text, amber)."""
        raise NotImplementedError

    def offers(self, day):
        """5.3-5.5: [{"task": id, "blue": bool}, ...] in the order shown."""
        raise NotImplementedError

    def todo_list(self):
        """4.1: the ids of the tasks on the To-do list."""
        raise NotImplementedError

    def start_shown(self, task):
        """4.4: the start time on the card of a task; None when the card
        shows none or the task has no card."""
        raise NotImplementedError


# ---- the Python reference --------------------------------------------------

class ReferenceHost(Host):
    """harness.reference.storage.App, or a subclass with a planted bug."""

    def __init__(self, new_app=App):
        self.new_app = new_app

    def start(self, clock, rng, private, disk):
        return ReferenceInstall(self.new_app(clock, rng, private, disk))

    def cache_token(self, private):
        return private.cache

    def positions(self, private):
        return None if private.cache is None else dict(private.cache.logs)


class ReferenceInstall(Install):
    def __init__(self, app):
        self.app = app

    @property
    def exit(self):
        return self.app.exit

    def read_pass(self):
        self.app.read_pass()

    def thirty_seconds(self):
        self.app.thirty_seconds_passed()

    def time_passed(self):
        self.app.time_passed()

    def change_folder(self, path):
        return self.app.change_folder(path)

    def edit(self, writes):
        return self.app.edit(self.app.now(), writes)[0]

    def install_id(self):
        return self.app.id

    def entries(self):
        return {key: (edit.stamp, write.value_bytes)
                for key, (edit, write) in self.app.cache().items()}

    def unavailable(self):
        return self.app.banner() is not None

    def offers(self, day):
        return [{"task": o["task"], "blue": o["blue"]} for o in self.app.offers(day)]

    def todo_list(self):
        return [task for _, group in self.app.todo_list() for task in group]

    def start_shown(self, task):
        card = self.app.card(task)
        return None if card is None else card["start"]


def _delegate(name):
    def call(self, *args, **kwargs):
        return getattr(self.app, name)(*args, **kwargs)
    call.__name__ = name
    return call


for _name in ("create_task", "set_title", "set_icon", "set_priority", "set_length",
              "tick", "untick", "delete", "put_on_todo", "put_on_day", "set_start",
              "change_budget", "create_step", "rename_step", "tick_step",
              "untick_step", "delete_step", "move_step", "move", "start_timer",
              "stop_timer", "still_working", "stop_now", "save_minutes", "undo",
              "newest_lc", "own_run", "question_shown", "undo_offered", "day_line"):
    setattr(ReferenceInstall, _name, _delegate(_name))
