"""The storage scenarios of harness/ctests/scenario.h (docs/PLAN.md H11).

Each scenario is a script of operations on one device: the Python fakes
of harness/fakes/interfaces.py and reference/storage.py App.  Every
operation is done on the reference and written as a row; after each
operation of the app the rows "x ..." say what the device and the app
then hold.  harness/ctests/scenario.h replays the rows on the C fakes and
an implementation, and checks the same.

A scenario's name is "area/what"; the area is the check file that runs
it (readpass, edits, store, folderchange).  A new scenario goes at the end
of its area's list (TEST-11).
"""

from harness.fakes.interfaces import (
    Died, FakeClock, FakeDisk, FakeFolder, FakePrivateStorage, FakeRandom)
from harness.reference import storage
from harness.reference.line import crc32, value_text, write_line

ROOT = "/private/logs"
OTHER = "00000000000000bb"
THIRD = "00000000000000cc"
TASK = "t0000000000000001"
TASK2 = "t0000000000000002"
LIMIT = 2 ** 53 - 1

EXIT_WORD = {None: "none", storage.ALREADY_RUNNING: "already_running",
             storage.NO_LOCAL_DATA: "no_local_data", storage.RESTART: "restart"}
RESULT_WORD = {None: "none", storage.RESTART: "restart", storage.CANNOT_USE: "cannot_use"}


def hx(b):
    return b.hex() if b else "-"


def line(l, c, d, field="title", value="Write", item=TASK):
    """A valid line with one write."""
    return write_line(l, c, d, [(item, field, value)])


class _Recording(FakeRandom):
    """FakeRandom that notes every draw, so the C fakes can be given them."""

    def __init__(self, seed):
        super().__init__(seed)
        self.draws = []

    def bytes(self, n):
        data = super().bytes(n)
        self.draws.append(data)
        return data


class _Counting(FakePrivateStorage):
    """FakePrivateStorage that counts cache transactions begun."""

    def __init__(self):
        super().__init__()
        self.transactions = 0

    def commit_cache(self):
        self.transactions += 1
        super().commit_cache()


