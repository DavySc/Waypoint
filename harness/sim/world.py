"""The simulated world: two or three devices, the sync tool between their
folders, the faults of HARNESS.md layer 4, and the steps of a run.

A step is an **op**: a tuple of plain values, `(name, ...)`.  Tasks,
steps and files are named in an op by a number that is resolved when the
op is carried out (`pick % how many there are`), so a list of ops can be
carried out again with some of them left out (shrinking, run.py).  An op
that has nothing to act on does nothing.

Everything random comes from the one generator given to `next_op`; the
devices' own FakeRandom objects are seeded from the device number.  The
world is single-threaded: an app call runs to its end before anything
else happens.

Time: the world has one true time; a device's clock shows true time plus
the device's offset.  "advance" moves true time (all clocks with it),
"jump" changes one device's offset, "zone" its time zone (the UTC offset
its clock reports).  After each the shell of every running app whose
clock changed calls time_passed (the core reports when what it shows
next changes; a shell also calls it when the local date changes).

The ops, and the fault of HARNESS.md layer 4 each one is:

    user n (action ...)     a user action on device n (every action of
                            adapter.Install); "tick_timed" and the like
                            act on a task some device is timing
    pass n, thirty n        a file changed / 30 seconds passed (1.8, 1.10)
    settle n                every other own log arrives whole; read pass
    close, start, restart   the app closes and starts (7.4, 1.8)
    second n                a second process of the install (1.13)
    advance ms              true time goes on
    sync s n ...            "sync delivers any prefix of any log, in any
                            order, late or twice" (a prefix of a log that
                            only grows is an older state of it) and "sync
                            creates conflict copies"
    (kind.shared)           "two installs share an install id": devices 0
                            and 1; their logs reach others as conflict
                            copies
    faulty n fault k (action ...)
                            "the app dies at every point inside an edit":
                            before the append, during it after k bytes
                            (-1: the whole line without its newline; more
                            than the line: after the append, before the
                            flush), after the flush and before the cache
                            update; "an append, a flush or a cache
                            transaction fails": append fails, short write,
                            flush fails (the whole line is in the file),
                            the transaction of step 6 fails
    cache_delete, cache_unreadable, cache_fail
                            "the cache is deleted" (between a close and
                            a start, 1.9), cannot be opened at
                            the next start, or a later transaction fails
                            (with count 2 the rebuild fails too: "Cannot
                            open local data")
    away, read_only, unopenable
                            "the folder is unavailable"
    unreadable n pick own   a log "cannot be read for a while"
    vanish, comeback        "a log vanishes from the folder and comes back"
    heal n                  the faults above end
    jump n delta            "a device clock ... jumps" (kind.jumps);
                            "ahead, behind" are the offsets of kind.skew
    folder n path False     "the folder is changed (3.10) ... without
                            unreadable logs"
    damage                  "lines are damaged on disk"         (kind.rough)
    shrink                  a log "shrinks"                     (kind.rough)
    replace                 a log "is replaced by a different one of the
                            same name"                          (kind.rough)
    folder n path True pick "the folder is changed ... with ... unreadable
                            logs"                               (kind.rough)
    power n                 the power goes off: the app ends without
                            closing, and what it appended and did not
                            flush is lost (1.12 step 5, 1.8)

The simulator never puts a cache back to an older state.
"""

from harness.fakes.interfaces import (
    Died, FakeClock, FakeDisk, FakePrivateStorage, FakeRandom)
from harness.reference import items
from harness.sim import view
from harness.sim.adapter import ALREADY_RUNNING, RESTART
from harness.sim.checks import Checker, Failure, is_log

BASE = 1_800_000_000_000            # true time at the start of a run
PATHS = ("/private/logs", "/shared/a", "/shared/b")
TITLES = ("a", "b", "write the report", "  call Ana  ", "", "üben", "a")
LENGTHS = (0, 15, 30, 45, 60, 120, 240, 30, 60)
BUDGETS = (0, 30, 60, 90, 45, 60, 480)
ADVANCES = (1, 1, 50, 1_000, 31_000, 60_000, 60_000, 600_000, 600_000, 2_700_000,
            2_700_000, 2_700_000, 10_800_000, 93_600_000)
ZONES = (0, -600, 60, 540, -300, 840, 330, 120)     # minutes east of UTC
JUMPS = (-93_600_000, -3_600_000, -60_000, -1, 1, 60_000, 3_600_000, 93_600_000)
OFFSETS = (0, 0, 7_000, -7_000, 3_600_000, -3_600_000, 90_000_000)
DIE_AT = (1, 9, 10, 40, 80, -1, -1, -1, -1, -2, -30, 10_000)
FAULTS = ("die before the append", "die during the append", "die after the flush",
          "append fails", "short write", "flush fails", "cache transaction fails")
