"""Fake versions of the four interfaces the core is given (HARNESS.md layer 1).

The core has no clock, folder, randomness or app-private storage of its own.
Tests and the simulator hand it these fakes instead of the real ones.  Each
fake is deterministic, and each can be told to fail in the ways HARNESS.md
layer 4 lists.
"""

import random


class FolderError(Exception):
    """A folder call failed, as a real one can."""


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
    """App-private storage: small named values, and the one-instance lock."""

    def __init__(self):
        self.values = {}
        self.locked = False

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
      fail_append = n         the next n appends fail, writing nothing
      fail_flush = n          the next n flushes fail
      tear_append = k         the next append writes only its first k bytes,
                              then fails (the app died during the append)
    """

    def __init__(self):
        self.files = {}
        self.available = True
        self.read_only = False
        self.unreadable = set()
        self.fail_append = 0
        self.fail_flush = 0
        self.tear_append = None
        self.flushed = {}

    def _check(self):
        if not self.available:
            raise FolderError("folder unavailable")

    def list(self):
        self._check()
        return sorted(self.files)

    def can_write(self):
        self._check()
        return not self.read_only

    def create(self, name):
        self._check()
        if self.read_only:
            raise FolderError("folder is read-only")
        self.files.setdefault(name, bytearray())

    def size(self, name):
        self._check()
        if name not in self.files:
            raise FolderError("no such file: " + name)
        return len(self.files[name])

    def read(self, name, offset, length):
        self._check()
        if name not in self.files:
            raise FolderError("no such file: " + name)
        if name in self.unreadable:
            raise FolderError("cannot read: " + name)
        return bytes(self.files[name][offset:offset + length])

    def append(self, name, data):
        self._check()
        if self.read_only:
            raise FolderError("folder is read-only")
        if name not in self.files:
            raise FolderError("no such file: " + name)
        if self.fail_append > 0:
            self.fail_append -= 1
            raise FolderError("append failed")
        if self.tear_append is not None:
            k, self.tear_append = self.tear_append, None
            self.files[name] += data[:k]
            raise FolderError("append torn after %d bytes" % k)
        self.files[name] += data

    def flush(self, name):
        self._check()
        if self.fail_flush > 0:
            self.fail_flush -= 1
            raise FolderError("flush failed")
        self.flushed[name] = len(self.files[name])

    def copy_to(self, name, other):
        """Copy one file into another folder, replacing it there."""
        self._check()
        other._check()
        if name in self.unreadable:
            raise FolderError("cannot read: " + name)
        if other.read_only:
            raise FolderError("folder is read-only")
        other.files[name] = bytearray(self.files[name])

    # What the sync tool and the disk do behind the app's back.

    def deliver(self, name, data):
        """The sync tool puts this content in place of the file."""
        self.files[name] = bytearray(data)

    def remove(self, name):
        self.files.pop(name, None)

    def damage(self, name, offset, byte):
        self.files[name][offset] = byte