class Device:
    """One scenario: one device, its rows."""

    def __init__(self, rows, name, seed=1):
        self.rows = rows
        self.clock = FakeClock()
        self.rng = _Recording(seed)
        self.private = _Counting()
        self.disk = FakeDisk()
        self.app = None
        self.holds_lock = False
        rows.append(("scenario", name))
        self.row("clock", self.clock.now_ms, self.clock.utc_offset_min)

    def row(self, *fields):
        self.rows.append(tuple(str(f) for f in fields))

    # ---- the device ------------------------------------------------------

    def set_clock(self, now_ms, offset=0):
        self.clock.now_ms, self.clock.utc_offset_min = now_ms, offset
        self.row("clock", now_ms, offset)

    def force_id(self, install_id):
        """The next install id drawn (no row: the draw is written at start)."""
        self.rng.force(bytes.fromhex(install_id))

    def put(self, key, value):
        self.private.put(key, value)
        self.row("put", key, hx(value))

    def lock(self, held):
        self.private.locked = held
        self.row("lock", int(held))

    def mkdir(self, path):
        self.disk.folders.setdefault(path, FakeFolder())
        self.row("mkdir", path)

    def fail_create(self, on):
        self.disk.fail_create = on
        self.row("fail_create", int(on))

    def deliver(self, name, data, path=ROOT):
        self.disk.folders[path].deliver(name, data)
        self.row("deliver", path, name, hx(data))

    def remove(self, name, path=ROOT):
        self.disk.folders[path].remove(name)
        self.row("remove", path, name)

    def damage(self, name, offset, byte, path=ROOT):
        self.disk.folders[path].damage(name, offset, byte)
        self.row("damage", path, name, offset, byte)

    def power_cut(self, path=ROOT):
        self.disk.folders[path].power_cut()
        self.row("power_cut", path)

    def fault(self, kind, *args, path=ROOT):
        f = self.disk.folders[path]
        if kind in ("available", "read_only"):
            setattr(f, kind, bool(args[0]))
        elif kind in ("fail_append", "fail_flush", "tear_append", "die_in_append"):
            setattr(f, kind, args[0])
        elif kind == "die_after_flush":
            f.die_after_flush = True
        elif kind in ("unreadable", "unopenable"):
            names = f.unreadable if kind == "unreadable" else f.unopenable
            (names.add if args[1] else names.discard)(args[0])
            args = (args[0], int(args[1]))
        elif kind == "unreadable_from":
            if args[1] < 0:
                f.unreadable_from.pop(args[0], None)
            else:
                f.unreadable_from[args[0]] = args[1]
        else:
            raise ValueError(kind)
        self.row("fault", path, kind, *args)

    def cache_junk(self):
        assert self.app is None
        self.private.cache_unreadable = True
        self.row("cache_junk")

    def cache_delete(self):
        """The cache goes while the app is closed.  (Not while it runs: on
        Windows an open file cannot be deleted, so the C fakes could not do
        what FakePrivateStorage does.)"""
        assert self.app is None
        self.private.cache = None
        self.private.cache_unreadable = False
        self.row("cache_delete")

    # ---- the app -----------------------------------------------------------

    def _run(self, call):
        """Run an operation of the app; the process is gone if it died."""
        before = self.private.transactions
        try:
            result = call()
            died = False
        except Died:
            result, died = None, True
            self._end()
        return result, died, self.private.transactions - before

    def _end(self):
        """The process ends: the system releases its lock; the cache faults
        of wp_test_fail_cache belong to the process."""
        self.app = None
        if self.holds_lock:
            self.private.release_lock()
        self.holds_lock = False
        self.private.fail_cache = self.private.fail_cache_after = 0

    def start(self):
        if self.app is not None:
            self.stop()
        at = len(self.rows)
        self.rng.draws = []
        was_locked = self.private.locked

        def make():
            self.app = storage.App(self.clock, self.rng, self.private, self.disk)
            self.holds_lock = not was_locked and self.private.locked
        self.row("start")
        _, died, tx = self._run(make)
        for draw in reversed(self.rng.draws):
            self.rows.insert(at, ("force", hx(draw)))
        self.expect(died, tx)

    def stop(self):
        self._end()
        self.row("stop")

    def read_pass(self):
        self.row("read_pass")
        _, died, tx = self._run(lambda: self.app.read_pass())
        self.expect(died, tx)

    def thirty(self):
        self.row("thirty")
        _, died, tx = self._run(lambda: self.app.thirty_seconds_passed())
        self.expect(died, tx)

    def edit(self, now, writes):
        self.row("edit", now, len(writes))
        for item, field, value in writes:
            self.row("write", hx(item.encode()), hx(field.encode()), hx(value_text(value).encode()))
        result, died, tx = self._run(lambda: self.app.edit(now, writes))
        if not died:
            outcome, stamp, _ = result
            if outcome == "written":
                self.row("x", "outcome", outcome, stamp[0], stamp[1])
            else:
                self.row("x", "outcome", outcome)
        self.expect(died, tx)
        return result

    def change_folder(self, path):
        self.row("change_folder", path)
        result, died, tx = self._run(lambda: self.app.change_folder(path))
        if not died:
            self.row("x", "result", RESULT_WORD[result])
        self.expect(died, tx)

    def fail_cache(self, good, failing):
        """wp_test_fail_cache; before start, from the process's first
        transaction on."""
        self.private.fail_cache_after, self.private.fail_cache = good, failing
        self.row("fail_cache", good, failing)

    # ---- what holds --------------------------------------------------------

    def expect(self, died, tx):
        if died:
            self.row("x", "died")
        app = self.app
        if app is not None:
            self.row("x", "exit", EXIT_WORD[app.exit])
            if app.exit is None:
                self.row("x", "mode", int(app.unavailable))
                self.row("x", "damaged", app.store.damaged)
                self.row("x", "transactions", tx)
                cache = app.cache()
                self.row("x", "entries", len(cache))
                for (item, field), (e, w) in sorted(cache.items()):
                    self.row("x", "entry", hx(item.encode()), hx(field.encode()), e.l, e.c, e.d,
                             hx(w.value_bytes))
                self.row("x", "logs", len(app.store.logs))
                for name, (pos, head) in sorted(app.store.logs.items()):
                    self.row("x", "log", name, pos, head)
        for path in sorted(self.disk.folders):
            files = self.disk.folders[path].files
            self.row("x", "files", path, len(files))
            for name in sorted(files):
                self.row("x", "file", path, name, hx(bytes(files[name])))
        self.row("x", "privates", len(self.private.values))
        for key in sorted(self.private.values):
            self.row("x", "private", key, hx(self.private.values[key]))
        self.row("x", "locked", int(self.private.locked))

    def end(self):
        if self.app is not None:
            self.stop()
        self.rows.append(("end",))

    # ---- helpers -----------------------------------------------------------

    @property
    def id(self):
        return self.app.id

    def own(self):
        return self.app.id + ".log"


