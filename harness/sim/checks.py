"""The guarantees of SPEC.md as assertions (HARNESS.md layer 4).

After every step of a run the `Checker` asserts each guarantee of the
tables of SPEC.md where SPEC.md claims it.  A failed assertion raises
`Failure`, whose `guarantee` names what failed.

What an install has read is worked out here, not asked of the app.  The
cache in app-private storage records `pos` and `head` per log (1.7).
Whenever they have changed after a call, they must describe the bytes
that are in the folder (the CRC-32 of the first `pos` bytes is `head`,
and byte `pos` - 1 is a newline), and the valid lines in those bytes are
what the install has read from that log.  A cache that was made anew has
read nothing.  That a read pass processes every log to its last newline
is asserted separately.  The lines an install wrote are taken from the
bytes its own log grew by during its calls.

`books[n]` holds, for device n, what follows from that: the lines read,
their fold (which S1 says is the cache), the lines written, and the
exclusions of HARNESS.md layer 4:

    lost_read   its cache was rebuilt while lines it had read could not be
                read from the folder
    lost_own    it had written a line and not yet applied it when that
                line was in no own-id log of its folder any more

Run-wide: `destroyed` (a fault destroyed a line: no S4 and no T6 at the
end) and `any_lost` (no T6 from then on).

What the checks assert, each failure named after its rule or guarantee:
"""
# covers: S1, S2, S3, S4, S5, M1, M1b, M1c, M2, M3, M4
# covers: T1, T2, T2b, T3, T5, T6, T7, U1, U2, U3, U4
# covers: 1.7, 1.9, 1.10, 1.12, 1.13, 3.10, 6.2, 6.3, 6.5, 7.2, 7.3

import collections
import re

from harness.reference import items
from harness.reference.install import UNDO_MS
from harness.reference.line import Invalid, crc32, equal, parse_line
from harness.sim import view
from harness.sim.adapter import NO_LOCAL_DATA, RESTART

MINUTE = 60_000
_LOG = re.compile(r"[0-9a-f]{16}.*\.log", re.DOTALL)
NO_CHANGE = object()        # in a wanted timer write: `run` is not written


def is_log(name):
    """1.1."""
    return _LOG.fullmatch(name) is not None


class Failure(AssertionError):
    """A guarantee or rule does not hold.  `guarantee` names it."""

    def __init__(self, guarantee, detail):
        super().__init__("%s: %s" % (guarantee, detail))
        self.guarantee = guarantee
        self.detail = detail
        self.step = None


class Pre:
    """What the checks note before a call."""


class Books:
    def __init__(self):
        self.token = None       # the cache last seen
        self.positions = {}     # its pos and head per log
        self.read = {}          # raw line -> edit, read since the cache was empty
        self.fold = {}          # the fold of `read`
        self.shown = {}         # the same, as the app reports its cache
        self.max_lc = (0, 0)    # the greatest (l, c) in `read`
        self.missing = set()    # read into an earlier cache, not into this one yet
        self.written = []       # (raw, edit): the lines this device wrote, in order
        self.pending = set()    # of those: written and not yet applied
        self.lost_read = False
        self.lost_own = False
        self.timer = None       # the last `run` value this device wrote
        self.since = None       # true time at which that timer started
        self.latest_run = None  # the line that wrote it
        self.segs = []          # (start, end, task) of the segments it wrote
        self.timed = set()      # the tasks it has timed
        self.dirty = False      # a segment or run was written since the last T3 check
        self.changes = {}       # (task, field) -> the user's own latest change
        self.day = None         # the local date when the clock last changed
        self.snooze = None      # (start, minutes) of 6.5


