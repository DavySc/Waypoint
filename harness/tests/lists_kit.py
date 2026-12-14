"""What the tests of tasks, steps and lists share.

Every test takes the class of the reference, so that the planted bugs at
the end of each file can be run through the same tests (STYLE.md TEST-5),
and so that each test also runs on the reference with a folder
(storage.py)."""

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import write_line
from harness.reference.storage import App
from harness.tests.storage_kit import ID, OTHER, Device, valid_lines

MONDAY = "2026-12-07"
TUESDAY = "2026-12-08"
WEDNESDAY = "2026-12-09"
THURSDAY = "2026-12-10"
SUNDAY = "2026-12-13"


def install(new=Install, day=MONDAY):
    """An install at nine in the morning of `day`."""
    now = (items.to_date(day) - items.FIRST_DAY).days * 86_400_000 + 9 * 3_600_000
    if issubclass(new, App):
        device = Device(new)
        device.clock.jump_to(now)
        return device.start()
    return new(ID, FakeClock(now_ms=now), FakeRandom(3))


def log(a):
    """The bytes of the own log."""
    return bytes(a._own_log()) if isinstance(a, App) else bytes(a.log)


def count(a):
    """The number of edits the install has made."""
    return len(valid_lines(log(a)))


def last(a):
    """The writes of the newest edit in the own log."""
    return [(w.item, w.field, w.value) for w in valid_lines(log(a))[-1].writes]


def wrote(a, now, c, writes):
    """True when the newest line of the own log is exactly this edit,
    byte for byte (1.12 step 4)."""
    return log(a).endswith(write_line(now, c, ID, writes)) and \
        valid_lines(log(a))[-1].stamp == (now, c, ID)


def raw(a, item, field, value):
    """Deliver a line from another install that writes any value, allowed
    or not, one millisecond later.  It wins the field."""
    a.clock.advance(1)
    line = write_line(a.now(), 0, OTHER, [(item, field, value)])
    if isinstance(a, App):
        a.disk.folders[a.folder_path].files.setdefault(OTHER + ".log", bytearray()).extend(line)
        a.read_pass()
    else:
        assert a.apply_line(line)
    assert a.entry(item, field) == (a.now(), 0, OTHER)


def tid(n):
    return "t%016x" % n


def sid(n):
    return "s%016x" % n


def task(a, n, text="x", day=None, part=None):
    """Create the task with id number `n`, one millisecond later."""
    a.clock.advance(1)
    a.rng.force(n.to_bytes(8, "big"))
    assert a.create_task(text, day, part) == tid(n)
    return tid(n)


def step(a, n, of, text="s"):
    """Create the step with id number `n` on a task, one millisecond later."""
    a.clock.advance(1)
    a.rng.force(n.to_bytes(8, "big"))
    assert a.create_step(of, text) == sid(n)
    return sid(n)


def later(a, action, *args):
    """A user action one millisecond later."""
    a.clock.advance(1)
    return action(*args)


def shown_groups(todo_list):
    """The groups of a To-do list (4.1) that hold a task: the priority
    groups are always there, empty ones too."""
    return [(heading, tasks) for heading, tasks in todo_list if tasks]