SCENARIOS = []


def scenario(f):
    SCENARIOS.append(f)
    return f


def first(rows, name, install_id="00000000000000aa"):
    """A device that has run once: its id, the default folder, an empty own log."""
    dev = Device(rows, name)
    dev.force_id(install_id)
    dev.start()
    return dev


# ---- readpass: WO-2.09 (1.7, 1.9, 1.10, S1) -----------------------------------

T = 1_800_000_000_000


@scenario
def readpass_valid_damaged_torn(rows):
    dev = first(rows, "readpass/valid damaged and torn lines")
    good1 = line(T, 0, OTHER, "title", "One")
    good2 = line(T + 1, 0, OTHER, "len", 30)
    bad = bytearray(line(T + 2, 0, OTHER, "title", "Two"))
    bad[3] ^= 1                                     # its CRC no longer matches
    dev.deliver(OTHER + ".log", good1 + bytes(bad) + b"not a line at all\n" + good2 + b"{\"torn")
    dev.read_pass()
    dev.deliver(OTHER + ".log", good1 + bytes(bad) + b"not a line at all\n" + good2
                + line(T + 3, 0, OTHER, "title", "Three"))
    dev.read_pass()
    dev.end()


@scenario
def readpass_partial_last_line(rows):
    dev = first(rows, "readpass/partial last line then complete")
    full = line(T, 5, OTHER, "title", "Half")
    dev.deliver(OTHER + ".log", full[:20])
    dev.read_pass()
    dev.deliver(OTHER + ".log", full[:-1])
    dev.read_pass()
    dev.deliver(OTHER + ".log", full)
    dev.read_pass()
    dev.end()


@scenario
def readpass_resume_after_growth(rows):
    dev = first(rows, "readpass/resume after growth")
    a = line(T, 0, OTHER, "title", "A")
    b = line(T + 10, 0, OTHER, "title", "B")
    c = line(T + 20, 0, OTHER, "len", 15)
    dev.deliver(OTHER + ".log", a)
    dev.read_pass()
    dev.deliver(OTHER + ".log", a + b)
    dev.read_pass()
    dev.deliver(OTHER + ".log", a + b + c)
    dev.read_pass()
    dev.end()


@scenario
def readpass_resume_test_fails(rows):
    dev = first(rows, "readpass/resume test fails: shrunk, replaced, first line changed")
    a = line(T, 0, OTHER, "title", "A")
    b = line(T + 10, 0, OTHER, "title", "B")
    dev.deliver(OTHER + ".log", a + b)
    dev.read_pass()
    dev.deliver(OTHER + ".log", a)                  # shrunk
    dev.read_pass()
    x = line(T + 30, 0, OTHER, "title", "X")
    dev.deliver(OTHER + ".log", x + b)              # replaced, longer than pos
    dev.read_pass()
    y = line(T + 40, 0, OTHER, "len", 45)
    dev.deliver(OTHER + ".log", line(T + 30, 0, OTHER, "title", "Y") + b + y)  # first line changed
    dev.read_pass()
    dev.end()