REST = "0000000000000000.sync-rest.log"     # see World._deliver_all
# The user actions of section 6 (the timer), left out of runs without it.
TIMER_OPS = ("timer_start", "tick_timed", "delete_timed", "start_timed", "timer_stop",
             "still", "stop_now", "save")

# Store-only runs (run kind "store", docs/PLAN.md H15): raw edits of these
# items and fields, with values allowed and not allowed (1.6), so that the
# merge, the stamps and every fault of section 1 are exercised without
# the actions of sections 3-8.
STORE_KEYS = tuple((t, f) for t in ("t0000000000000001", "t0000000000000002")
                   for f in ("title", "len", "prio", "icon", "done", "kept", "deleted")) + (
    ("s0000000000000001", "title"), ("s0000000000000001", "pos"),
    ("s0000000000000001", "done"), ("settings", "budget"))
STORE_VALUES = ("a", "write the report", "", 0, 15, 30, 1440, 2000, -1, None, True, False,
                [480, 480, 480, 480, 480, 480, 480], {"b": 1, "a": [2]}, "üben")


def install_id(n):
    return "%016x" % (0xa1 + n)


class Device:
    def __init__(self, index, wanted_id, offset):
        self.index = index
        self.id = wanted_id
        self.offset = offset
        self.clock = FakeClock(BASE + offset)
        self.rng = FakeRandom(1000 + index)
        self.rng.force(bytes.fromhex(wanted_id))    # the install id (1.2)
        self.private = FakePrivateStorage()
        self.disk = FakeDisk()
        for path in PATHS[1:]:
            self.disk.create(path)
        self.app = None                 # the running process, or None
        self.session = 0                # counts the processes started
        self.stash = []                 # logs that vanished: (name, bytes)

    def now(self):
        t = self.clock.now()
        return t if 0 <= t < 2 ** 53 else 0

    def today(self):
        date = items.FIRST_DAY.fromordinal(
            min(max(items.FIRST_DAY.toordinal() + self.clock.local_day(),
                    items.FIRST_DAY.toordinal()), items.LAST_DAY.toordinal()))
        return items.to_day(date)

    def path(self):
        stored = self.private.get("folder")
        return None if stored is None else stored.decode("utf-8")

    def folder(self):
        """The folder in use, or None before the first start."""
        return self.disk.folders.get(self.path())

    def own_name(self):
        return self.id + ".log"

    def own(self):
        """The bytes of the own log; none when it is not in the folder."""
        folder = self.folder()
        return b"" if folder is None else bytes(folder.files.get(self.own_name(), b""))

    def logs(self):
        folder = self.folder()
        return [] if folder is None else sorted(n for n in folder.files if is_log(n))


