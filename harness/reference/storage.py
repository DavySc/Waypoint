"""Reference for storage: SPEC.md section 1, 3.10 and the first three
sentences of 10.1, on the fake interfaces.

`App` is an `Install` whose own log is a file in a folder and whose cache
lives in app-private storage.  Making the object is starting the app
(1.8); a restart is making it again on the same fakes.  After every call
look at `exit`: when it is not None the app has ended and the object does
nothing more.

The cache of this reference (1.5, 1.9) is the list of the valid lines read
since it was last empty, with `pos` and `head` per log, the install id it
was built for and the damaged-line count N.  Everything shown is
recomputed from that list (HARNESS.md layer 3).

A change to the cache is one transaction: `_transaction()` first, which
raises when the transaction fails, then the change, which cannot fail.
"""

import re

from harness.fakes.interfaces import CacheError, FolderError
from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import Invalid, crc32, parse_line

# Values of `App.exit`.
ALREADY_RUNNING = "already running"         # 1.13; nothing is shown
NO_LOCAL_DATA = "Cannot open local data"    # 1.9
RESTART = "restart"                         # 3.10 step 3

CANNOT_USE = "Cannot use this folder"       # 3.10
BANNER = "Folder unavailable"               # 1.10
CLOCK_WARNING = "A device clock looks wrong"    # 1.14

_LOG = re.compile(r"[0-9a-f]{16}.*\.log", re.DOTALL)
_INSTALL_ID = re.compile(rb"[0-9a-f]{16}")
_OWN_NAME = re.compile(r"[0-9a-f]{16}\.log")    # 1.15: a log that is no copy


def is_log(name):
    """1.1: the name starts with 16 lowercase hex digits and ends with .log."""
    return _LOG.fullmatch(name) is not None


def by_name(names):
    """Names in ascending order of their UTF-8 bytes (0.3)."""
    return sorted(names, key=lambda name: name.encode("utf-8"))


def resume_passes(data, pos, head):
    """The resume test of 1.7 on the bytes of a log."""
    return len(data) >= pos and crc32(data[:pos]) == head


class Cache:
    """What the reference keeps as its cache."""

    def __init__(self, install_id):
        self.install_id = install_id    # the install it was built for (1.9)
        self.damaged = 0                # N of 1.9
        self.lines = []                 # the valid lines read, as Edits
        self.logs = {}                  # log name -> (pos, head) (1.7)

    def empty(self):
        # 1.9: "A cache is empty when it holds no entry and no log's
        # `pos` above 0."
        return not self.lines and all(pos == 0 for pos, _ in self.logs.values())