@scenario
def readpass_unreadable_logs(rows):
    dev = first(rows, "readpass/unreadable logs: another id skipped, an own-id log stops the pass")
    a = line(T, 0, OTHER, "title", "A")
    dev.deliver(OTHER + ".log", a)
    dev.deliver(THIRD + ".log", line(T + 1, 0, THIRD, "len", 20))
    dev.fault("unreadable", OTHER + ".log", 1)
    dev.read_pass()
    dev.fault("unreadable", OTHER + ".log", 0)
    dev.read_pass()
    copy = dev.id + ".from-1-0.log"
    dev.deliver(copy, line(T + 2, 0, dev.id, "title", "Own copy"))
    dev.fault("unreadable", copy, 1)
    dev.read_pass()
    dev.fault("unreadable", copy, 0)
    dev.read_pass()
    dev.fault("unreadable_from", THIRD + ".log", 10)
    dev.deliver(THIRD + ".log", line(T + 1, 0, THIRD, "len", 20) + line(T + 3, 0, THIRD, "len", 25))
    dev.read_pass()
    dev.end()


@scenario
def readpass_list_fails(rows):
    dev = first(rows, "readpass/list fails")
    dev.deliver(OTHER + ".log", line(T, 0, OTHER))
    dev.fault("available", 0)
    dev.read_pass()
    dev.thirty()
    dev.fault("available", 1)
    dev.thirty()
    dev.end()


@scenario
def readpass_counting(rows):
    dev = Device(rows, "readpass/damaged lines counted only into an empty cache")
    dev.force_id("00000000000000aa")
    dev.mkdir(ROOT)
    dev.deliver(OTHER + ".log", b"junk\n" + line(T, 0, OTHER) + b"more junk\n")
    dev.start()
    dev.deliver(OTHER + ".log", b"junk\n" + line(T, 0, OTHER) + b"more junk\nand more\n")
    dev.read_pass()
    dev.deliver(THIRD + ".log", b"x\n")
    dev.read_pass()
    dev.stop()
    dev.cache_delete()
    dev.start()
    dev.end()


def _transaction_fails(rows, n):
    dev = first(rows, "readpass/cache transaction %d of a pass fails" % n)
    a = line(T, 0, OTHER, "title", "A")
    b = b"damaged\n"
    c = line(T + 1, 0, OTHER, "len", 10)
    dev.deliver(OTHER + ".log", a + b + c)
    dev.deliver(THIRD + ".log", line(T + 2, 0, THIRD, "title", "C"))
    dev.fail_cache(n, 1)
    dev.read_pass()
    dev.read_pass()
    dev.end()


for _n in range(6):
    scenario(lambda rows, n=_n: _transaction_fails(rows, n))


EARLY = "0000000000000011"


@scenario
def readpass_order_own_id_first(rows):
    dev = first(rows, "readpass/order: own log, own-id logs by name, then the rest by name")
    own = line(T, 0, dev.id, "title", "Own")
    dev.deliver(dev.own(), own)
    dev.deliver(THIRD + ".log", line(T + 1, 0, THIRD, "len", 20))
    dev.deliver(OTHER + ".log", line(T + 2, 0, OTHER, "len", 25))
    dev.deliver(EARLY + ".log", line(T + 3, 0, EARLY, "len", 30))
    dev.deliver(dev.id + ".from-3-0.log", line(T + 4, 0, dev.id, "len", 35))
    dev.deliver(dev.id + ".from-1-0.log", line(T + 5, 0, dev.id, "len", 40))
    dev.deliver(dev.id + ".from-2-0.log", line(T + 6, 0, dev.id, "len", 45))
    dev.fault("unreadable", dev.id + ".from-2-0.log", 1)
    dev.read_pass()                     # stops at the second copy: the rest is not read
    dev.fault("unreadable", dev.id + ".from-2-0.log", 0)
    dev.read_pass()
    dev.end()


