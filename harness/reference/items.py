"""Reference for items and their fields: SPEC.md 0.1-0.5, section 2 (2.5a too), 3.1."""

import calendar
import functools
import datetime
import re

from harness.reference.line import HEX16, LIMIT

ICONS = ("task", "code", "cards", "ask", "run", "home", "mail", "phone",
         "shop", "book", "health", "people")                        # 10.6
WEEKDAYS = ("Monday", "Tuesday", "Wednesday", "Thursday", "Friday",
            "Saturday", "Sunday")
FIRST_DAY = datetime.date(1970, 1, 1)
LAST_DAY = datetime.date(9999, 12, 31)

# The Unicode White_Space property (0.5).
WHITE_SPACE = frozenset(
    [0x20, 0x85, 0xA0, 0x1680, 0x2028, 0x2029, 0x202F, 0x205F, 0x3000]
    + list(range(0x09, 0x0E)) + list(range(0x2000, 0x200B)))

_DAY = re.compile(r"[0-9]{4}-[0-9]{2}-[0-9]{2}")
_KIND = re.compile(r"([tsgrd])[0-9a-f]{16}")


def is_int(v, low, high):
    """An integer of 0.6 with low <= v < high."""
    return isinstance(v, int) and not isinstance(v, bool) and low <= v < high


def is_time(v):
    return is_int(v, 0, LIMIT)


def to_date(day):
    """The date a day string names, or None if it is not a day (section 2)."""
    if not isinstance(day, str) or not _DAY.fullmatch(day):
        return None
    try:
        date = datetime.date(int(day[:4]), int(day[5:7]), int(day[8:]))
    except ValueError:
        return None
    return date if date >= FIRST_DAY else None


def to_day(date):
    return "%04d-%02d-%02d" % (date.year, date.month, date.day)


def weekday(day):
    return WEEKDAYS[to_date(day).weekday()]


def day_after(day):
    """The next calendar day, or None after 9999-12-31."""
    date = to_date(day)
    return None if date == LAST_DAY else to_day(date + datetime.timedelta(days=1))


def part_of(start):
    return 1 if start < 720 else 2 if start < 1080 else 3


def day_of(place):
    """The `day` of a `place` value (2.1), None for the To-do list."""
    return None if place is None else place["day"]