class App(Install):
    def __init__(self, clock, rng, private, disk):
        """Start-up (1.8, 10.1)."""
        self.private = private
        self.disk = disk
        self.exit = None
        self.unavailable = False        # "Folder unavailable" mode (1.10)
        self.store = None               # the cache this process has open
        self._in_last_step = False
        self._due = None
        self._fresh = False             # the cache was deleted or found missing
                                        # and no read pass has read a log
                                        # since (1.9)
        self._rebuilding = False        # the read pass in progress rebuilds it
        self.conflicts = 0              # 1.15: copies among the logs the last pass listed
        if not private.take_lock():                         # 1.13
            super().__init__(None, clock, rng, private)
            self.exit = ALREADY_RUNNING
            return
        stored = private.get("install id")
        path = private.get("folder")
        if stored is None or _INSTALL_ID.fullmatch(stored) is None:
            # 10.1: a start that finds no install id is a first run,
            # whatever else is stored.  1.2: a stored id that is not 16
            # lowercase hex digits counts as none (an empty value too).
            # It generates the id (1.2) and stores the path of the
            # default folder in place of any stored path.
            stored = rng.bytes(8).hex().encode("ascii")
            private.put("install id", stored)
            path = None
        super().__init__(stored.decode("ascii"), clock, rng, private)
        self.log = None                 # the own log is a file in the folder
        self.own = self.id + ".log"
        if path is None:
            # 10.1: a start that finds an install id and no folder path
            # uses the default folder too and stores its path.
            path = private.default_folder.encode("utf-8")
            private.put("folder", path)
        self.folder_path = path.decode("utf-8")
        if not self._open_cache() and not self._new_cache():
            self.exit = NO_LOCAL_DATA
            return
        self._open_folder()

    def clone(self):
        raise NotImplementedError(
            "an App is copied by starting another on copies of its fakes")

    def apply_line(self, line):
        raise NotImplementedError("a line reaches an App through its folder")

    # ---- the cache (1.9) -------------------------------------------------

    def _use(self, store):
        self.store = store
        self.edits = store.lines
        self._folded = (-1, {})         # nothing folded from this list yet

    def _open_cache(self):
        """Use the cache in app-private storage.  False when 1.9 says it
        must be deleted: missing, unreadable or built for another id."""
        try:
            store = self.private.open_cache()
        except CacheError:
            return False
        if store is None or store.install_id != self.id:
            return False
        self._use(store)
        return True

    def _new_cache(self):
        """Delete the cache and start an empty one (1.9).  False when that
        fails."""
        self.private.delete_cache()
        store = Cache(self.id)
        try:
            self.private.commit_cache()
        except CacheError:
            return False
        self.private.cache = store
        self._use(store)
        self._fresh = True
        return True

    def _transaction(self):
        """The start of a cache transaction.  Raises CacheError when it
        fails.  1.9: "The cache is found missing only when the app starts
        (a cache deleted while the app runs is noticed at the next
        start)": a cache deleted behind the running app is not a failed
        transaction; this process goes on with the cache it has open, as
        an open SQLite connection does with a file that was unlinked."""
        self.private.commit_cache()

    def _rebuild(self):
        """1.9 after a failed transaction: the cache is deleted and a read
        pass, run at once, rebuilds it from empty."""
        if not self._new_cache():
            self.exit = NO_LOCAL_DATA
            return
        self._read_pass()

    def _rebuild_at_the_next_attempt(self):
        """1.9 in "Folder unavailable" mode: the cache is deleted, and the
        read pass of the next attempt (1.10) is the rebuild."""
        if not self._new_cache():
            self.exit = NO_LOCAL_DATA

    # ---- start-up, repair and read pass (1.7, 1.8) -----------------------

    def _folder(self):
        return self.disk.folder(self.folder_path)

    def _open_folder(self):
        """The start-up steps of 1.8 from "create the default folder" on.
        This is also the attempt of 1.10: it stops at its first step that
        fails."""
        if self.folder_path == self.private.default_folder \
                and not self.disk.exists(self.folder_path):         # 1.1
            try:
                self.disk.create(self.folder_path)
            except FolderError:
                self.unavailable = True
                return
        if not self._repair():
            self.unavailable = True
            return
        self._read_pass()

    def _repair(self):
        """Repair the own log (1.8).  False when it failed."""
        try:
            folder = self._folder()
            folder.create(self.own)     # open for appending; create if missing
            size = folder.size(self.own)
            if size > 0 and folder.read(self.own, size - 1, 1) != b"\n":
                folder.append(self.own, b"\n")
                folder.flush(self.own)
        except FolderError:
            return False
        return True

    def _read_pass(self):
        """One read pass (1.7) with its last step (1.8)."""
        now = self.now()
        # 1.9: the read pass that rebuilds the cache is "the first read
        # pass that reads a log after the cache was deleted or found
        # missing, its last step included", whenever it runs.  A pass
        # that stops before it has read a log (1.10) is not that pass.
        self._rebuilding = False
        try:
            complete = self._read_logs()
        except CacheError:
            # 1.9: a cache error in the read pass that rebuilds the cache
            # ends the app.  Any other pass that meets one ends here,
            # without its last step, and the rebuild is a new read pass
            # with its own "now", run at once.  In "Folder unavailable"
            # mode it is not run at once: the attempt stops here, the
            # mode stays (1.10), and the read pass of the next attempt is
            # the rebuild.
            if self._rebuilding:
                self.exit = NO_LOCAL_DATA
            elif self.unavailable:
                self._rebuild_at_the_next_attempt()
            else:
                self._rebuild()
            return
        if not complete:
            self.unavailable = True                                 # 1.10
            return
        self.unavailable = False        # 1.10: before the pass's last step
        self._in_last_step = True
        self.after_read_pass(now)
        self._in_last_step = False
        if self.exit is None:
            self._run_due()

    def _read_logs(self):
        """Process the logs in the order of 1.7.  False when the pass
        stopped: the folder cannot be listed or an own-id log cannot be
        read (1.10)."""
        try:
            folder = self._folder()
            logs = [name for name in folder.list() if is_log(name)]
        except FolderError:
            return False
        # 1.15: the logs whose name is not exactly <16 hex>.log, among the
        # files of the most recent pass that could list the folder.
        self.conflicts = sum(1 for name in logs if _OWN_NAME.fullmatch(name) is None)
        own_id = [n for n in logs if n.startswith(self.id) and n != self.own]
        rest = [n for n in logs if not n.startswith(self.id)]
        order = [n for n in logs if n == self.own] + by_name(own_id) + by_name(rest)
        counting = self.store.empty()                               # 1.9
        if counting and self.store.damaged != 0:
            self._transaction()
            self.store.damaged = 0
        for name in order:
            try:
                data = folder.read(name, 0, folder.size(name))
            except FolderError:
                if name.startswith(self.id):
                    return False
                continue                # left for the next pass
            if self._fresh:             # 1.9: this pass reads a log
                self._fresh, self._rebuilding = False, True
            self._read_log(name, data, counting)
        return True

    def _read_log(self, name, data, counting):
        """Process one log from its `pos` (1.7).  `data` is all its bytes."""
        pos, head = self.store.logs.get(name, (0, 0))
        if not resume_passes(data, pos, head):
            self._transaction()
            self.store.logs[name] = (0, 0)
            pos = 0
        while b"\n" in data[pos:]:      # bytes after the last \n are no line
            end = data.index(b"\n", pos) + 1
            try:
                edit = parse_line(data[pos:end])
            except Invalid:
                edit = None
            self._transaction()
            if edit is not None:
                self.store.lines.append(edit)
            elif counting:
                self.store.damaged += 1
            self.store.logs[name] = (end, crc32(data[:end]))
            pos = end

    def _after_this(self, what):
        """Something to run as soon as the current action or read pass has
        ended (1.12 step 2).  Outside the last step of a read pass the
        caller of edit() does nothing more for its action, so that is now."""
        self._due = what
        if not self._in_last_step:
            self._run_due()

    def _run_due(self):
        due, self._due = self._due, None
        if due == "catch up":           # "repair" and "read pass" of 1.8
            if self._repair():
                self._read_pass()
            else:
                self.unavailable = True
        elif due == "rebuild":
            self._rebuild()

    def read_pass(self):
        """A file in the folder has changed (1.8).  In "Folder unavailable"
        mode no read pass runs except the attempts, "also when a file in
        the folder changes" (1.10)."""
        if self.exit is None and not self.unavailable:
            self._read_pass()
        self.refresh()

    def thirty_seconds_passed(self):
        """30 seconds have passed since the last read pass ended (1.8) or, in
        "Folder unavailable" mode, since the mode was entered or since its
        last attempt (1.10)."""
        if self.exit is not None:
            return
        if self.unavailable:
            self._open_folder()
        else:
            self._read_pass()
        self.refresh()

    # ---- making an edit (1.12) -------------------------------------------

    def _own_log(self):
        """All bytes of the own log; b"" when it is not in the folder
        (1.12 step 2); None when that cannot be found out."""
        try:
            folder = self._folder()
            if self.own not in folder.list():
                return b""
            return folder.read(self.own, 0, folder.size(self.own))
        except FolderError:
            return None

    def edit(self, now, writes):
        """Make one edit (1.12), all six steps.  Returns (outcome, stamp,
        writes kept) as Install.edit does.  More outcomes, each with no
        stamp and no writes kept:
          "disabled"  no edit is made in "Folder unavailable" mode (1.10)
          "behind"    step 2: the own log is not caught up
          "failed"    step 5: the append or the flush failed
          "rebuilt"   step 6: the transaction failed and 1.9 applied
        After "behind" and "rebuilt" a read pass has run before this
        returns, unless the edit was made in the last step of a read pass:
        then it runs when that pass has ended.  After "rebuilt" look at
        `exit`: the app has ended when the edit was made in the last step
        of the pass that rebuilds the cache."""
        if self.exit is not None or self.unavailable:
            return "disabled", None, []
        cache = self.cache()
        kept = self._kept(cache, writes)                                # step 1
        if not kept:
            return "dropped", None, []
        log = self._own_log()                                           # step 2
        pos, head = self.store.logs.get(self.own, (0, 0))
        # Step 2: "an own log that is in the folder and cannot be read
        # does not pass".
        if log is None or not resume_passes(log, pos, head) or pos != len(log):
            self._after_this("catch up")
            return "behind", None, []
        stamp, line = self._stamped(cache, now, kept)                   # steps 3, 4
        if stamp is None:
            return "refused", None, []
        try:                                                            # step 5
            folder = self._folder()
            folder.create(self.own)
            folder.append(self.own, line)
            folder.flush(self.own)
        except FolderError:
            self.unavailable = True
            return "failed", None, []
        try:                                                            # step 6
            self._transaction()
        except CacheError:
            # 1.9: an edit made in the last step of a pass is rebuilt "as
            # soon as that pass has ended"; in the last step of the pass
            # that rebuilds the cache ("its last step included") the app
            # exits instead.
            if self._in_last_step and self._rebuilding:
                self.exit = NO_LOCAL_DATA
            else:
                self._after_this("rebuild")
            return "rebuilt", None, []
        self.store.lines.append(parse_line(line))
        self.store.logs[self.own] = (pos + len(line), crc32(log + line))
        return "written", stamp, kept

    # ---- Settings (1.9, 1.10, 1.14, 3.10) --------------------------------

    def banner(self):
        """1.10."""
        return BANNER if self.unavailable else None

    def damaged_text(self):
        """The Settings line of 1.9, or None when it is not shown."""
        n = self.store.damaged
        if n == 0:
            return None
        return "1 damaged line skipped" if n == 1 else "%d damaged lines skipped" % n

    def conflict_text(self):
        """The Settings line of 1.15 on conflict copies, or None."""
        n = self.conflicts
        if n == 0:
            return None
        return "1 conflict copy in the folder" if n == 1 \
            else "%d conflict copies in the folder" % n

    def _question(self, run, now):
        """6.5, 1.10: in "Folder unavailable" mode "the question of 6.5
        is not shown", so none of its three controls is there to use."""
        return self.exit is None and not self.unavailable \
            and super()._question(run, now)

    def clock_warning(self):
        """The Settings line of 1.14, or None when it is not shown."""
        return CLOCK_WARNING if self.newest_lc()[0] - self.now() > 600000 else None

    def _copy_name(self, target, there, name, data, now):
        """3.10 step 2: the name under which a log with these bytes is
        copied into the new folder, whose file names are `there`; None
        when the new folder has it already."""
        if name not in there:
            return name
        try:
            if target.read(name, 0, target.size(name)) == data:
                return None
        except FolderError:
            pass                        # counts as having different bytes
        k = 0
        while "%s.from-%d-%d.log" % (name[:16], now, k) in there:
            k += 1
        return "%s.from-%d-%d.log" % (name[:16], now, k)

    def change_folder(self, path):
        """3.10.  Returns RESTART, and then `exit` is RESTART too, or
        CANNOT_USE."""
        if self.exit is not None:
            return None
        # Step 1: `F` is the folder in use when "its absolute path equals
        # the stored path, compared as text".
        if path == self.folder_path:                                    # step 1
            return None
        now = self.now()
        try:
            target = self.disk.folder(path)
            there = set(target.list())
            if not target.can_write():
                return CANNOT_USE
        except FolderError:
            return CANNOT_USE
        try:                                                            # step 2
            source = self._folder()
            logs = by_name(name for name in source.list() if is_log(name))
        except FolderError:
            logs = []                   # nothing is copied
        for name in logs:
            # Step 2: "a log is read whole before its copy is written";
            # one that cannot be read to its end is left out and nothing
            # of it is written.  The copy is made with create, append and
            # flush (HARNESS.md layer 1).
            try:
                data = source.read(name, 0, source.size(name))
            except FolderError:
                continue                # left out
            to_name = self._copy_name(target, there, name, data, now)
            if to_name is None:
                continue
            try:
                target.create(to_name)
                target.append(to_name, data)
                target.flush(to_name)
            except FolderError:
                return CANNOT_USE
            there.add(to_name)
        self.private.put("folder", path.encode("utf-8"))               # step 3
        try:
            self._transaction()
            self.store.logs.clear()
        except CacheError:
            # 1.9: the cache is deleted; the read pass of the restart
            # rebuilds it.
            self.private.delete_cache()
        self.exit = RESTART
        return RESTART