@scenario
def readpass_own_log_unreadable(rows):
    dev = first(rows, "readpass/own log unreadable or unopenable stops the pass first")
    dev.deliver(dev.own(), line(T, 0, dev.id, "title", "Own"))
    dev.deliver(OTHER + ".log", line(T + 1, 0, OTHER, "len", 20))
    dev.fault("unopenable", dev.own(), 1)
    dev.read_pass()
    dev.thirty()
    dev.fault("unopenable", dev.own(), 0)
    dev.fault("unreadable_from", dev.own(), 3)
    dev.thirty()
    dev.fault("unreadable_from", dev.own(), -1)
    dev.thirty()
    dev.end()


@scenario
def readpass_logs_removed(rows):
    dev = first(rows, "readpass/a log no longer in the folder is ignored, the own log too")
    dev.deliver(dev.own(), line(T, 0, dev.id, "title", "Own"))
    dev.deliver(OTHER + ".log", line(T + 1, 0, OTHER, "title", "Other"))
    dev.read_pass()
    dev.remove(OTHER + ".log")
    dev.remove(dev.own())
    dev.read_pass()
    dev.deliver(OTHER + ".log", line(T + 1, 0, OTHER, "title", "Other"))
    dev.read_pass()
    dev.end()


@scenario
def readpass_odd_logs(rows):
    dev = first(rows, "readpass/empty, unterminated, blank, too long and carriage-return lines")
    good = line(T, 0, OTHER, "title", "Fine")
    dev.deliver(EARLY + ".log", b"")
    dev.deliver(THIRD + ".log", b"{\"l\":1")
    dev.deliver(OTHER + ".log", b"\n" + good[:-1] + b"\r\n" + b"x" * 70000 + b"\n" + good)
    dev.read_pass()
    dev.deliver(OTHER + ".log", b"\n" + good[:-1] + b"\r\n" + b"x" * 70000 + b"\n" + good
                + b"y" * 100000)
    dev.read_pass()
    dev.end()


def _resume_transaction_fails(rows, n):
    dev = first(rows, "readpass/cache transaction %d fails around a failed resume test" % n)
    a = line(T, 0, OTHER, "title", "A")
    b = line(T + 10, 0, OTHER, "title", "B")
    dev.deliver(OTHER + ".log", a + b + b"junk\n")
    dev.deliver(THIRD + ".log", line(T + 2, 0, THIRD, "title", "C"))
    dev.read_pass()
    dev.deliver(OTHER + ".log", a)                  # shrunk: the resume test fails
    dev.deliver(THIRD + ".log", line(T + 3, 0, THIRD, "title", "D") + b"more junk\n")
    dev.fail_cache(n, 1)
    dev.read_pass()
    dev.read_pass()
    dev.end()


for _n in range(5):
    scenario(lambda rows, n=_n: _resume_transaction_fails(rows, n))


def _counting_transaction_fails(rows, n):
    dev = Device(rows, "readpass/cache transaction %d fails while counting into an empty cache" % n)
    dev.force_id("00000000000000aa")
    dev.mkdir(ROOT)
    dev.deliver(OTHER + ".log", b"junk\n" + line(T, 0, OTHER) + b"more junk\n")
    dev.deliver(THIRD + ".log", b"junk\n")
    dev.start()
    dev.fail_cache(n, 1)
    dev.deliver(THIRD + ".log", b"junk\nand more junk\n")
    dev.read_pass()
    dev.read_pass()
    dev.end()


for _n in range(5):
    scenario(lambda rows, n=_n: _counting_transaction_fails(rows, n))


# ---- edits: WO-2.10 (1.10, 1.12, S3, S5) --------------------------------------