def minutes_text(n):
    """N as text (0.4)."""
    if n < 60:
        return "%d min" % n
    if n % 60 == 0:
        return "%d h" % (n // 60)
    return "%d h %d" % (n // 60, n % 60)


def entered_text(text):
    """Text as it enters the app (0.3): "turned into a sequence of Unicode
    scalar values" (a high surrogate directly followed by a low one, as
    UTF-16 and JNI's modified UTF-8 carry a character past U+FFFF, is
    that character); "an unpaired surrogate is dropped"."""
    out = []
    i = 0
    while i < len(text):
        cp = ord(text[i])
        i += 1
        if 0xD800 <= cp <= 0xDBFF and i < len(text) and 0xDC00 <= ord(text[i]) <= 0xDFFF:
            cp = 0x10000 + ((cp - 0xD800) << 10) + (ord(text[i]) - 0xDC00)
            i += 1
        elif 0xD800 <= cp <= 0xDFFF:
            continue
        out.append(" " if cp < 0x20 or 0x7F <= cp <= 0x9F else chr(cp))
    return "".join(out)


def _strip(text):
    start, end = 0, len(text)
    while start < end and ord(text[start]) in WHITE_SPACE:
        start += 1
    while end > start and ord(text[end - 1]) in WHITE_SPACE:
        end -= 1
    return text[start:end]


def clean_title(text):
    """3.1."""
    text = _strip(text)
    if len(text) > 200:
        text = _strip(text[:200])
    return text


def _is_title(v):
    return isinstance(v, str) and 1 <= len(v) <= 200 and _strip(v) == v


def _is_place(v):
    if v is None:
        return True
    if not isinstance(v, dict) or set(v) != {"day", "part", "start", "at"}:
        return False
    if to_date(v["day"]) is None or not is_int(v["part"], 0, 4) or not is_time(v["at"]):
        return False
    if v["start"] is None:
        return True
    return is_int(v["start"], 0, 1440) and v["part"] == part_of(v["start"])


def _is_seg(v):
    """2.3: the four members, or the same with a fifth, `"typed": true`."""
    if isinstance(v, dict) and set(v) == {"task", "by", "start", "end", "typed"}:
        if v["typed"] is not True:
            return False
        v = {k: v[k] for k in ("task", "by", "start", "end")}
    return (isinstance(v, dict) and set(v) == {"task", "by", "start", "end"}
            and isinstance(v["task"], str)
            and isinstance(v["by"], str) and bool(HEX16.fullmatch(v["by"]))
            and is_time(v["start"]) and is_time(v["end"]) and v["end"] > v["start"])


def _is_run(v):
    return v is None or (isinstance(v, dict) and set(v) == {"task", "start"}
                         and isinstance(v["task"], str) and is_time(v["start"]))


def _is_budget(v):
    return isinstance(v, list) and len(v) == 7 and all(is_int(x, 0, 1441) for x in v)


def _is_bool(v):
    return isinstance(v, bool)


REPEATS = ("day", "weekday", "week", "month")                       # 2.1, 3.13


def _is_repeat(v):
    return v is None or (isinstance(v, dict) and set(v) == {"every", "until"}
                         and v["every"] in REPEATS
                         and (v["until"] is None or to_date(v["until"]) is not None))


def _is_occ(v):
    return v is None or (isinstance(v, dict) and set(v) == {"task", "day"}
                         and isinstance(v["task"], str) and kind_of(v["task"]) == "t"
                         and to_date(v["day"]) is not None)


# kind -> field -> (allowed, default)
FIELDS = {
    "t": {
        "title": (_is_title, ""),
        "created": (is_time, 0),
        "icon": (lambda v: isinstance(v, str) and v in ICONS, "task"),
        "prio": (lambda v: is_int(v, 0, 4), 0),
        "place": (_is_place, None),
        "pos": (is_time, 0),
        "len": (lambda v: is_int(v, 0, 1441), 0),
        "done": (lambda v: v is None or is_time(v), None),
        "kept": (lambda v: is_int(v, 0, 1441), 0),
        "deleted": (_is_bool, False),
        "repeat": (_is_repeat, None),
        "occ": (_is_occ, None),
    },
    "s": {
        "task": (lambda v: isinstance(v, str), ""),
        "title": (_is_title, ""),
        "icon": (lambda v: isinstance(v, str) and v in ICONS, "task"),
        "pos": (is_time, 0),
        "done": (_is_bool, False),
        "deleted": (_is_bool, False),
    },
    "g": {"seg": (_is_seg, None)},
    "r": {"run": (_is_run, None)},
    "settings": {"budget": (_is_budget, [480] * 7)},
    "d": {"name": (_is_title, "")},                                   # 2.5a
}


@functools.lru_cache(maxsize=65536)
def kind_of(item):
    """'t', 's', 'g', 'r', 'd', 'settings', or None for an item that is never used."""
    if item == "settings":
        return "settings"
    m = _KIND.fullmatch(item)
    return m.group(1) if m else None


# 2.1: a field of a task named by a step id is that step's tick on an
# occurrence (2.7).
_TICK = (_is_bool, False)


def _field(item, field):
    kind = kind_of(item)
    if kind == "t" and kind_of(field) == "s":
        return _TICK
    return FIELDS[kind][field]


def default(item, field):
    return _field(item, field)[1]


def allowed(item, field, value):
    return _field(item, field)[0](value)


# ---- repeating tasks (2.7) --------------------------------------------------

_OCC = {}                       # occ_id -> (series, day): the inverse of a pure function


def occ_id(series, day):
    """2.7: occ(S, R), the id of the occurrence of series S on day R."""
    h = 0xcbf29ce484222325
    for b in (series + day).encode():
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    task = "t%016x" % h
    _OCC[task] = (series, day)
    return task


def occ_known(task):
    """(S, R) for an id that occ_id gave, else None.  The reference knows
    an occurrence that has no entry by its id once it has computed it (a
    day asked for, 4.2); the rule book's "it is that occurrence also while
    the cache has no entry for it"."""
    return _OCC.get(task)


def rule_day(repeat, first, day):
    """2.7: True when `day` is a rule day of a series with `repeat` and
    first day `first`."""
    if day < first or (repeat["until"] is not None and day > repeat["until"]):
        return False
    if day == first:
        return True
    date, start = to_date(day), to_date(first)
    every = repeat["every"]
    if every == "day":
        return True
    if every == "weekday":
        return date.weekday() < 5
    if every == "week":
        return date.weekday() == start.weekday()
    last = calendar.monthrange(date.year, date.month)[1]      # 9999-12 too
    return date.day == min(start.day, last)
