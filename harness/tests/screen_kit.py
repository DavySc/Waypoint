"""What the tests of "usually", fields, views and the screen share."""

from harness.reference.line import LIMIT, write_line
from harness.reference.storage import App
from harness.tests.lists_kit import task
from harness.tests.storage_kit import ID, OTHER

M = 60_000                              # one minute
DAY = 86_400_000


def deliver(a, line, name=OTHER + ".log"):
    """A line reaches the install: through its folder and a read pass
    when it has one."""
    if isinstance(a, App):
        a.disk.folders[a.folder_path].files.setdefault(name, bytearray()).extend(line)
        a.read_pass()
    else:
        assert a.apply_line(line)
        a.refresh()


def sample(a, n, title, minutes):
    """A done task with id number `n` on the To-do list, timed for this
    many minutes and ticked at the end of them."""
    t = task(a, n, title)
    a.start_timer(t)
    a.clock.advance(minutes * M)
    a.tick(t)
    assert a.measured_minutes(t) == minutes and a.value(t, "done") == a.now()
    return t


def stop_edits(a):
    """From now on every edit stops at step 3 of 1.12: a line with `c` at
    the limit and an `l` the clock does not reach."""
    deliver(a, write_line(a.now() + 1000 * DAY, LIMIT - 1, OTHER, [("x", "y", 1)]))


def fall_behind(a):
    """The next edit of an app stops at step 2 of 1.12: a line of another
    device with this install id has reached the own log."""
    folder = a.disk.folders[a.folder_path]
    folder.files[a.own].extend(write_line(a.now(), 0, ID, [("x", "y", a.now())]))


def texts(a, t):
    """The texts of a card as plain strings."""
    return [x["text"] for x in a.card_texts(t)]


def undo_line(a, task, text):
    """An undo line of 7.5 as the screen gives it: with the stamp of its
    slot (7.1), which a tap on its "Undo" reports back (0.1)."""
    field = "place" if text.startswith("Moved") else "deleted"
    return {"task": task, "text": text, "stamp": list(a._slots()[task, field][2])}


def bare(note):
    """The opened note without its lines of 8.6 (tests of 8.5 alone)."""
    return None if note is None else {k: v for k, v in note.items() if k != "lines"}