@scenario
def edits_outcomes(rows):
    dev = first(rows, "edits/written, dropped, a second edit")
    dev.edit(T, [(TASK, "title", "Write")])
    dev.edit(T, [(TASK, "title", "Write")])                         # dropped
    dev.edit(T, [(TASK, "title", "Write"), (TASK, "len", 30)])      # one kept
    dev.edit(T - 5000, [(TASK2, "title", "Earlier clock")])
    dev.edit(T, [(TASK2, "len", 0)])                                # the default: dropped
    dev.end()


@scenario
def edits_refused(rows):
    dev = first(rows, "edits/stamp limit refuses")
    dev.deliver(OTHER + ".log", line(T + 10 ** 9, LIMIT, OTHER))
    dev.read_pass()
    dev.edit(T, [(TASK, "len", 20)])
    dev.end()


@scenario
def edits_disabled(rows):
    dev = first(rows, "edits/disabled in Folder unavailable mode")
    dev.fault("available", 0)
    dev.read_pass()
    dev.edit(T, [(TASK, "title", "No")])
    dev.fault("available", 1)
    dev.thirty()
    dev.edit(T, [(TASK, "title", "Yes")])
    dev.end()


@scenario
def edits_behind(rows):
    dev = first(rows, "edits/own log changed behind the app")
    dev.edit(T, [(TASK, "title", "Mine")])
    own = dev.own()
    data = bytes(dev.disk.folders[ROOT].files[own])
    dev.deliver(own, data + line(T + 1, 0, dev.id, "len", 40))     # grown
    dev.edit(T + 2, [(TASK, "title", "Again")])
    dev.deliver(own, data[:-1])                                     # shrunk
    dev.edit(T + 3, [(TASK, "title", "Shrunk")])
    dev.remove(own)                                                 # missing
    dev.edit(T + 4, [(TASK, "title", "Missing")])
    dev.fault("unreadable", own, 1)
    dev.edit(T + 5, [(TASK, "title", "Unreadable")])
    dev.fault("unreadable", own, 0)
    dev.read_pass()
    cur = bytes(dev.disk.folders[ROOT].files[own])
    if cur:
        same_len = bytearray(cur)
        same_len[0:8] = b"%08x" % (crc32(b"x") & 0xffffffff)
        dev.deliver(own, bytes(same_len))                           # replaced, same length
        dev.edit(T + 6, [(TASK, "title", "Replaced")])
    dev.end()


@scenario
def edits_step5_fails(rows):
    dev = first(rows, "edits/append fails, short write, flush fails")
    dev.fault("fail_append", 1)
    dev.edit(T, [(TASK, "title", "A")])
    dev.thirty()
    dev.fault("tear_append", 7)
    dev.edit(T + 1, [(TASK, "title", "B")])
    dev.thirty()
    dev.fault("fail_flush", 1)
    dev.edit(T + 2, [(TASK, "title", "C")])
    dev.thirty()
    dev.edit(T + 3, [(TASK, "title", "D")])
    dev.end()


@scenario
def edits_step6_fails(rows):
    dev = first(rows, "edits/cache transaction of step 6 fails")
    dev.deliver(OTHER + ".log", line(T, 0, OTHER, "len", 5))
    dev.read_pass()
    dev.fail_cache(0, 1)
    dev.edit(T + 1, [(TASK, "title", "Rebuilt")])
    dev.edit(T + 2, [(TASK, "title", "After")])
    dev.end()


@scenario
def edits_die(rows):
    dev = first(rows, "edits/the app dies in an append, after a flush")
    dev.edit(T, [(TASK, "title", "First")])
    dev.fault("die_in_append", 10)
    dev.edit(T + 1, [(TASK, "title", "Torn")])
    dev.start()
    dev.edit(T + 2, [(TASK, "title", "After repair")])
    dev.fault("die_after_flush")
    dev.edit(T + 3, [(TASK, "title", "Flushed then died")])
    dev.start()
    dev.fault("die_in_append", -1)
    dev.edit(T + 4, [(TASK, "title", "All but the newline")])
    dev.start()
    dev.end()


