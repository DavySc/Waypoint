"""Fake versions of the four interfaces the core is given (HARNESS.md layer 1).

The core has no clock, folder, randomness or app-private storage of its own.
Tests and the simulator hand it these fakes instead of the real ones.  Each
fake is deterministic, and each can be told to fail in the ways HARNESS.md
layer 4 lists.
"""

import random


class FolderError(Exception):
    """A folder call failed, as a real one can."""


class CacheError(Exception):
    """A cache call failed, as a real database call can."""


class Died(Exception):
    """The app's process died inside this call.  Nothing of the app runs
    after it: a test lets it pass through, drops the app object and starts
    a new one on the same fakes."""


class FakeClock:
    """Time in milliseconds since 1970 UTC, and the offset to local time."""

    def __init__(self, now_ms=1_800_000_000_000, utc_offset_min=0):
        self.now_ms = now_ms
        self.utc_offset_min = utc_offset_min

    def clone(self):
        return FakeClock(self.now_ms, self.utc_offset_min)

    def now(self):
        return self.now_ms

    def local_day(self):
        """Days since 1970-01-01 in local time."""
        return (self.now_ms + self.utc_offset_min * 60_000) // 86_400_000

    def today_start(self):
        """The start of today (SPEC 0.1): when the local date began, in
        milliseconds since 1970 UTC."""
        return self.local_day() * 86_400_000 - self.utc_offset_min * 60_000

    def advance(self, ms):
        if ms < 0:
            raise ValueError("advance() only goes forward; use jump_to()")
        self.now_ms += ms

    def jump_to(self, now_ms):
        """Set the clock to any time, forward or back."""
        self.now_ms = now_ms


class FakeRandom:
    """Random bytes from a seed, so that a run can be repeated."""

    def __init__(self, seed=0):
        self._rng = random.Random(seed)
        self.forced = []

    def clone(self):
        other = FakeRandom()
        other._rng.setstate(self._rng.getstate())
        other.forced = list(self.forced)
        return other

    def force(self, data):
        """Make the next call return these bytes (to give two installs one id)."""
        self.forced.append(bytes(data))

    def bytes(self, n):
        if self.forced:
            data = self.forced.pop(0)
            if len(data) != n:
                raise ValueError("forced bytes have the wrong length")
            return data
        return self._rng.randbytes(n)


class FakePrivateStorage:
    """App-private storage: small named values, the one-instance lock, the
    path of the default folder, and the cache.

    `cache` is whatever the implementation keeps as its local database;
    None when there is none.  Faults:
      cache_unreadable = True   the cache is there and cannot be opened
      fail_cache = n            the next n cache transactions fail
      fail_cache_after = k      before that, k transactions still succeed
    """

    def __init__(self):
        self.values = {}
        self.locked = False
        self.default_folder = "/private/logs"
        self.cache = None
        self.cache_unreadable = False
        self.fail_cache = 0
        self.fail_cache_after = 0

    def open_cache(self):
        """The cache as it was left, or None when there is none."""
        if self.cache_unreadable:
            raise CacheError("cannot open the cache")
        return self.cache

    def commit_cache(self):
        """The implementation calls this as it commits a cache transaction;
        when it raises, the transaction has changed nothing."""
        if self.fail_cache > 0 and self.fail_cache_after > 0:
            self.fail_cache_after -= 1
        elif self.fail_cache > 0:
            self.fail_cache -= 1
            raise CacheError("cache transaction failed")

    def delete_cache(self):
        self.cache = None
        self.cache_unreadable = False

    def clone(self):
        other = FakePrivateStorage()
        other.values = dict(self.values)
        other.locked = self.locked
        return other

    def get(self, key):
        return self.values.get(key)

    def put(self, key, value):
        self.values[key] = bytes(value)

    def delete(self, key):
        self.values.pop(key, None)

    def take_lock(self):
        """True if the lock was free and is now held."""
        if self.locked:
            return False
        self.locked = True
        return True

    def release_lock(self):
        self.locked = False