class Checker:
    def __init__(self, world):
        self.world = world
        self.kind = world.kind
        self.host = world.host
        self.books = [Books() for _ in world.devices]
        self.parsed = {}
        self.archive = {}       # raw -> edit: every valid line an install wrote
        self.destroyed = False
        self.any_lost = False
        self.real = {}          # task -> [(start, end)]: true time a timer ran on it
        self.t7_dirty = False
        self.stats = collections.Counter()      # how often each thing was checked
        for d in world.devices:
            self.books[d.index].day = d.today()

    # ---- lines -------------------------------------------------------------

    def parse(self, raw):
        """The edit of a line given without its newline, or None."""
        if raw not in self.parsed:
            try:
                self.parsed[raw] = parse_line(raw + b"\n")
            except Invalid:
                self.parsed[raw] = None
        return self.parsed[raw]

    def lines_of(self, data):
        """[(raw, edit)] of the valid lines in the bytes of a log (1.3)."""
        out = []
        for raw in bytes(data).split(b"\n")[:-1]:
            edit = self.parse(raw)
            if edit is not None:
                out.append((raw, edit))
        return out

    def _take(self, b, raw, edit):
        b.read[raw] = edit
        view.add_line(b.fold, edit)
        for w in edit.writes:
            found = b.fold[w.item, w.field]
            b.shown[w.item, w.field] = (found[0].stamp, found[1].value_bytes)
        b.max_lc = max(b.max_lc, (edit.l, edit.c))

    # ---- what the folder and the cache say -----------------------------------

    def exempt(self, d):
        """S3 and T1-T7 are not claimed for this device."""
        b = self.books[d.index]
        return b.lost_read or b.lost_own or self.world.twin(d)

    def _claim(self, name):
        """The name of a check of a timer rule.  T2b, T4 and T4b are not
        claimed with clocks that jump; what is asserted then is the rule."""
        if not self.kind.jumps:
            return name
        return "6.1-6.3 (the rule as written; %s is not claimed with clocks that jump)" % name

    def _signatures(self, d):
        return {(path, name): (len(data), crc32(data))
                for path, folder in d.disk.folders.items()
                for name, data in folder.files.items()}

    def _own_id_trouble(self, d):
        """An own-id log cannot be read, or the folder cannot be listed:
        a read pass stops (1.7, 1.10)."""
        folder = d.folder()
        if folder is None or not folder.available:
            return True
        return any(name.startswith(d.id) for name in folder.unreadable | folder.unopenable)

    def _caught_up(self, d, b):
        """1.12 step 2, from the bytes of the own log."""
        folder = d.folder()
        name = d.own_name()
        if folder is None or not folder.available \
                or name in folder.unreadable or name in folder.unopenable:
            return False
        data = bytes(folder.files.get(name, b""))
        pos, head = b.positions.get(name, (0, 0))
        return len(data) >= pos and crc32(data[:pos]) == head and pos == len(data)

    def _update_read(self, d, b):
        """Bring `b.read` up to date from the cache's pos and head and the
        bytes in the folder.  Returns (the cache is a new one, the lines
        newly read)."""
        token = self.host.cache_token(d.private)
        if token is None:
            return False, []
        positions = self.host.positions(d.private)
        new_cache = token is not b.token
        if new_cache:
            b.missing |= set(b.read)
            b.token = token
            b.positions = {}
            b.read, b.fold, b.shown, b.max_lc = {}, {}, {}, (0, 0)
        newly = []
        folder = d.folder()
        for name, (pos, head) in positions.items():
            if b.positions.get(name) == (pos, head) or pos == 0:
                continue
            data = None if folder is None else folder.files.get(name)
            if (data is None or len(data) < pos or crc32(data[:pos]) != head
                    or data[pos - 1:pos] != b"\n"):
                raise Failure("1.7", "device %d: pos %d and head %08x of %s do not "
                              "describe the log in the folder" % (d.index, pos, head, name))
            for raw, edit in self.lines_of(data[:pos]):
                if raw not in b.read:
                    self._take(b, raw, edit)
                    newly.append((raw, edit))
        b.positions = positions
        b.missing.difference_update(b.read)
        return new_cache, newly

    def _readable_now(self, d):
        folder = d.folder()
        out = set()
        if folder is None or not folder.available:
            return out
        for name, data in folder.files.items():
            if is_log(name) and name not in folder.unreadable \
                    and name not in folder.unopenable:
                out.update(raw for raw, _ in self.lines_of(data))
        return out

    def _all_readable(self, d, b):
        """Every line a complete read pass finds now and `b.read` lacks."""
        folder = d.folder()
        out = {}
        if folder is not None and folder.available:
            for name, data in folder.files.items():
                if is_log(name) and name not in folder.unreadable \
                        and name not in folder.unopenable:
                    for raw, edit in self.lines_of(data):
                        if raw not in b.read:
                            out[raw] = edit
        return list(out.items())

    def _in_own_logs(self, d, raw):
        folder = d.folder()
        if folder is None:
            return False
        return any(raw in bytes(data).split(b"\n")[:-1]
                   for name, data in folder.files.items()
                   if name.startswith(d.id) and is_log(name))

    def _question(self, d, b):
        """6.5: is the question shown, from the lines read and the clock."""
        run = view.own_run(b.fold, d.id)
        if run is None or d.app is None or d.app.unavailable():
            return False
        limit = view.threshold(b.fold, run["task"])
        if b.snooze is not None and b.snooze[0] == run["start"]:
            limit = b.snooze[1]
        return view.elapsed(run, d.now()) >= limit

    def question(self, d):
        return self._question(d, self.books[d.index])

    def offered_keys(self, d, stale=False):
        """The (task, field) an Undo should be on offer for (7.2); with
        `stale`, those whose change was made in this process and is no
        longer on offer."""
        b = self.books[d.index]
        return [key for key, c in b.changes.items()
                if self._still_offered(d, b, key, c) != stale]

    def _still_offered(self, d, b, key, c):
        return (c["session"] == d.session and c["day"] == d.today()
                and not self._aged(d, c)
                and b.shown.get(key) == (c["stamp"], c["bytes"]))

    @staticmethod
    def _aged(d, c):
        """7.4: the slot went once the clock read 10 seconds past its
        stamp's l; a clock that goes back later does not bring it back."""
        if d.now() >= c["stamp"][0] + UNDO_MS:
            c["aged"] = True
        return c.get("aged", False)

    # ---- around a call ---------------------------------------------------------

    def before(self, d, act):
        b = self.books[d.index]
        pre = Pre()
        pre.now = d.now()
        pre.today = d.today()
        pre.path = d.path()
        pre.own = d.own()
        pre.files = self._signatures(d)
        pre.alive = d.app is not None
        pre.avail = pre.alive and not d.app.unavailable()
        pre.caught_up = self._caught_up(d, b)
        pre.fold = dict(b.fold)
        pre.max_lc = b.max_lc
        pre.fail_cache = d.private.fail_cache
        folder = d.folder()
        token = self.host.cache_token(d.private)
        pre.token = token
        pre.folder_ok = (folder is not None and folder.available and not folder.read_only
                         and not self._own_id_trouble(d)
                         and not (folder.fail_append or folder.fail_flush
                                  or folder.tear_append is not None
                                  or folder.die_in_append is not None
                                  or folder.die_after_flush))
        pre.healthy = (pre.avail and pre.caught_up and pre.folder_ok
                       and token is not None and token is b.token
                       and d.private.fail_cache == 0)
        pre.question = self._question(d, b)
        pre.folder = folder
        pre.step5 = None if folder is None else (
            folder.fail_append, folder.fail_flush, folder.tear_append is not None)
        pre.failed5 = False
        pre.had_read = set(self.books[d.index].read)
        if act[0] == "user" and act[1] == "undo":
            pre.offered = d.app.undo_offered(act[2], act[3])
        if act[0] == "user" and act[1] == "move":
            day = act[3]
            pre.blue = {o["task"]: o["blue"] for o in d.app.offers(day)}.get(act[2])
            pre.free = view.free_of_line(d.app.day_line(day))
        return pre

    def called(self, d, pre):
        """Right after the call, before one-shot faults are taken back:
        did an append or a flush fail (1.12 step 5)?"""
        folder = pre.folder
        pre.failed5 = pre.step5 is not None and pre.step5 != (
            folder.fail_append, folder.fail_flush, folder.tear_append is not None)

    def closed(self, d):
        """The app was closed (7.4)."""
        self.books[d.index].changes.clear()

    def after(self, d, pre, act, died, ended):
        """The checks after a call on device d.  Returns a note for the
        trace."""
        b = self.books[d.index]
        kind = act[0]

        if ended == NO_LOCAL_DATA and pre.fail_cache == 0:
            raise Failure("1.9", "device %d shows %r and no cache transaction "
                          "was failing" % (d.index, ended))
        if ended == RESTART and kind != "folder":
            raise Failure("3.10", "device %d restarts after %r" % (d.index, act))
        if kind == "folder" and act[1] == pre.path and ended is not None:
            raise Failure("3.10", "device %d: the folder chosen is the one in use and "
                          "the app ended with %r (step 1: nothing is done)"
                          % (d.index, ended))

        new_cache, newly = self._update_read(d, b)
        self.stats["call"] += 1
        self.stats["lines read"] += len(newly)
        if died:
            self.stats["death"] += 1
        if ended is not None:
            self.stats["exit: " + ended] += 1
        if new_cache:
            self.stats["new cache"] += 1

        # The bytes: an install appends to its own log and changes nothing else.
        own_new = []
        repaired = None         # a line begun before this call, ended in it (1.8)
        if d.path() == pre.path:
            own = d.own()
            if not own.startswith(pre.own):
                raise Failure("1.12", "device %d changed bytes already in its own log"
                              % d.index)
            for n, raw in enumerate(own.split(b"\n")[:-1][pre.own.count(b"\n"):]):
                edit = self.parse(raw)
                if edit is not None:
                    own_new.append((raw, edit))
                    if n == 0 and pre.own and not pre.own.endswith(b"\n"):
                        repaired = raw
        self._others_unchanged(d, pre, act)

        if kind == "folder" and ended == RESTART:
            self._carried_over(d, pre)
        if pre.failed5 and d.app is not None and (
                not d.app.unavailable()
                or any(raw in b.read and raw not in pre.had_read for raw, _ in own_new)):
            # A line read before this call and appended again (a read pass
            # puts back own lines a shrunk log lost) was not this call's.
            raise Failure("1.12", "device %d: the append or the flush of an edit failed "
                          "(step 5); the app must treat the action as not done and "
                          "enter \"Folder unavailable\"" % d.index)
        written = [raw for raw, _ in own_new if raw != repaired]
        if len(written) > 1 and not new_cache:
            raise Failure("S5" if kind == "user" else "6.3",
                          "device %d wrote %d edits in one call (%r): %s"
                          % (d.index, len(written), act,
                             "; ".join(_writes(edit) for _, edit in own_new)))
        if kind == "user" and not pre.avail and own_new:
            raise Failure("1.10", "device %d made an edit in \"Folder unavailable\" "
                          "mode: %s" % (d.index, _writes(own_new[0][1])))

        user_line = None
        if not new_cache:
            passed = None
            if own_new and self.host.cache_token(d.private) is None:
                # The cache was deleted in this call (1.9), and with it
                # the record of what the app had read when it wrote.  A
                # user action writes in the state before the call (1.12
                # has no read pass before step 3).  Any other line is
                # written at the end of a complete read pass (1.7, 6.3):
                # its state is every line the folder let the app read.
                self.stats["edit in a call that lost the cache"] += 1
                passed = self._all_readable(d, b)
            user_line = self._lines(d, b, pre, act, own_new, newly, repaired, passed)

        # The books.
        if died or ended is not None or kind == "start":
            b.changes.clear()                       # 7.4: slots live in memory
        for raw, edit in own_new:
            self.archive[raw] = edit
            b.written.append((raw, edit))
            if raw not in b.read:
                b.pending.add(raw)
            for w in edit.writes:
                if items.kind_of(w.item) == "g" and w.field == "seg" \
                        and items.allowed(w.item, "seg", w.value):
                    b.segs.append((w.value["start"], w.value["end"], w.value["task"]))
                    b.timed.add(w.value["task"])
                    b.dirty = self.t7_dirty = True
                if (w.item, w.field) == ("r" + d.id, "run"):
                    self._run_written(d, b, w.value, raw)
        b.pending.difference_update(b.read)
        if kind == "user" and act[1] == "still_working" and pre.question:
            run = view.own_run(pre.fold, d.id)
            b.snooze = (run["start"], view.elapsed(run, pre.now)
                        + view.threshold(pre.fold, run["task"]))
        self._flags(d, b)

        notes = []
        if own_new:
            notes.append("wrote " + "; ".join(_writes(edit) for _, edit in own_new))
        if new_cache:
            notes.append("new cache")
        if d.app is None:
            return ", ".join(notes) or "-"

        # The app runs: what it shows.
        unavailable = d.app.unavailable()
        self._mode(d, pre, act, unavailable)
        if unavailable:
            notes.append("folder unavailable")
            self.stats["call that ends in Folder unavailable"] += 1
        elif kind in ("start", "thirty", "pass"):
            self._pass_complete(d, b)
        if not unavailable and b.pending:
            raise Failure("S3", "device %d wrote a line and has not applied it "
                          "(1.12 step 6): %s"
                          % (d.index, _writes(self.archive[sorted(b.pending)[0]])))
        self._stored(d, b, own_new + newly)
        if self.kind.store:
            # Store-only runs (H15): an implementation of section 1 alone
            # shows nothing of sections 3-8 (no undo offers, day lines,
            # offers or timers to ask about).
            return ", ".join(notes) or "-"
        if user_line is not None:
            self._after_user_line(d, b, pre, act, user_line)
        elif kind == "user" and pre.healthy and not own_new:
            self._nothing_written(d, b, pre, act)
        self._state(d, b)
        return ", ".join(notes) or "-"

    def _others_unchanged(self, d, pre, act):
        now = self._signatures(d)
        own = (d.path(), d.own_name())
        was_own = (pre.path, d.own_name())
        for key, signature in pre.files.items():
            if key in (own, was_own) and d.path() == pre.path:
                continue
            if now.get(key) != signature:
                raise Failure("1.12", "device %d changed %s in %s, which is not "
                              "its own log in the folder in use"
                              % (d.index, key[1], key[0]))
        for key in now:
            if key not in pre.files and key != own and act[0] != "folder":
                raise Failure("1.12", "device %d made the file %s in %s"
                              % (d.index, key[1], key[0]))

    def _carried_over(self, d, pre):
        """3.10 step 2: every log of the old folder that could be read is
        in the new one, under its name or as a `.from-` copy."""
        old, new = d.disk.folders[pre.path], d.folder()
        if not old.available:
            return
        for name, data in old.files.items():
            if not is_log(name) or name in old.unreadable or name in old.unopenable:
                continue
            if not any(other.startswith(name[:16]) and other.endswith(".log")
                       and there == data for other, there in new.files.items()):
                raise Failure("3.10", "device %d changed the folder and %s is not "
                              "in the new one" % (d.index, name))

    def _mode(self, d, pre, act, unavailable):
        """1.10: the mode the app must be in after this call, where the
        faults in place decide it."""
        folder = d.folder()
        stops = self._own_id_trouble(d)
        kind = act[0]
        want = None
        if kind == "start" or (kind == "thirty" and not pre.avail):
            want = stops or folder.read_only        # an attempt: repair, then a pass
        elif kind in ("thirty", "pass"):
            if not pre.avail or stops:
                want = True
            elif not folder.read_only:
                want = False
        elif kind == "user":
            if not pre.avail:
                want = True
            elif pre.folder_ok:
                want = False
        if (kind == "thirty" and not pre.avail and unavailable
                and self.host.cache_token(d.private) is not pre.token):
            # 1.10: an attempt that met a cache error stopped there; the
            # mode stays, and the pass of the next attempt is the rebuild.
            want = None
        if want is not None and unavailable != want:
            raise Failure("1.10", "device %d is %sin \"Folder unavailable\" mode after "
                          "%r; folder available: %s, read-only: %s, unreadable: %s, "
                          "cannot be opened: %s"
                          % (d.index, "" if unavailable else "not ", act,
                             folder.available, folder.read_only,
                             sorted(folder.unreadable), sorted(folder.unopenable)))

    def _pass_complete(self, d, b):
        """1.7: after a read pass every log that can be read is processed
        up to its last newline."""
        folder = d.folder()
        for name, data in folder.files.items():
            if not is_log(name) or name in folder.unreadable or name in folder.unopenable:
                continue
            want = data.rfind(b"\n") + 1
            pos, head = b.positions.get(name, (0, 0))
            if pos != want or head != crc32(bytes(data[:want])):
                raise Failure("1.7", "device %d: after a read pass %s is processed "
                              "up to byte %d, its last newline is at %d"
                              % (d.index, name, pos, want))

    # ---- the lines of one call -------------------------------------------------

    def _lines(self, d, b, pre, act, own_new, newly, repaired, passed=None):
        """Check every line device d wrote in this call against the state
        it was written in.  Returns (edit, state before, applied) of the
        line the user action wrote, or None."""
        exempt = self.exempt(d)
        fold = dict(pre.fold)
        lc = pre.max_lc
        mine = {raw for raw, _ in own_new}
        for raw, edit in newly:                     # an own line applied at last
            if raw in b.pending and raw not in mine and not exempt:
                self._wins(d, fold, edit)
        for raw, edit in newly:
            if raw not in mine:
                view.add_line(fold, edit)
                lc = max(lc, (edit.l, edit.c))
        by_user = act[0] == "user" and pre.avail and pre.caught_up
        user_line = None
        for raw, edit in own_new:
            if raw == repaired:
                self.stats["line ended by the repair"] += 1
                # Written by a process that died in the append and left
                # the whole line without its newline; the newline came
                # with the repair (1.8).  The state it was written in is
                # gone, so only the books are kept for it.
                view.add_line(fold, edit)
                lc = max(lc, (edit.l, edit.c))
                continue
            from_user = by_user and raw is own_new[0][0] and repaired is None
            if passed is not None and not from_user:
                for other, read in passed:
                    if other not in mine:
                        view.add_line(fold, read)
                        lc = max(lc, (read.l, read.c))
            if not exempt:
                want = (pre.now, 0) if pre.now > lc[0] else (lc[0], lc[1] + 1)
                if (edit.l, edit.c) != want or edit.d != d.id:
                    raise Failure("S3", "device %d stamped an edit %r; 1.12 step 3 gives "
                                  "(%d, %d, %s) with (L, C) = %r and now = %d"
                                  % (d.index, edit.stamp, want[0], want[1], d.id, lc, pre.now))
                if raw in b.read:
                    self._wins(d, fold, edit)
            if not from_user:
                self._only_a_timer_end(d, pre, act, edit)
            self.stats["edit by a user action" if from_user
                       else "edit after a read pass"] += 1
            if not exempt:
                self._timer_line(d, pre, act if from_user else None, fold, edit)
            if from_user:
                self._user_line(d, b, pre, act, fold, edit, raw in b.read)
                user_line = (edit, dict(fold), raw in b.read)
            view.add_line(fold, edit)
            lc = max(lc, (edit.l, edit.c))
        return user_line

    def _wins(self, d, fold, edit):
        """S3: at the moment an install applies its own edit, the edit is
        what it shows."""
        for w in edit.writes:
            prior = fold.get((w.item, w.field))
            if prior is not None and not view.rank(edit, w) > view.rank(*prior):
                raise Failure("S3", "device %d applied its own edit %r of %s.%s and "
                              "still shows the write stamped %r"
                              % (d.index, edit.stamp, w.item, w.field, prior[0].stamp))

    def _only_a_timer_end(self, d, pre, act, edit):
        """A line that no user action wrote can only be the end of this
        install's timer after a read pass (6.3)."""
        ok = all((items.kind_of(w.item) == "g" and w.field == "seg")
                 or (w.item, w.field) == ("r" + d.id, "run") for w in edit.writes)
        if ok:
            return
        if act[0] == "user" and pre.avail:
            raise Failure("S3", "device %d made an edit while its own log was not "
                          "caught up (1.12 step 2): %s" % (d.index, _writes(edit)))
        raise Failure("6.3", "device %d wrote %s after %r; a read pass writes only "
                      "the end of this install's timer" % (d.index, _writes(edit), act))

    def _wanted_timer_writes(self, d, pre, act, fold):
        """What 6.1-6.3 say a line must hold of segment and `run` writes:
        (cause, [segment value], run value or NO_CHANGE)."""
        run = view.own_run(fold, d.id)
        now = pre.now

        def end(cause, x):
            e = max(run["start"], min(x, now))
            segs = []
            if e > run["start"]:
                segs.append({"task": run["task"], "by": d.id,
                             "start": run["start"], "end": e})
            return cause, segs, None

        if act is None:                             # after a read pass (6.3)
            if run is None:
                return "no timer runs", [], NO_CHANGE
            done = view.done(fold, run["task"])
            if done is not None:
                return end("rule 1 of 6.3", done)
            if not view.visible(fold, run["task"]):
                return end("rule 2 of 6.3", now)
            other = view.newer_run(fold, d.id)
            if other is not None:
                return end("rule 3 of 6.3", other["start"])
            return "no test of 6.3 holds", [], NO_CHANGE
        name = act[1]
        if run is not None:
            if name == "stop_timer" or (name == "stop_now" and pre.question):
                return end("the user stops it", now)
            if name in ("tick", "delete") and act[2] == run["task"]:
                return end("the user ticks or deletes its task", now)
            if name == "save_minutes" and pre.question and act[2] is not None \
                    and 0 <= act[2] <= view.elapsed(run, now):
                return end("correction", run["start"] + act[2] * MINUTE)
        if name == "start_timer":
            task = act[2]
            if view.visible(fold, task) and view.done(fold, task) is None \
                    and (run is None or run["task"] != task):
                segs = [] if run is None else end("", now)[1]
                last = max([view.last_end(fold, d.id)] + [s["end"] for s in segs])
                return ("the user starts a timer", segs,
                        {"task": task, "start": max(now, last)})
        return "not a timer action", [], NO_CHANGE

    def _timer_line(self, d, pre, act, fold, edit):
        """T2, T2b, T3, T4, T4b on one line: every segment and `run` write
        is the one 6.1-6.3 give for its cause."""
        segs = [w.value for w in edit.writes
                if items.kind_of(w.item) == "g" and w.field == "seg"]
        runs = [w.value for w in edit.writes if (w.item, w.field) == ("r" + d.id, "run")]
        for w in edit.writes:
            if items.kind_of(w.item) == "r" and w.item != "r" + d.id:
                raise Failure("T5", "device %d wrote the run of another install: %s"
                              % (d.index, _writes(edit)))
        for seg in segs:
            if not items.allowed("g" + "0" * 16, "seg", seg) or seg["by"] != d.id:
                raise Failure("T2", "device %d wrote the segment %r" % (d.index, seg))
            if not self.kind.jumps and seg["end"] > pre.now:
                raise Failure("T2b", "device %d wrote a segment that ends at %d, "
                              "after its now %d" % (d.index, seg["end"], pre.now))
        cause, want_segs, want_run = self._wanted_timer_writes(d, pre, act, fold)
        if want_segs or want_run is not NO_CHANGE:
            self.stats["timer: " + cause] += 1
            self.stats["timer: segments"] += len(want_segs)
        run = view.own_run(fold, d.id)
        where = "device %d, %s" % (d.index, cause)
        if want_run is None and not runs:
            raise Failure("T1" if act is not None and act[1] == "tick" else "T5",
                          "%s: the edit must write run = null; it wrote %s"
                          % (where, _writes(edit)))
        if len(segs) > len(want_segs):
            raise Failure(self._claim("T4") if act is not None or run is None
                          else self._claim("T2b"),
                          "%s: it wrote the segment %r; wanted %r (an install never "
                          "records time its timer did not run; a timer is ended after "
                          "a read pass only by rule 1, 2 or 3 of 6.3)"
                          % (where, segs, want_segs))
        if len(segs) < len(want_segs):
            raise Failure(self._claim("T4"), "%s: the timer ran from %d and the edit "
                          "holds no segment; wanted %r" % (where, run["start"], want_segs))
        for got, want in zip(segs, want_segs):
            if (got["task"], got["start"]) != (want["task"], want["start"]):
                raise Failure(self._claim("T4"), "%s: it wrote the segment %r for the "
                              "timer %r" % (where, got, run))
            if got["end"] != want["end"]:
                local = cause in ("the user stops it", "the user ticks or deletes its task",
                                  "")
                raise Failure(self._claim("T4b" if local else "T2b"),
                              "%s: the segment ends at %d; the x of the 6.2 table "
                              "brought into [start, now] is %d (start %d, now %d)"
                              % (where, got["end"], want["end"], want["start"], pre.now))
        if want_run is NO_CHANGE:
            if runs:
                raise Failure(self._claim("T2b") if act is None else "T5",
                              "%s: it wrote run = %r" % (where, runs[0]))
        elif len(runs) != 1 or not equal(runs[0], want_run):
            if want_run is None:
                raise Failure("T5", "%s: the edit must write run = null; it wrote %s"
                              % (where, _writes(edit)))
            got = runs[0] if runs else None
            last = max([view.last_end(fold, d.id)] + [s["end"] for s in want_segs])
            if isinstance(got, dict) and isinstance(got.get("start"), int) \
                    and got.get("task") == want_run["task"] and got["start"] < last:
                raise Failure("T3", "%s: the new run starts at %d, before the end %d "
                              "of one of its own segments" % (where, got["start"], last))
            raise Failure(self._claim("T4"), "%s: it wrote run = %r; 6.1 gives %r"
                          % (where, got, want_run))

    def _user_line(self, d, b, pre, act, fold, edit, applied):
        """M2, U1 and U2 on the line a Move or an Undo wrote.  U2 is
        claimed only for an Undo whose edit was written and applied (1.12
        steps 5 and 6 succeeded), U1 not for an install with a lost own
        line (HARNESS.md layer 4)."""
        name = act[1]
        got = [(w.item, w.field, w.value) for w in edit.writes]
        if name == "move":
            task, day = act[2], act[3]
            if task not in view.offers(fold, day, pre.today, d.id):
                raise Failure("M2", "device %d: Move wrote %s for a task that is not "
                              "offered on %s" % (d.index, _writes(edit), day))
            place = view.eff(fold, task, "place")
            want = {"day": items.day_after(day), "part": place["part"],
                    "start": None, "at": pre.now}
            if len(got) != 1 or got[0][:2] != (task, "place") or not equal(got[0][2], want):
                raise Failure("M2", "device %d: Move wrote %s; wanted only place = %r"
                              % (d.index, _writes(edit), want))
        if name == "undo":
            task, field = act[2], act[3]
            change = b.changes.get((task, field))
            if (not pre.offered or change is None) and not b.lost_own:
                raise Failure("U1", "device %d: Undo of %s.%s wrote %s and was not "
                              "on offer" % (d.index, task, field, _writes(edit)))
            if change is None or not applied:
                return
            if len(got) != 1 or got[0][:2] != (task, field) \
                    or not equal(got[0][2], change["before"]):
                raise Failure("U2", "device %d: Undo of %s.%s wrote %s; the value "
                              "before the change was %r"
                              % (d.index, task, field, _writes(edit), change["before"]))

    def _after_user_line(self, d, b, pre, act, user_line):
        """U2, U3, M3, M4: right after a user action's edit went through
        1.12."""
        edit, fold, applied = user_line
        if not applied or d.app.unavailable():
            return                      # it failed in step 5 or 6
        name = act[1]
        if name == "undo":
            key = (act[2], act[3])
            b.changes.pop(key, None)
            self.stats["undo"] += 1
            if d.app.undo_offered(*key):
                raise Failure("U2", "device %d: Undo of %s.%s is still on offer "
                              "after it was used" % ((d.index,) + key))
            return
        for w in edit.writes:
            if items.kind_of(w.item) != "t" or w.field not in view.UNDO_FIELDS:
                continue
            key = (w.item, w.field)
            before = view.eff(fold, w.item, w.field)
            if (name == "create" and w.field == "len") or (
                    w.field == "place" and (name == "create"
                                            or view.day_of(before) == view.day_of(w.value))):
                # 7.1: the `len` of 3.2 (the usual length) fills no slot.
                b.changes.pop(key, None)
                want = False
            else:
                b.changes[key] = {"stamp": edit.stamp, "bytes": w.value_bytes,
                                  "before": before, "session": d.session,
                                  "day": pre.today}
                want = True
            self.stats["U3: undo on offer" if want else "U3: no undo"] += 1
            if d.app.undo_offered(*key) != want:
                raise Failure("U3", "device %d: right after %r, Undo of %s.%s is %s"
                              % (d.index, act[1:], w.item, w.field,
                                 "not on offer" if want else "on offer"))
        if name == "move":
            day = act[3]
            self.stats["move, blue" if pre.blue else "move, outlined"] += 1
            free = view.free_of_line(d.app.day_line(day))
            if not free > pre.free:
                raise Failure("M3", "device %d: after the move %s has %d free, "
                              "before it had %d" % (d.index, day, free, pre.free))
            after = view.free_of_line(d.app.day_line(items.day_after(day)))
            if pre.blue and (free < 0 or after < 0):
                raise Failure("M4", "device %d: after a blue move %s has %d free and "
                              "the next day %d" % (d.index, day, free, after))

    def _nothing_written(self, d, b, pre, act):
        """The action wrote nothing although nothing was in its way."""
        name = act[1]
        if name == "undo" and pre.offered and (act[2], act[3]) in b.changes:
            key = (act[2], act[3])
            entry = pre.fold.get(key)
            raw = entry[1].value if entry else items.default(*key)
            # That an offered Undo acts is no guarantee (U2 says only what
            # an Undo that acts does); with nothing in its way it is 7.3
            # and 1.12.
            if not equal(raw, b.changes[key]["before"]):
                raise Failure("7.3", "device %d: Undo of %s.%s was on offer and "
                              "wrote nothing" % ((d.index,) + key))
            # U2 for an Undo whose write step 1 of 1.12 dropped.
            b.changes.pop(key)
            if d.app.undo_offered(*key):
                raise Failure("U2", "device %d: Undo of %s.%s is still on offer "
                              "after it was used" % ((d.index,) + key))
        if name == "move" and act[2] in view.offers(pre.fold, act[3], pre.today, d.id):
            raise Failure("M2", "device %d: %s is offered on %s and Move did nothing"
                          % (d.index, act[2], act[3]))
        cause, segs, run = self._wanted_timer_writes(d, pre, act, pre.fold)
        if (segs or run is not NO_CHANGE) and not self.exempt(d):
            raise Failure("6.2", "device %d: %s, and nothing was written"
                          % (d.index, cause))

    # ---- the books -------------------------------------------------------------

    def _run_written(self, d, b, value, raw):
        if b.timer is not None:
            self.real.setdefault(b.timer["task"], []).append((b.since, self.world.t))
        if items.allowed("r" + d.id, "run", value) and value is not None:
            b.timer = value
            b.since = min(self.world.t, value["start"] - d.offset)
            b.timed.add(value["task"])
        else:
            b.timer = None
        b.latest_run = raw
        b.dirty = self.t7_dirty = True

    def _flags(self, d, b):
        """The exclusions of HARNESS.md layer 4 for device d."""
        for raw in list(b.pending):
            if not self._in_own_logs(d, raw):
                b.pending.discard(raw)
                b.lost_own = self.any_lost = True
                self.stats["lost own line"] += 1
        if b.missing:
            gone = b.missing - self._readable_now(d)
            if gone:
                b.missing -= gone
                b.lost_read = self.any_lost = True
                self.stats["cache rebuilt without lines"] += 1

    # ---- what an app shows -----------------------------------------------------

    def _stored(self, d, b, lines=()):
        """S1, S5 and S2 of one running app."""
        app = d.app
        actual = app.entries()
        if actual != b.shown:
            self._s5(d, b, actual, lines)
            key = sorted(k for k in set(actual) | set(b.shown)
                         if actual.get(k) != b.shown.get(k))[0]
            raise Failure("S1", "device %d: the cache has %r for %s.%s; the lines "
                          "read since it was last empty give %r"
                          % (d.index, actual.get(key), key[0], key[1], b.shown.get(key)))
        lc = app.newest_lc()
        if not tuple(lc) >= b.max_lc:
            raise Failure("S2", "device %d: (L, C) is %r; it has read a line with %r"
                          % (d.index, tuple(lc), b.max_lc))

    def _state(self, d, b):
        """Everything else asserted of one running app between calls."""
        app = d.app
        unavailable = app.unavailable()
        fold = b.fold
        today = d.today()

        # Section 6 (not in the runs without the timer: run kind m4).
        run = view.own_run(fold, d.id)
        if self.kind.timers:
            self._shown_timer(d, b, app, unavailable, run)
        # Section 5.
        self._section_5(d, app, fold, today)
        # Section 7.
        self._section_7(d, b, app, fold, today)
        self._timer_state(d, b, unavailable, fold, run)

    def _shown_timer(self, d, b, app, unavailable, run):
        if not equal(app.own_run(), run):
            raise Failure("T5", "device %d shows the timer %r; its run entry is %r"
                          % (d.index, app.own_run(), run))
        if not unavailable and self._question(d, b):
            self.stats["6.5: the question shows"] += 1
        if not unavailable and app.question_shown() != self._question(d, b):
            raise Failure("6.5", "device %d: the question of 6.5 is %sshown; run %r, "
                          "now %d, snooze %r"
                          % (d.index, "" if app.question_shown() else "not ", run,
                             d.now(), b.snooze))

    def _section_5(self, d, app, fold, today):
        tasks = view.task_ids(fold)
        todo = set(app.todo_list())
        for task in tasks:
            place = view.eff(fold, task, "place") if view.visible(fold, task) else None
            start = None if place is None else place["start"]
            shown = app.start_shown(task)
            if shown != start or (shown is not None and task in todo):
                raise Failure("M1", "device %d shows the start time %r for %s, whose "
                              "place is %r" % (d.index, shown, task, place))
        for day in self.world.days:
            line = app.day_line(day)
            if tuple(line) != view.day_line(fold, day):
                raise Failure("M1b", "device %d shows %r for %s; its visible tasks "
                              "give %r" % (d.index, line, day, view.day_line(fold, day)))
            got = {o["task"]: o["blue"] for o in app.offers(day)}
            want = view.offers(fold, day, today, d.id)
            self.stats["M2: tasks on offer"] += len(want)
            if set(got) != set(want):
                raise Failure("M2", "device %d offers %r on %s; the tasks to offer "
                              "are %r" % (d.index, sorted(got), day, sorted(want)))
            if got != want:
                raise Failure("M1c", "device %d: the Move buttons on %s are blue for "
                              "%r; both days fit for %r"
                              % (d.index, day, sorted(t for t in got if got[t]),
                                 sorted(t for t in want if want[t])))

    def _section_7(self, d, b, app, fold, today):
        for task in view.task_ids(fold):
            for field in view.UNDO_FIELDS:
                key = (task, field)
                change = b.changes.get(key)
                want = change is not None and self._still_offered(d, b, key, change)
                if app.undo_offered(task, field) == want:
                    continue
                if want:
                    raise Failure("7.2", "device %d: Undo of %s.%s is not on offer; "
                                  "the field holds the user's own latest change"
                                  % (d.index, task, field))
                if change is None and b.lost_own:
                    continue            # U1 is not claimed after a lost own line
                if change is None or change["session"] != d.session \
                        or change["day"] != today or self._aged(d, change):
                    raise Failure("U4" if change is not None else "U1",
                                  "device %d: Undo of %s.%s is on offer; %s"
                                  % (d.index, task, field,
                                     "the app was closed, the date changed or 10 "
                                     "seconds passed since"
                                     if change is not None else
                                     "it is not the user's own latest change here"))
                if not b.lost_own:
                    raise Failure("U1", "device %d: Undo of %s.%s is on offer and the "
                                  "field no longer holds exactly that write"
                                  % (d.index, task, field))

    def _timer_state(self, d, b, unavailable, fold, run):
        """What the books say of this install's timer (6.1-6.3, T1-T5)."""
        if self.exempt(d) or b.missing:
            return
        if not b.pending and not equal(run, b.timer):
            raise Failure("T5", "device %d: the run entry is %r; the last run it "
                          "wrote is %r" % (d.index, run, b.timer))
        if b.dirty:
            b.dirty = False
            spans = sorted(b.segs)
            for one, two in zip(spans, spans[1:]):
                if one[1] > two[0]:
                    raise Failure("T3", "device %d wrote the overlapping segments "
                                  "%r and %r" % (d.index, one, two))
            if b.timer is not None and spans \
                    and max(s[1] for s in spans) > b.timer["start"]:
                raise Failure("T3", "device %d runs from %d, before the end of one "
                              "of its segments" % (d.index, b.timer["start"]))
        if unavailable or run is None:
            return
        self.stats["T1: a timer runs"] += 1
        # An install that can make edits has ended its timer where 6.3
        # says so.
        if view.done(fold, run["task"]) is not None:
            raise Failure("T1", "device %d times %s, which it knows to be done"
                          % (d.index, run["task"]))
        if not view.visible(fold, run["task"]):
            raise Failure("6.3", "device %d times %s, which is not visible (rule 2)"
                          % (d.index, run["task"]))
        if view.newer_run(fold, d.id) is not None:
            raise Failure("6.3", "device %d times %s and has read a run of another "
                          "install with a greater stamp (rule 3)"
                          % (d.index, run["task"]))

    def _s5(self, d, b, actual, lines):
        """S5: of a line just read, either every write that wins shows or
        none does."""
        for raw, edit in lines:
            if raw not in b.read:
                continue
            winners = [w for w in edit.writes if b.fold[w.item, w.field][0] is edit]
            there = [w for w in winners
                     if actual.get((w.item, w.field)) == (edit.stamp, w.value_bytes)]
            if not there or len(there) == len(winners):
                continue
            # The other writes of the line: is the cache as if they had
            # never been applied?
            without = {}
            for other in b.read.values():
                if other is not edit:
                    view.add_line(without, other)
            without = view.shown(without)
            if all(actual.get((w.item, w.field)) == without.get((w.item, w.field))
                   for w in winners if w not in there):
                raise Failure("S5", "device %d applied the edit %r in part: %d of "
                              "its %d winning writes show"
                              % (d.index, edit.stamp, len(there), len(winners)))

    # ---- between calls ---------------------------------------------------------

    def time_passed(self):
        """A clock changed: what is shown depends on it (5.3, 6.5, 7.4)."""
        for d in self.world.devices:
            b = self.books[d.index]
            if d.today() != b.day:
                # 7.4: the slots are emptied when the local date changes,
                # and stay empty if the clock then goes back.
                b.day = d.today()
                self.stats["9.1: the local date changes"] += 1
                if any(change["day"] is not None for change in b.changes.values()):
                    self.stats["7.4: a date change empties filled slots"] += 1
                for change in b.changes.values():
                    change["day"] = None
            if d.app is not None:
                self._stored(d, self.books[d.index])
                if not self.kind.store:     # store-only runs ask nothing of sections 3-8
                    self._state(d, self.books[d.index])

    def passive(self):
        """After every op: the exclusions, then T6 and T7."""
        devices = self.world.devices
        for d in devices:
            self._flags(d, self.books[d.index])
        if self.kind.shared:
            return
        if not self.any_lost and all(d.app is not None and not d.app.unavailable()
                                     for d in devices):
            synced = all(self.books[e.index].latest_run is None
                         or self.books[e.index].latest_run in self.books[d.index].read
                         for d in devices for e in devices)
            if synced:
                self.stats["T6: all read all"] += 1
                self._one_timer("every install has read every other install's latest run")
        if self.kind.equal and self.t7_dirty:
            self.t7_dirty = False
            self._t7()

    def _one_timer(self, when):
        running = [d.index for d in self.world.devices
                   if view.own_run(self.books[d.index].fold, d.id) is not None]
        if len(running) > 1:
            raise Failure("T6", "%s and timers run on devices %r" % (when, running))

    def _t7(self):
        """T7, equal clocks: measured time of a task is at most the time a
        timer really ran on it."""
        skip = set()
        segs = {}
        running = {}
        for d in self.world.devices:
            b = self.books[d.index]
            if self.exempt(d):
                skip |= b.timed
            for start, end, task in b.segs:
                segs.setdefault(task, []).append((start, end))
            if b.timer is not None:
                running.setdefault(b.timer["task"], []).append((b.since, self.world.t))
        for task, spans in segs.items():
            if task in skip:
                continue
            real = self.real.get(task, []) + running.get(task, [])
            self.stats["T7"] += 1
            if view.union_ms(spans) > view.union_ms(real):
                raise Failure("T7", "%s: %d ms measured, a timer really ran %d ms on it"
                              % (task, view.union_ms(spans), view.union_ms(real)))

    def at_the_end(self):
        """Every line is delivered: S4, and T6."""
        if self.destroyed:
            return
        self.stats["S4"] += 1
        everything = {}
        for edit in self.archive.values():
            view.add_line(everything, edit)
        want = view.shown(everything)
        for d in self.world.devices:
            if d.app is None or d.app.unavailable():
                raise Failure("1.10", "device %d cannot make edits at the end, with "
                              "nothing failing" % d.index)
            actual = d.app.entries()
            if actual != want:
                key = sorted(k for k in set(actual) | set(want)
                             if actual.get(k) != want.get(k))[0]
                raise Failure("S4", "device %d has %r for %s.%s after every line was "
                              "delivered; all lines give %r"
                              % (d.index, actual.get(key), key[0], key[1], want.get(key)))
        if not self.kind.shared and not self.any_lost:
            self.stats["T6 at the end"] += 1
            self._one_timer("every line is delivered")


def _writes(edit):
    """An edit in a few words, for messages and the trace."""
    return "(%d,%d,..%s) %s" % (edit.l, edit.c, edit.d[-2:], " ".join(
        "%s.%s=%s" % (w.item[:5], w.field, w.value_bytes.decode("utf-8", "replace")[:40])
        for w in edit.writes))
