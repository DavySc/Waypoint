"""What the checks compute for themselves from a set of lines.

A `fold` here is what harness.reference.merge.fold returns for the lines
an install has read: {(item, field): (edit, write)}.  Every function reads
a fold and nothing else, so no answer of the implementation under test is
trusted for it.  The tables of allowed values (SPEC.md section 2) come
from harness.reference.items.
"""

import re

from harness.reference import items

MINUTE = 60_000
UNDO_FIELDS = ("place", "len", "deleted")


def rank(edit, write):
    """The order of 1.5: stamp, then the bytes of the value."""
    return (edit.l, edit.c, edit.d.encode("ascii"), write.value_bytes)


def add_line(fold, edit):
    """Apply one more edit to a fold, in place (1.5)."""
    for write in edit.writes:
        key = (write.item, write.field)
        if key not in fold or rank(edit, write) > rank(*fold[key]):
            fold[key] = (edit, write)


def shown(fold):
    """A fold in the form the implementation reports its cache in."""
    return {key: (edit.stamp, write.value_bytes) for key, (edit, write) in fold.items()}


def eff(fold, item, field):
    """The effective value (1.6)."""
    entry = fold.get((item, field))
    if entry is not None and items.allowed(item, field, entry[1].value):
        return entry[1].value
    return items.default(item, field)


def task_ids(fold):
    return sorted({item for item, _ in fold if items.kind_of(item) == "t"})


def step_ids(fold):
    return sorted({item for item, _ in fold if items.kind_of(item) == "s"})


def visible(fold, task):
    """2.6."""
    return (items.kind_of(task) == "t" and eff(fold, task, "title") != ""
            and not eff(fold, task, "deleted"))


def done(fold, task):
    return eff(fold, task, "done") if items.kind_of(task) == "t" else None


def length(fold, task):
    return eff(fold, task, "len") if items.kind_of(task) == "t" else 0


def own_run(fold, install_id):
    return eff(fold, "r" + install_id, "run")


def day_of(place):
    return None if place is None else place["day"]


def tasks_on(fold, day):
    out = []
    for task in task_ids(fold):
        place = eff(fold, task, "place")
        if place is not None and place["day"] == day and visible(fold, task):
            out.append(task)
    return out


def free(fold, day):
    """5.1."""
    budget = eff(fold, "settings", "budget")[items.to_date(day).weekday()]
    return budget - sum(eff(fold, t, "len") for t in tasks_on(fold, day))


def day_line(fold, day):
    """5.2: (text, amber)."""
    n = free(fold, day)
    if n > 0:
        return items.minutes_text(n) + " free", False
    if n == 0:
        return "Fits exactly", False
    return items.minutes_text(-n) + " over", True


_MINUTES = re.compile(r"(?:(\d+) min|(\d+) h(?: (\d+))?)")


def minutes_of(text):
    """The number a text of 0.4 stands for."""
    m = _MINUTES.fullmatch(text)
    if m is None:
        raise ValueError("not a number of minutes: %r" % (text,))
    if m.group(1) is not None:
        return int(m.group(1))
    return int(m.group(2)) * 60 + int(m.group(3) or 0)


def free_of_line(line):
    """Free minutes as a day line (5.2) shows them."""
    text, _ = line
    if text == "Fits exactly":
        return 0
    if text.endswith(" free"):
        return minutes_of(text[:-5])
    if text.endswith(" over"):
        return -minutes_of(text[:-5])
    raise ValueError("not a day line: %r" % (text,))


def offers(fold, day, today, install_id):
    """5.3, 5.4: {task: blue} for the tasks offered on a day."""
    after = items.day_after(day)
    if day < today or after is None or free(fold, day) >= 0:
        return {}
    run = own_run(fold, install_id)
    out = {}
    for task in tasks_on(fold, day):
        n = eff(fold, task, "len")
        if (eff(fold, task, "done") is not None or n == 0
                or eff(fold, task, "place")["start"] is not None
                or (run is not None and run["task"] == task)):
            continue
        out[task] = free(fold, day) + n >= 0 and free(fold, after) - n >= 0
    return out


def segments(fold):
    """Every segment (2.3)."""
    out = []
    for item, field in fold:
        if items.kind_of(item) == "g" and field == "seg":
            seg = eff(fold, item, "seg")
            if seg is not None:
                out.append(seg)
    return out


def last_end(fold, install_id):
    """E of 6.1: of the segments that are not typed (6.6)."""
    return max((s["end"] for s in segments(fold) if s["by"] == install_id and not s.get("typed")),
               default=0)


def newer_run(fold, install_id):
    """Rule 3 of 6.3: the run of another install that ends this install's
    timer, or None."""
    own = fold.get(("r" + install_id, "run"))
    if own is None:
        return None
    best = None
    for (item, field), (edit, write) in fold.items():
        if items.kind_of(item) != "r" or field != "run" or item == "r" + install_id:
            continue
        if eff(fold, item, "run") is None or not edit.stamp > own[0].stamp:
            continue
        key = (edit.stamp, write.value_bytes)
        if best is None or key > best[0]:
            best = (key, write.value)
    return None if best is None else best[1]


def threshold(fold, task):
    """T of 6.5."""
    n = length(fold, task)
    return max(2 * n, n + 30) if n > 0 else 120


def elapsed(run, now):
    return max(0, (now - run["start"]) // MINUTE)


def union_ms(intervals):
    """The total length of the union of [start, end) intervals (6.4)."""
    total, reached = 0, None
    for start, end in sorted(intervals):
        if reached is None or start > reached:
            total += end - start
            reached = end
        elif end > reached:
            total += end - reached
            reached = end
    return total