class FakeFolder:
    """One install's view of the shared folder: file name to bytes.

    Faults are set as attributes and stay until cleared:
      available = False       every call fails
      read_only = True        the write test, create and append fail
      unreadable = {names}    read of these files fails
      unreadable_from = {name: k}   read of the file fails when it asks
                              for a byte at offset k or after it
      unopenable = {names}    these files cannot be opened at all: create
                              (which opens for appending), size, read,
                              append and flush fail; list still names them
      fail_append = n         the next n appends fail, writing nothing
      fail_flush = n          the next n flushes fail
      tear_append = k         the next append writes only its first k bytes,
                              then fails (a short write)
      die_in_append = k       the next append writes only its first k bytes
                              (k < 0: all but the last -k), then the app dies
      die_after_flush = True  the next flush succeeds, then the app dies

    The power going off is `power_cut()`: every byte the app appended and
    did not flush is lost (what the sync tool wrote is on disk).
    """

    def __init__(self):
        self.files = {}
        self.available = True
        self.read_only = False
        self.unreadable = set()
        self.unreadable_from = {}
        self.fail_append = 0
        self.fail_flush = 0
        self.tear_append = None
        self.unopenable = set()
        self.die_in_append = None
        self.die_after_flush = False
        self.flushed = {}
        self.unflushed = {}             # name -> its length before the first
                                        # append not yet flushed
        self.excused = {}               # name -> the length up to which its
                                        # unflushed bytes come from an append
                                        # or flush that failed, or from an
                                        # app that died while appending

    def _check(self, name=None):
        if not self.available:
            raise FolderError("folder unavailable")
        if name in self.unopenable:
            raise FolderError("cannot open: " + name)

    def list(self):
        self._check()
        return sorted(self.files)

    def can_write(self):
        self._check()
        return not self.read_only

    def create(self, name):
        self._check(name)
        if self.read_only:
            raise FolderError("folder is read-only")
        self.files.setdefault(name, bytearray())

    def size(self, name):
        self._check(name)
        if name not in self.files:
            raise FolderError("no such file: " + name)
        return len(self.files[name])

    def read(self, name, offset, length):
        self._check(name)
        if name not in self.files:
            raise FolderError("no such file: " + name)
        if name in self.unreadable:
            raise FolderError("cannot read: " + name)
        if name in self.unreadable_from and length > 0 \
                and offset + length > self.unreadable_from[name]:
            raise FolderError("cannot read to its end: " + name)
        return bytes(self.files[name][offset:offset + length])

    def append(self, name, data):
        self._check(name)
        if self.read_only:
            raise FolderError("folder is read-only")
        if name not in self.files:
            raise FolderError("no such file: " + name)
        if not data:
            # waypoint.h: an append of 0 bytes writes nothing and cannot
            # fail part-way; the C fakes (cb_append) agree.  No fault is used.
            return
        if self.fail_append > 0:
            self.fail_append -= 1
            raise FolderError("append failed")
        if self.tear_append is not None:
            k, self.tear_append = self.tear_append, None
            self._write(name, data[:k])
            self.excused[name] = len(self.files[name])
            raise FolderError("append torn after %d bytes" % k)
        if self.die_in_append is not None:
            k, self.die_in_append = self.die_in_append, None
            self._write(name, data[:k])
            self.excused[name] = len(self.files[name])
            raise Died("during an append")
        self._write(name, data)

    def _write(self, name, data):
        if data:
            self.unflushed.setdefault(name, len(self.files[name]))
        self.files[name] += data

    def flush(self, name):
        self._check(name)
        if self.fail_flush > 0:
            self.fail_flush -= 1
            self.excused[name] = len(self.files[name])
            raise FolderError("flush failed")
        self.flushed[name] = len(self.files[name])
        self.unflushed.pop(name, None)
        self.excused.pop(name, None)
        if self.die_after_flush:
            self.die_after_flush = False
            raise Died("after a flush")

    # What the sync tool and the disk do behind the app's back.

    def deliver(self, name, data):
        """The sync tool puts this content in place of the file."""
        self.files[name] = bytearray(data)
        self.unflushed.pop(name, None)
        self.excused.pop(name, None)

    def remove(self, name):
        self.files.pop(name, None)
        self.unflushed.pop(name, None)
        self.excused.pop(name, None)

    def power_cut(self):
        """The power goes off: what the app appended and did not flush is
        not on disk."""
        for name, length in self.unflushed.items():
            if name in self.files:
                del self.files[name][length:]
        self.unflushed.clear()
        self.excused.clear()

    def not_flushed(self):
        """{name: the bytes appended and not flushed that no failure
        excuses}: what an app between two calls must not leave."""
        out = {}
        for name, length in self.unflushed.items():
            data = bytes(self.files.get(name, b""))[max(length, self.excused.get(name, 0)):]
            if data:
                out[name] = data
        return out

    def damage(self, name, offset, byte):
        self.files[name][offset] = byte


class FakeDisk:
    """The folders one device can reach: absolute path to FakeFolder.

    A path that is not in `folders` does not exist.  Fault:
      fail_create = True      creating a folder fails
    """

    def __init__(self):
        self.folders = {}
        self.fail_create = False

    def exists(self, path):
        return path in self.folders

    def folder(self, path):
        if path not in self.folders:
            raise FolderError("no such folder: " + path)
        return self.folders[path]

    def create(self, path):
        """Create the folder, empty, if it does not exist."""
        if self.fail_create:
            raise FolderError("cannot create: " + path)
        self.folders.setdefault(path, FakeFolder())