class World:
    def __init__(self, host, kind, rng, devices=None):
        """`kind` is a run kind of run.py; `rng` decides the number of
        devices (unless `devices` gives it) and the clock offsets."""
        self.host = host
        self.kind = kind
        count = rng.choice((2, 3, 3))
        if devices is not None:
            count = devices
        ids = [install_id(n) for n in range(count)]
        if kind.shared:
            ids[1] = ids[0]                         # two devices, one install id
        offsets = [rng.choice(OFFSETS) if kind.skew else 0 for _ in ids]
        if kind.shared:
            offsets[1] = offsets[0]                 # a clone: the same clock too
        self.devices = [Device(n, i, off) for n, (i, off) in enumerate(zip(ids, offsets))]
        self.t = BASE                               # true time
        first = items.to_date(self.devices[0].today())
        self.days = [items.to_day(first.fromordinal(first.toordinal() + k))
                     for k in (-1, 0, 1, 2)]
        self.trace = []
        self.steps = 0                              # ops carried out
        self.last_user = None                       # the last ("user", n, uop) chosen
        self.checks = Checker(self)
        for d in self.devices:
            self._start(d)

    # ---- names -------------------------------------------------------------

    def twin(self, d):
        return any(e.id == d.id for e in self.devices if e is not d)

    def name_at(self, source, dest):
        """The name the sync tool gives `source`'s own log in the folder
        of `dest`: a conflict copy when the plain name is taken."""
        first = next(e for e in self.devices if e.id == source.id)
        if dest.id == source.id or first is not source:
            return "%s.sync-conflict-%d.log" % (source.id, source.index)
        return source.own_name()

    # ---- app calls -----------------------------------------------------------

    def _call(self, d, act, fn):
        """One call on device d's app, with the checks around it."""
        pre = self.checks.before(d, act)
        died = False
        try:
            fn(d.app)
        except Died:
            died = True
        self.checks.called(d, pre)
        self._disarm(d)
        if died or d.app.exit is not None:
            ended = "died" if died else d.app.exit
            if d.app.exit != ALREADY_RUNNING:
                d.private.release_lock()
            d.app = None
        else:
            ended = None
        note = self.checks.after(d, pre, act, died, ended)
        if ended == RESTART:                        # 3.10 step 3
            note += "; " + self._start(d)
        return (ended + "; " if ended else "") + note

    def _start(self, d):
        if d.app is not None:
            return "runs already"
        act = ("start",)
        pre = self.checks.before(d, act)
        d.session += 1
        app = self.host.start(d.clock, d.rng, d.private, d.disk)
        if app.exit is not None:
            ended = app.exit
            d.private.release_lock()
        else:
            ended = None
            d.app = app
        note = self.checks.after(d, pre, act, False, ended)
        return "start: " + (ended + "; " if ended else "") + note

    def _close(self, d):
        if d.app is None:
            return "not running"
        d.app = None
        d.private.release_lock()
        self.checks.closed(d)
        return "closed"

    def _disarm(self, d):
        """One-shot faults that were not used up are taken back."""
        for folder in d.disk.folders.values():
            folder.fail_append = folder.fail_flush = 0
            folder.tear_append = folder.die_in_append = None
            folder.die_after_flush = False

    # ---- ops -----------------------------------------------------------------

    def apply(self, op):
        """Carry out one op, run the checks, and return a line for the
        trace.  Raises checks.Failure."""
        name = op[0]
        note = getattr(self, "_op_" + name)(*op[1:])
        self.checks.passive()
        return note

    def step(self, op):
        self.steps += 1
        number = self.steps
        try:
            note = self.apply(op)
        except Failure as failure:
            self.trace.append("%4d  %s  -> FAILED" % (number, self.describe(op)))
            failure.step = number
            raise
        self.trace.append("%4d  %s  -> %s" % (number, self.describe(op), note))

    def describe(self, op):
        return " ".join(str(x) for x in op)

    def _dev(self, n):
        return self.devices[n % len(self.devices)]

    def _task(self, d, pick):
        tasks = view.task_ids(self.checks.books[d.index].fold)
        return tasks[pick % len(tasks)] if tasks else None

    def _step_id(self, d, pick):
        steps = view.step_ids(self.checks.books[d.index].fold)
        return steps[pick % len(steps)] if steps else None

    def _file(self, d, pick, own=False):
        if own:
            folder = d.folder()
            return d.own_name() if folder is not None and d.own_name() in folder.files else None
        names = d.logs()
        return names[pick % len(names)] if names else None

    # -- user actions

    def _user(self, d, uop):
        """Resolve a user op to (act, function of the app), or None."""
        name, args = uop[0], uop[1:]
        books = self.checks.books[d.index]
        if name == "edit":
            # A raw edit (store-only runs): (field pick, unused, value pick)
            # per write; a second write of the same field is left out.
            writes, seen = [], set()
            for i, _, v in args[0]:
                key = STORE_KEYS[i % len(STORE_KEYS)]
                if key not in seen:
                    seen.add(key)
                    writes.append(key + (STORE_VALUES[v % len(STORE_VALUES)],))
            return ("edit", tuple(writes)), lambda a: a.edit(writes)
        if name == "create":
            title, where = TITLES[args[0] % len(TITLES)], args[1]
            if where is None:
                return ("create", title), lambda a: a.create_task(title)
            day, part = self.days[where[0] % 4], where[1] % 4
            return ("create", title, day, part), lambda a: a.create_task(title, day, part)
        if name == "budget":
            # Of a weekday the run's days fall on, so that days go over.
            index = items.to_date(self.days[args[0] % 4]).weekday()
            minutes = BUDGETS[args[1] % len(BUDGETS)]
            return ("budget", index, minutes), lambda a: a.change_budget(index, minutes)
        if name == "timer_stop":
            return ("stop_timer",), lambda a: a.stop_timer()
        if name in ("still", "stop_now", "save") and d.app.unavailable():
            return None                 # 1.10: the question of 6.5 is not shown
        if name == "still":
            return ("still_working",), lambda a: a.still_working()
        if name == "stop_now":
            return ("stop_now",), lambda a: a.stop_now()
        if name == "save":
            run = view.own_run(books.fold, d.id)
            gone = 0 if run is None else view.elapsed(run, d.now())
            m = {"none": None, "over": gone + 1}.get(args[0])
            if isinstance(args[0], int):
                m = gone * (args[0] % 5) // 4
            return ("save_minutes", m), lambda a: a.save_minutes(m)
        if name.startswith("step_") and name != "step_create":
            step = self._step_id(d, args[0])
            if step is None:
                return None
            if name == "step_rename":
                title = TITLES[args[1] % len(TITLES)]
                return ("rename_step", step, title), lambda a: a.rename_step(step, title)
            if name == "step_move":
                # 3.8: dropped before another step of the same task (or
                # one of another task, or itself, which does nothing), or,
                # for 3, at the end.
                fold = self.checks.books[d.index].fold
                task = view.eff(fold, step, "task")
                same = [s for s in view.step_ids(fold) if view.eff(fold, s, "task") == task]
                before = None if args[1] % 4 == 3 else \
                    (same + [self._step_id(d, args[1])])[args[1] % (len(same) + 1)]
                return ("move_step", step, before), lambda a: a.move_step(step, before)
            call = {"step_tick": "tick_step", "step_untick": "untick_step",
                    "step_delete": "delete_step"}[name]
            return (call, step), lambda a: getattr(a, call)(step)
        if name.endswith("_timed"):
            # A task some device is timing, if there is one (6.3 rules 1-3).
            timed = sorted(b.timer["task"] for b in self.checks.books if b.timer)
            if not timed:
                return None
            task = timed[args[0] % len(timed)]
            call = {"tick_timed": "tick", "delete_timed": "delete",
                    "start_timed": "start_timer"}[name]
            return (call, task), lambda a: getattr(a, call)(task)
        if name == "undo" and args[2]:
            # An undo that is on offer, if there is one; for args[2] == 2
            # one whose change another write has replaced since.
            keys = sorted(self.checks.offered_keys(d, stale=args[2] == 2))
            if not keys:
                return None
            task, field = keys[args[0] % len(keys)]
            return ("undo", task, field), lambda a: a.undo(task, field)
        if name == "move" and args[2]:
            # A task the panel of some day offers, if there is one.
            found = [(day, task) for day in self.days
                     for task in sorted(view.offers(books.fold, day, d.today(), d.id))]
            if not found:
                return None
            day, task = found[args[0] % len(found)]
            return ("move", task, day), lambda a: a.move(task, day)
        task = self._task(d, args[0])
        if task is None:
            return None
        if name == "title":
            title = TITLES[args[1] % len(TITLES)]
            return ("set_title", task, title), lambda a: a.set_title(task, title)
        if name == "icon":
            icon = items.ICONS[args[1] % len(items.ICONS)]
            return ("set_icon", task, icon), lambda a: a.set_icon(task, icon)
        if name == "prio":
            prio = args[1] % 4
            return ("set_priority", task, prio), lambda a: a.set_priority(task, prio)
        if name == "length":
            minutes = LENGTHS[args[1] % len(LENGTHS)]
            return ("set_length", task, minutes), lambda a: a.set_length(task, minutes)
        if name == "day":
            day, part = self.days[args[1] % 4], args[2] % 4
            return ("put_on_day", task, day, part), lambda a: a.put_on_day(task, day, part)
        if name == "start_time":
            start = args[1]
            return ("set_start", task, start), lambda a: a.set_start(task, start)
        if name == "step_create":
            title = TITLES[args[1] % len(TITLES)]
            return ("create_step", task, title), lambda a: a.create_step(task, title)
        if name == "move":
            day = self.days[args[1] % 4]
            return ("move", task, day), lambda a: a.move(task, day)
        if name == "undo":
            field = view.UNDO_FIELDS[args[1] % 3]
            return ("undo", task, field), lambda a: a.undo(task, field)
        call = {"tick": "tick", "untick": "untick", "delete": "delete",
                "todo": "put_on_todo", "timer_start": "start_timer"}[name]
        return (call, task), lambda a: getattr(a, call)(task)

    def _op_user(self, n, uop):
        d = self._dev(n)
        if d.app is None:
            return "not running"
        found = self._user(d, uop)
        if found is None:
            return "nothing to act on"
        act, fn = found
        return "%r: %s" % (act, self._call(d, ("user",) + act, fn))

    def _op_faulty(self, n, fault, k, uop):
        """A user action during which something fails (1.12)."""
        d = self._dev(n)
        if d.app is None or d.folder() is None:
            return "not running"
        found = self._user(d, uop)
        if found is None:
            return "nothing to act on"
        folder = d.folder()
        if fault == "die before the append":
            folder.die_in_append = 0
        elif fault == "die during the append":
            folder.die_in_append = DIE_AT[k % len(DIE_AT)]
        elif fault == "die after the flush":
            folder.die_after_flush = True
        elif fault == "append fails":
            folder.fail_append = 1
        elif fault == "short write":
            folder.tear_append = abs(DIE_AT[k % len(DIE_AT)])
        elif fault == "flush fails":
            folder.fail_flush = 1
        elif fault == "cache transaction fails":
            d.private.fail_cache, d.private.fail_cache_after = 1, 0
        else:
            raise ValueError(fault)
        act, fn = found
        return "%r: %s" % (act, self._call(d, ("user",) + act, fn))

    # -- the shell

    def _op_pass(self, n):
        d = self._dev(n)
        if d.app is None:
            return "not running"
        return self._call(d, ("pass",), lambda a: a.read_pass())

    def _op_thirty(self, n):
        d = self._dev(n)
        if d.app is None:
            return "not running"
        return self._call(d, ("thirty",), lambda a: a.thirty_seconds())

    def _op_close(self, n):
        return self._close(self._dev(n))

    def _op_start(self, n):
        return self._start(self._dev(n))

    def _op_restart(self, n):
        d = self._dev(n)
        return self._close(d) + "; " + self._start(d)

    def _op_second(self, n):
        """A second process of the install (1.13)."""
        d = self._dev(n)
        if d.app is None:
            return "not running"
        own, token = d.own(), self.host.cache_token(d.private)
        other = self.host.start(d.clock, d.rng, d.private, d.disk)
        if other.exit != ALREADY_RUNNING:
            raise Failure("1.13", "a second process of device %d did not exit: %r"
                          % (d.index, other.exit))
        if own != d.own() or token is not self.host.cache_token(d.private):
            raise Failure("1.13", "a second process of device %d changed the log "
                          "or the cache" % d.index)
        return "exited"

    def _op_folder(self, n, path, rough, pick):
        """3.10.  A gentle change heals the folder first, so that no log
        is left out; a rough one makes a log unreadable first."""
        d = self._dev(n)
        folder = d.folder()
        if d.app is None or folder is None:
            return "not running"
        if rough:
            name = self._file(d, pick)
            if name is not None:
                folder.unreadable.add(name)
        else:
            folder.available = True
            folder.unreadable.clear()
            folder.unopenable.clear()
        if not folder.available or folder.unreadable or folder.unopenable:
            self.checks.destroyed = True
        target = PATHS[path % len(PATHS)]
        return self._call(d, ("folder", target), lambda a: a.change_folder(target))

    # -- time

    def _set_clocks(self):
        for d in self.devices:
            d.clock.jump_to(self.t + d.offset)

    def _op_advance(self, ms):
        self.t += ms
        self._set_clocks()
        self._time_passed(self.devices)
        return "true time +%d ms" % ms

    def _op_jump(self, n, delta):
        d = self._dev(n)
        d.offset += delta
        self._set_clocks()
        self._time_passed([d])
        return "the clock of device %d is now %+d ms off" % (d.index, d.offset)

    def _op_zone(self, n, offset_min):
        """The device's time zone changes, or daylight saving time starts
        or ends: its local date can change with no change of its clock."""
        d = self._dev(n)
        d.clock.utc_offset_min = offset_min
        self._time_passed([d])
        return "device %d is now at UTC%+d min" % (d.index, offset_min)

    def _time_passed(self, devices):
        for d in devices:
            if d.app is not None and d.app.exit is None:
                self._call(d, ("time",), lambda a: a.time_passed())
        self.checks.time_passed()

    # -- the sync tool

    def _op_sync(self, s, n, pick, cut, conflict):
        source, dest = self._dev(s), self._dev(n)
        if source is dest or dest.folder() is None:
            return "nothing to sync"
        names = source.logs()
        if not names:
            return "nothing to sync"
        # Mostly the source's own log; sometimes a copy it holds.
        name = source.own_name() if pick % 4 and source.own_name() in names \
            else names[pick % len(names)]
        data = bytes(source.folder().files[name])
        if cut % 3 == 0:                            # any prefix, also half a line
            data = data[:len(data) * (cut % 16) // 15]
        if name == source.own_name():
            to_name = self.name_at(source, dest)
        else:
            to_name = name
        if to_name.startswith(dest.id) and ".sync-conflict-" not in to_name \
                and ".from-" not in to_name:
            # The destination's own log is never overwritten by the sync
            # tool here (that is the rough fault "replace").
            to_name = "%s.sync-conflict-%d.log" % (dest.id, 7)
        if conflict % 5 == 0:
            to_name = "%s.sync-conflict-%d.log" % (to_name[:16], 8 + conflict % 2)
        dest.folder().deliver(to_name, data)
        return "%d bytes of %s from device %d to device %d as %s" % (
            len(data), name, source.index, dest.index, to_name)

    def _op_settle(self, n):
        """The sync tool brings device n every other device's whole own
        log, and the app reads."""
        d = self._dev(n)
        if d.app is None:
            return "not running"
        for source in self.devices:
            if source is not d and source.folder() is not None:
                d.folder().deliver(self.name_at(source, d), source.own())
        return self._call(d, ("pass",), lambda a: a.read_pass())

    # -- faults that destroy no line

    def _op_cache_delete(self, n):
        """1.9: "The cache is found missing only when the app starts (a
        cache deleted while the app runs is noticed at the next start)".
        So the fault matters only across a restart: a running app is
        closed, the cache deleted, and the app started again.  (What a
        running app does meanwhile is compared in layer 3, the `delete_cache`
        step.)"""
        d = self._dev(n)
        if d.app is None:
            d.private.delete_cache()
            return "cache deleted"
        closed = self._close(d)
        d.private.delete_cache()
        return "%s; cache deleted; %s" % (closed, self._start(d))

    def _op_cache_unreadable(self, n):
        d = self._dev(n)
        if d.private.cache is not None:
            d.private.cache_unreadable = True
        return "cache unreadable at the next start"

    def _op_cache_fail(self, n, count, after):
        d = self._dev(n)
        d.private.fail_cache, d.private.fail_cache_after = count, after
        return "the next %d cache transaction(s) fail, after %d more" % (count, after)

    def _op_away(self, n):
        folder = self._dev(n).folder()
        if folder is None:
            return "no folder"
        folder.available = not folder.available
        return "folder available: %s" % folder.available

    def _op_read_only(self, n):
        folder = self._dev(n).folder()
        if folder is None:
            return "no folder"
        folder.read_only = not folder.read_only
        return "folder read-only: %s" % folder.read_only

    def _toggle(self, d, group, pick, own):
        folder = d.folder()
        name = None if folder is None else self._file(d, pick, own)
        if name is None:
            return "no such log"
        names = getattr(folder, group)
        if name in names:
            names.discard(name)
            return "%s can be read again" % name
        names.add(name)
        return "%s: %s" % (group, name)

    def _op_unreadable(self, n, pick, own):
        return self._toggle(self._dev(n), "unreadable", pick, own)

    def _op_unopenable(self, n, pick, own):
        return self._toggle(self._dev(n), "unopenable", pick, own)

    def _heal(self, d):
        for folder in d.disk.folders.values():
            folder.available, folder.read_only = True, False
            folder.unreadable.clear()
            folder.unopenable.clear()
        d.private.fail_cache = d.private.fail_cache_after = 0

    def _op_heal(self, n):
        self._heal(self._dev(n))
        return "healed"

    def _op_vanish(self, n, pick, own):
        """A log vanishes from the folder; "comeback" brings it back."""
        d = self._dev(n)
        name = self._file(d, pick, own)
        if name is None:
            return "no such log"
        folder = d.folder()
        d.stash.append((name, bytes(folder.files[name])))
        folder.remove(name)
        folder.unreadable.discard(name)
        folder.unopenable.discard(name)
        return "%s vanished" % name

    def _come_back(self, d):
        folder = d.folder()
        notes = []
        while d.stash:
            name, data = d.stash.pop(0)
            there = folder.files.get(name)
            if there is None or data.startswith(bytes(there)):
                folder.deliver(name, data)
            elif not bytes(there).startswith(data):
                # A log of that name was made meanwhile: the sync tool
                # keeps both.
                k = 0
                while "%s.sync-conflict-back%d.log" % (name[:16], k) in folder.files:
                    k += 1
                name = "%s.sync-conflict-back%d.log" % (name[:16], k)
                folder.deliver(name, data)
            notes.append(name)
        return "back: " + ", ".join(notes) if notes else "nothing to bring back"

    def _op_comeback(self, n):
        d = self._dev(n)
        return self._come_back(d) if d.folder() is not None else "no folder"

    # -- faults that destroy lines (rough runs)

    def _op_damage(self, n, pick, where, byte):
        d = self._dev(n)
        name = self._file(d, pick)
        if name is None or not d.folder().files[name]:
            return "nothing to damage"
        data = d.folder().files[name]
        offset = where % len(data)
        if data[offset] == byte % 256:
            byte += 1
        d.folder().damage(name, offset, byte % 256)
        self.checks.destroyed = True
        return "byte %d of %s is now %d" % (offset, name, byte % 256)

    def _op_power(self, n):
        """The power goes off and comes back: the app ends at once, every
        byte it appended and did not flush is lost, and it starts again.
        Not while bytes of an append or flush the app was told had failed
        are unflushed: those may hold a line it has since read (1.12 step 5
        leaves the line in the log), and losing it would destroy a line."""
        # covers: 1.8, 1.12
        d = self._dev(n)
        if d.app is None:
            return "not running"
        for path, folder in d.disk.folders.items():
            # Between calls an app has flushed all it appended (1.8, 1.12
            # step 5), but for an append or flush it was told had failed.
            for name, data in folder.not_flushed().items():
                raise Failure("1.12", "device %d appended %r to %s in %s and did not "
                              "flush it (1.8, 1.12 step 5)" % (d.index, data[:40], name, path))
        if any(folder.unflushed for folder in d.disk.folders.values()):
            return "the power stays on (a failed write is not flushed)"
        d.app = None
        d.private.release_lock()
        self.checks.closed(d)
        for folder in d.disk.folders.values():
            folder.power_cut()
        return "power cut; " + self._start(d)

    def _op_shrink(self, n, pick, own, cut):
        d = self._dev(n)
        name = self._file(d, pick, own)
        if name is None:
            return "no such log"
        data = bytes(d.folder().files[name])
        d.folder().deliver(name, data[:len(data) * (cut % 8) // 8])
        self.checks.destroyed = True
        return "%s shrank from %d to %d bytes" % (name, len(data),
                                                  len(d.folder().files[name]))

    def _op_replace(self, n, pick, own, s):
        d, source = self._dev(n), self._dev(s)
        name = self._file(d, pick, own)
        if name is None:
            return "no such log"
        data = source.own()
        if source is d:
            # A different log of the same name: the lines in another order.
            lines = data.split(b"\n")[:-1]
            data = b"".join(raw + b"\n" for raw in reversed(lines))
        d.folder().deliver(name, data)
        self.checks.destroyed = True
        return "%s replaced by %d other bytes" % (name, len(data))

    # ---- choosing the next op ------------------------------------------------

    def _user_op(self, rng):
        if self.kind.store:
            return ("edit", tuple((rng.randrange(1000), rng.randrange(1000), rng.randrange(1000))
                                  for _ in range(rng.choice((1, 1, 1, 2, 3)))))
        r = rng.random
        pick = rng.randrange(1000)
        rows = (
            (8, "create", lambda: ("create", rng.randrange(7),
                                   None if r() < 0.3
                                   else (rng.randrange(4), rng.randrange(4)))),
            (1, "title", lambda: ("title", pick, rng.randrange(7))),
            (1, "icon", lambda: ("icon", pick, rng.randrange(12))),
            (1, "prio", lambda: ("prio", pick, rng.randrange(4))),
            (10, "length", lambda: ("length", pick, rng.randrange(9))),
            (4, "tick", lambda: ("tick", pick)),
            (2, "untick", lambda: ("untick", pick)),
            (2, "delete", lambda: ("delete", pick)),
            (2, "todo", lambda: ("todo", pick)),
            (8, "day", lambda: ("day", pick, rng.choice((0, 1, 1, 2, 2, 3)),
                                rng.randrange(4))),
            (2, "start_time", lambda: ("start_time", pick,
                                       rng.choice((None, 0, 540, 719, 720, 1300)))),
            (7, "budget", lambda: ("budget", rng.randrange(4), rng.randrange(7))),
            (2, "step_create", lambda: ("step_create", pick, rng.randrange(7))),
            (1, "step_rename", lambda: ("step_rename", pick, rng.randrange(7))),
            (1, "step_tick", lambda: ("step_tick", pick)),
            (1, "step_untick", lambda: ("step_untick", pick)),
            (1, "step_delete", lambda: ("step_delete", pick)),
            (1, "step_move", lambda: ("step_move", pick, rng.randrange(4))),
            (7, "move", lambda: ("move", pick, rng.randrange(4), r() < 0.8)),
            (8, "timer_start", lambda: ("timer_start", pick)),
            (3, "tick_timed", lambda: ("tick_timed", pick)),
            (1, "delete_timed", lambda: ("delete_timed", pick)),
            (3, "start_timed", lambda: ("start_timed", pick)),
            (3, "timer_stop", lambda: ("timer_stop",)),
            (2, "still", lambda: ("still",)),
            (1, "stop_now", lambda: ("stop_now",)),
            (3, "save", lambda: ("save", rng.choice((0, 1, 2, 3, 4, 4, "over", "none")))),
            (7, "undo", lambda: ("undo", pick, rng.randrange(3),
                                 rng.choice((0, 1, 1, 1, 2, 2)))),
        )
        # The runs without the timer (run kinds store and m4) leave its
        # actions out; the other kinds draw from the whole table.
        table = [(weight, make) for weight, name, make in rows
                 if self.kind.timers or name not in TIMER_OPS]
        return _weighted(rng, table)()

    def next_op(self, rng):
        """The next op of a run, chosen with the one generator."""
        op = self._next_op(rng)
        self.last_user = op if op[0] == "user" else None
        return op

    def _next_op(self, rng):
        kind = self.kind
        if kind.shared and self.last_user is not None and rng.random() < 0.3:
            # The other device with the same install id sets the same
            # thing to another value, with the same stamp if no clock
            # moved (1.5: equal stamps, the value bytes decide).
            _, n, uop = self.last_user
            if n < 2 and uop[0] in ("budget", "length", "prio"):
                return ("user", 1 - n, uop[:-1] + (uop[-1] + 1,))
            if n < 2 and uop[0] == "edit":
                return ("user", 1 - n, ("edit", tuple((i, f, v + 1) for i, f, v in uop[1])))
        n = rng.randrange(len(self.devices))
        d = self.devices[n]
        pick = rng.randrange(1000)
        if d.app is None and rng.random() < 0.6:
            return ("start", n)
        fold = self.checks.books[n].fold
        if kind.store:
            pass                        # no tasks to make, nothing offered, no timers
        elif len(view.task_ids(fold)) < 2 and rng.random() < 0.5:
            return ("user", n, ("create", rng.randrange(4), (rng.randrange(1, 3), 0)))
        elif d.app is not None:
            # Days that are over and their offers are rare by chance alone.
            x = rng.random()
            offered = any(view.offers(fold, day, d.today(), d.id) for day in self.days)
            if offered and x < 0.12:
                return ("user", n, ("move", pick, 0, True))
            if not offered and x < 0.08:
                return ("user", n, ("budget", rng.randrange(1, 4), 0))
            if kind.jumps and x > 0.6 and self.checks.books[n].timer is None and any(
                    end > d.now() for _, end, _ in self.checks.books[n].segs):
                # The clock went back behind the end of a segment (6.1).
                return ("user", n, ("timer_start", pick))
            if 0.5 < x < 0.58 and self.checks.offered_keys(d, stale=True):
                return ("user", n, ("undo", pick, 0, 2))
            if kind.timers and x > 0.8 and self.checks.question(d):
                return ("user", n, rng.choice((
                    ("still",), ("stop_now",), ("save", rng.randrange(5)), ("save", "over"))))
        table = [
            (46, lambda: ("user", n, self._user_op(rng))),
            (8, lambda: ("pass", n)),
            (5, lambda: ("thirty", n)),
            (14, lambda: ("sync", rng.randrange(len(self.devices)), n, pick,
                          rng.randrange(48), rng.randrange(20))),
            (5, lambda: ("settle", n)),
            (7, lambda: ("advance", rng.choice(ADVANCES))),
            (1.0, lambda: ("close", n)),
            (1.0, lambda: ("restart", n)),
            (0.3, lambda: ("second", n)),
            (0.7, lambda: ("folder", n, rng.randrange(3), False, 0)),
            (4 * kind.faults, lambda: ("faulty", n, rng.choice(FAULTS), rng.randrange(12),
                                       self._user_op(rng))),
            (0.6 * kind.faults, lambda: ("cache_delete", n)),
            (0.3 * kind.faults, lambda: ("cache_unreadable", n)),
            (0.6 * kind.faults, lambda: ("cache_fail", n, rng.choice((1, 1, 1, 2)),
                                         rng.randrange(6))),
            (0.4 * kind.faults, lambda: ("away", n)),
            (0.3 * kind.faults, lambda: ("read_only", n)),
            (0.5 * kind.faults, lambda: ("unreadable", n, pick, rng.random() < 0.4)),
            (0.2 * kind.faults, lambda: ("unopenable", n, pick, rng.random() < 0.4)),
            (3.0 * kind.faults, lambda: ("heal", n)),
            (0.5 * kind.faults, lambda: ("vanish", n, pick, rng.random() < 0.4)),
            (1.0 * kind.faults, lambda: ("comeback", n)),
        ]
        if kind.jumps:
            table.append((5, lambda: ("jump", n, rng.choice(JUMPS))))
        if kind.zones:
            # A local date change without a clock jump (9.1, 7.4).
            table.append((1.5, lambda: ("zone", n, rng.choice(ZONES))))
        if kind.rough:
            table += [
                (1.5, lambda: ("damage", n, pick, rng.randrange(100_000), rng.randrange(256))),
                (0.8, lambda: ("shrink", n, pick, rng.random() < 0.5, rng.randrange(8))),
                (0.8, lambda: ("replace", n, pick, rng.random() < 0.5,
                               rng.randrange(len(self.devices)))),
                (0.4, lambda: ("folder", n, rng.randrange(3), True, pick)),
            ]
        table.append((0.4 * kind.faults, lambda: ("power", n)))
        return _weighted(rng, table)()

    # ---- the end of a run ------------------------------------------------------

    def _deliver_all(self):
        """The sync tool delivers everything: each device's own log to
        every other device, and what is in no own log any more (SPEC.md
        section 1, first [assumed]) in one more log."""
        for dest in self.devices:
            folder = dest.folder()
            for source in self.devices:
                if source is not dest:
                    folder.deliver(self.name_at(source, dest), source.own())
            there = set()
            for name in dest.logs():
                there.update(bytes(folder.files[name]).split(b"\n")[:-1])
            rest = [raw for raw in self.checks.archive if raw not in there]
            if rest:
                old = bytes(folder.files.get(REST, b""))
                folder.deliver(REST, old + b"".join(raw + b"\n" for raw in rest))

    def finish(self):
        """Edits have stopped.  Heal every fault, let every install read
        every line, and assert S4 and T6 where SPEC.md claims them."""
        for d in self.devices:
            self._heal(d)
        self.trace.append("      -- the end: everything is healed and delivered --")
        for round_number in range(12):
            written = len(self.checks.archive)
            for d in self.devices:
                if d.folder() is not None:
                    self._come_back(d)
            for d in self.devices:
                tries = 0
                while d.app is None:
                    self.step(("start", d.index))
                    tries += 1
                    if tries > 3:
                        raise Failure("1.9", "device %d does not start with "
                                      "nothing failing" % d.index)
            if not self.checks.destroyed:
                self._deliver_all()
            for d in self.devices:
                self.step(("thirty", d.index))
            quiet = (len(self.checks.archive) == written
                     and all(d.app is not None for d in self.devices))
            if quiet and round_number >= 1:
                break
        else:
            raise Failure("S4", "the installs still write lines after 12 rounds "
                          "in which everything was delivered")
        self.checks.at_the_end()


def _weighted(rng, table):
    total = sum(weight for weight, _ in table)
    x = rng.random() * total
    for weight, make in table:
        x -= weight
        if x < 0:
            return make
    return table[-1][1]