@scenario
def edits_power_cut(rows):
    dev = first(rows, "edits/power cut after edits")
    dev.edit(T, [(TASK, "title", "Kept")])
    dev.edit(T + 1, [(TASK, "len", 25)])
    dev.stop()
    dev.power_cut()
    dev.start()
    dev.end()


# ---- store: WO-2.11 (1.1, 1.2, 1.8, 1.9, 1.10, 1.13) ----------------------------

@scenario
def store_first_run(rows):
    dev = Device(rows, "store/first run")
    dev.force_id("00000000000000aa")
    dev.start()
    dev.stop()
    dev.start()                                     # second run: same id, same folder
    dev.end()


@scenario
def store_id_without_folder(rows):
    dev = Device(rows, "store/an id and no folder")
    dev.put("install id", b"00000000000000ab")
    dev.mkdir(ROOT)
    dev.deliver("00000000000000ab.log", line(T, 0, "00000000000000ab"))
    dev.start()
    dev.end()


@scenario
def store_no_id_with_folder(rows):
    dev = Device(rows, "store/a folder and no id is a first run")
    dev.put("folder", b"/elsewhere")
    dev.mkdir("/elsewhere")
    dev.force_id("00000000000000ac")
    dev.start()
    dev.end()


@scenario
def store_lock_held(rows):
    dev = Device(rows, "store/lock held by another process")
    dev.force_id("00000000000000aa")
    dev.start()
    dev.stop()
    dev.lock(True)
    dev.start()
    dev.stop()
    dev.lock(False)
    dev.start()
    dev.end()


@scenario
def store_cache_missing_junk_other_id(rows):
    dev = first(rows, "store/cache missing, junk, of another id")
    dev.edit(T, [(TASK, "title", "Kept in the log")])
    dev.deliver(OTHER + ".log", b"bad\n" + line(T, 1, OTHER, "len", 9))
    dev.read_pass()
    dev.stop()
    dev.cache_delete()
    dev.start()
    dev.stop()
    dev.cache_junk()
    dev.start()
    dev.stop()
    dev.put("install id", b"00000000000000ad")      # the cache is now another id's
    dev.start()
    dev.end()


@scenario
def store_default_folder(rows):
    dev = Device(rows, "store/default folder not creatable, then created")
    dev.force_id("00000000000000aa")
    dev.fail_create(True)
    dev.start()
    dev.thirty()
    dev.fail_create(False)
    dev.thirty()
    dev.end()


@scenario
def store_repair(rows):
    dev = first(rows, "store/repair of a torn own log")
    dev.edit(T, [(TASK, "title", "Whole")])
    own = dev.own()
    data = bytes(dev.disk.folders[ROOT].files[own])
    dev.stop()
    dev.deliver(own, data + b'0000 {"l":')
    dev.start()
    dev.stop()
    dev.remove(own)
    dev.start()
    dev.end()


@scenario
def store_read_only(rows):
    dev = first(rows, "store/own log not writable")
    dev.stop()
    dev.fault("read_only", 1)
    dev.start()
    dev.thirty()
    dev.fault("read_only", 0)
    dev.thirty()
    dev.end()


def _start_transaction_fails(rows, n):
    dev = Device(rows, "store/cache transaction %d of the first start fails" % n)
    dev.force_id("00000000000000aa")
    dev.mkdir(ROOT)
    dev.deliver(OTHER + ".log", line(T, 0, OTHER) + b"junk\n")
    dev.fail_cache(n, 1)
    dev.start()
    dev.read_pass()
    dev.end()


for _n in range(5):
    scenario(lambda rows, n=_n: _start_transaction_fails(rows, n))


def _mode_transaction_fails(rows, n):
    dev = first(rows, "store/cache transaction %d of an attempt fails" % n)
    dev.deliver(OTHER + ".log", line(T, 0, OTHER) + b"junk\n")
    dev.fault("available", 0)
    dev.read_pass()
    dev.thirty()
    dev.fault("available", 1)
    dev.fail_cache(n, 1)
    dev.thirty()
    dev.thirty()
    dev.end()


