"""What the storage tests share: a device made of the four fakes."""

from harness.fakes.interfaces import (
    FakeClock, FakeDisk, FakePrivateStorage, FakeRandom)
from harness.reference.line import Invalid, parse_line, write_line
from harness.reference.merge import fold
from harness.reference.storage import App

ID = "00000000000000aa"
OTHER = "00000000000000bb"
THIRD = "00000000000000cc"
TASK = "t0000000000000001"


class Device:
    """One device.  `start()` runs the app on it as a new process."""

    def __init__(self, new_app=App, install_id=ID, seed=1):
        self.clock = FakeClock()
        self.rng = FakeRandom(seed)
        if install_id is not None:
            self.rng.force(bytes.fromhex(install_id))
        self.private = FakePrivateStorage()
        self.disk = FakeDisk()
        self.new_app = new_app
        self.app = None

    def start(self):
        """The process before this one, if any, has ended."""
        self.private.release_lock()
        self.app = self.new_app(self.clock, self.rng, self.private, self.disk)
        return self.app

    @property
    def folder(self):
        return self.disk.folders[self.private.get("folder").decode("utf-8")]

    def own(self):
        """The bytes of the own log; none when it is not in the folder."""
        return bytes(self.folder.files.get(self.app.own, b""))


def watched(new_app):
    """The app, noting the "now" of each last step of a read pass."""
    class Watched(new_app):
        def after_read_pass(self, now):
            self.passes().append(now)
            super().after_read_pass(now)

        def passes(self):
            return self.__dict__.setdefault("_passes", [])
    return Watched


def line(l, c, d, field, value, item=TASK):
    """A valid line with one write."""
    return write_line(l, c, d, [(item, field, value)])


def has(app, field, item=TASK):
    """True when the cache has an entry for the field.  (For fields no
    item has, which `value` cannot be asked for.)"""
    return (item, field) in app.cache()


def shown(app):
    """The cache in a form that can be compared: the stamp and the value
    bytes of every field."""
    return {key: (edit.stamp, write.value_bytes)
            for key, (edit, write) in app.cache().items()}


def valid_lines(data):
    """The edits of the valid lines in the bytes of a log (1.3)."""
    out = []
    for raw in bytes(data).split(b"\n")[:-1]:
        try:
            out.append(parse_line(raw + b"\n"))
        except Invalid:
            pass
    return out


def folded(edits):
    """What a cache that has read exactly these edits holds (1.5)."""
    return {key: (edit.stamp, write.value_bytes)
            for key, (edit, write) in fold(edits).items()}