for _n in range(4):
    scenario(lambda rows, n=_n: _mode_transaction_fails(rows, n))


@scenario
def store_attempt_steps(rows):
    dev = first(rows, "store/an attempt fails at each step, then succeeds")
    own = dev.own()
    dev.fault("available", 0)
    dev.read_pass()
    dev.thirty()
    dev.fault("available", 1)
    dev.fault("unopenable", own, 1)                 # repair fails
    dev.thirty()
    dev.fault("unopenable", own, 0)
    copy = dev.id + ".from-1-0.log"
    dev.deliver(copy, line(T, 0, dev.id))
    dev.fault("unreadable", copy, 1)                # the pass stops
    dev.thirty()
    dev.fault("unreadable", copy, 0)
    dev.thirty()
    dev.end()


# ---- folderchange: WO-2.12 (3.10) ------------------------------------------------

def _two_folders(rows, name):
    dev = first(rows, name)
    dev.edit(T, [(TASK, "title", "Mine")])
    dev.deliver(OTHER + ".log", line(T, 1, OTHER, "len", 15))
    dev.read_pass()
    dev.mkdir("/new")
    return dev


@scenario
def folderchange_same_path(rows):
    dev = _two_folders(rows, "folderchange/same path does nothing")
    dev.change_folder(ROOT)
    dev.end()


@scenario
def folderchange_copies(rows):
    dev = _two_folders(rows, "folderchange/copies the logs and restarts")
    dev.set_clock(T + 1000)
    dev.change_folder("/new")
    dev.start()
    dev.end()


@scenario
def folderchange_not_usable(rows):
    dev = _two_folders(rows, "folderchange/new folder missing, not listable, not writable")
    dev.change_folder("/missing")
    dev.fault("available", 0, path="/new")
    dev.change_folder("/new")
    dev.fault("available", 1, path="/new")
    dev.fault("read_only", 1, path="/new")
    dev.change_folder("/new")
    dev.end()


@scenario
def folderchange_same_names(rows):
    dev = _two_folders(rows, "folderchange/same names: equal, different, unreadable, taken")
    own = dev.own()
    dev.set_clock(T + 2000)
    other = bytes(dev.disk.folders[ROOT].files[OTHER + ".log"])
    dev.deliver(OTHER + ".log", other, path="/new")                 # equal: not copied
    dev.deliver(own, line(T, 9, dev.id, "len", 3), path="/new")      # different
    dev.deliver(THIRD + ".log", line(T, 2, THIRD), path=ROOT)
    dev.deliver(THIRD + ".log", b"x\n", path="/new")
    dev.fault("unreadable", THIRD + ".log", 1, path="/new")          # counts as different
    dev.deliver("%s.from-%d-0.log" % (own[:16], T + 2000), b"taken\n", path="/new")
    dev.change_folder("/new")
    dev.start()
    dev.end()


@scenario
def folderchange_source_problems(rows):
    dev = _two_folders(rows, "folderchange/a source log unreadable, the source not listable")
    dev.fault("unreadable", OTHER + ".log", 1)
    dev.change_folder("/new")
    dev.start()
    dev.end()
    dev = _two_folders(rows, "folderchange/source not listable")
    dev.fault("available", 0)
    dev.change_folder("/new")
    dev.start()
    dev.end()


@scenario
def folderchange_copy_fails(rows):
    dev = _two_folders(rows, "folderchange/a copy fails half-way")
    dev.fault("fail_append", 1, path="/new")
    dev.change_folder("/new")
    dev.fault("tear_append", 5, path="/new")
    dev.change_folder("/new")
    dev.change_folder("/new")
    dev.start()
    dev.end()


@scenario
def folderchange_forget_fails(rows):
    dev = _two_folders(rows, "folderchange/forgetting the positions fails")
    dev.fail_cache(0, 1)
    dev.change_folder("/new")
    dev.start()
    dev.end()


def generate(rows):
    for make in SCENARIOS:
        make(rows)
