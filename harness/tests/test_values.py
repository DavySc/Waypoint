"""Minutes, characters, white space and the fields of a step on the
reference: SPEC.md 0.2, 0.5 and 2.2.

The tests take what they test (the class of the reference, or one
function of it), so that the planted bugs at the end can be run through
them (STYLE.md TEST-5).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.line import LIMIT, Number, parse_line, write_line
from harness.reference.merge import fold
from harness.reference.storage import App
from harness.tests.lists_kit import MONDAY, install, raw, sid, step, task, tid

# The code points with the Unicode White_Space property (PropList.txt),
# written out here a second time on purpose.
WHITE = ([0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x0020, 0x0085, 0x00A0, 0x1680]
         + [0x2000, 0x2001, 0x2002, 0x2003, 0x2004, 0x2005, 0x2006, 0x2007,
            0x2008, 0x2009, 0x200A]
         + [0x2028, 0x2029, 0x202F, 0x205F, 0x3000])
ASTRAL = "\U0001F600"           # one code point; two UTF-16 units; four bytes


# ---- 0.2 -------------------------------------------------------------------

def test_minutes_are_whole_integers(new=Install):
    # covers: 0.2
    a = install(new)
    t = task(a, 1)
    for field in ("len", "kept"):
        for bad in (Number("30.0"), Number("30.5"), Number("3e1"), Number("-0"),
                    "30", True, None, [30], -1, 1441):
            raw(a, t, field, bad)
            assert a.value(t, field) == 0, (field, bad)
        for good in (30, 1440, 0, 1):
            raw(a, t, field, good)
            assert a.value(t, field) == good
    for bad in (Number("60.0"), Number("6e1"), "60", 1441, -1):
        raw(a, "settings", "budget", [60] * 6 + [bad])
        assert a.value("settings", "budget") == [480] * 7
        raw(a, "settings", "budget", [60] * 7)
        assert a.value("settings", "budget") == [60] * 7


def test_a_time_of_day_is_0_to_1439(new=Install):
    # covers: 0.2
    a = install(new)
    t = task(a, 1)
    at = {"day": MONDAY, "part": 0, "start": None, "at": 1}
    raw(a, t, "place", at)
    for start, part in ((0, 1), (719, 1), (720, 2), (1079, 2), (1080, 3), (1439, 3)):
        place = dict(at, start=start, part=part)
        raw(a, t, "place", place)
        assert a.value(t, "place") == place
        raw(a, t, "place", at)
    for start in (1440, -1, 2000, Number("600.0"), Number("6e2"), "600", True):
        for part in (0, 1, 2, 3):
            raw(a, t, "place", dict(at, start=start, part=part))
            assert a.value(t, "place") is None, (start, part)
            raw(a, t, "place", at)


# ---- 0.5 -------------------------------------------------------------------

def test_white_space_is_the_unicode_property(clean=items.clean_title):
    # covers: 0.5
    white = set(WHITE)
    assert len(white) == 25
    for cp in range(0x110000):
        if 0xD800 <= cp <= 0xDFFF:
            continue
        ch = chr(cp)
        want = "x" if cp in white else ch + "x" + ch
        assert clean(ch + "x" + ch) == want, hex(cp)
    # White space inside a title stays.
    assert clean("　a  b ") == "a  b"


def test_white_space_in_an_allowed_title(allowed=items.allowed):
    # covers: 0.5
    white = set(WHITE)
    for cp in list(range(0x3100)) + [0xFEFF, 0x1F600]:
        ch = chr(cp)
        for item in (tid(1), sid(1)):
            assert allowed(item, "title", ch + "x") == (cp not in white), hex(cp)
            assert allowed(item, "title", "x" + ch) == (cp not in white), hex(cp)
            assert allowed(item, "title", "x" + ch + "x")


def test_a_character_is_a_code_point(new=Install):
    # covers: 0.5
    a = install(new)
    # 3.1 counts code points: not UTF-16 units and not bytes.
    t = task(a, 1, ASTRAL * 201)
    assert a.value(t, "title") == ASTRAL * 200
    u = task(a, 2, "é" * 200)
    assert a.value(u, "title") == "é" * 200
    s = step(a, 3, t, ASTRAL * 150 + " " * 49 + "ab")
    assert a.value(s, "title") == ASTRAL * 150 + " " * 49 + "a"
    # So does the limit of 2.1 and 2.2.
    for item in (t, s):
        raw(a, item, "title", ASTRAL * 201)
        assert a.value(item, "title") == ""
        raw(a, item, "title", ASTRAL * 200)
        assert a.value(item, "title") == ASTRAL * 200
        raw(a, item, "title", "é" * 100 + "x")      # 201 code points
        assert a.value(item, "title") == ""


def _edit(c, value):
    return parse_line(write_line(1, c, "000000000000000a", [("t", "f", value)]))


def test_a_prefix_is_the_smaller_byte_string(fold=fold):
    # covers: 0.5
    # 1.5 compares the bytes of the value's JSON text last.
    for small, big in ((1, 10), (10, 100), (12, 123)):
        low, high = _edit(0, small), _edit(0, big)
        assert high.writes[0].value_bytes.startswith(low.writes[0].value_bytes)
        for order in ([low, high], [high, low]):
            assert fold(order)[("t", "f")][0] is high, (small, big)
    # Not by length: a longer string with a smaller first byte is smaller.
    low, high = _edit(0, 100), _edit(0, 9)
    for order in ([low, high], [high, low]):
        assert fold(order)[("t", "f")][0] is high


# ---- 2.2 -------------------------------------------------------------------

def test_step_defaults(new=Install):
    # covers: 2.2
    a = install(new)
    s = sid(7)
    assert [a.value(s, f) for f in ("task", "title", "icon", "pos", "done", "deleted")] == \
        ["", "", "task", 0, False, False]
    assert sorted(items.FIELDS["s"]) == ["deleted", "done", "icon", "pos", "task", "title"]


def test_step_allowed_values(new=Install):
    # covers: 2.2
    a = install(new)
    s = sid(7)
    cases = {
        "task": (["", "x", tid(1), "t1", ASTRAL, " a "],
                 [None, 1, True, ["t"], {"task": "t"}], ""),
        "title": (["x", "a b", "x" * 200, ASTRAL],
                  ["", " x", "x ", " x", "x　", "x" * 201, 1, None, True, ["x"]], ""),
        # D-I-1: as the icon of a task (2.1, 10.6).
        "icon": (list(items.ICONS),
                 ["", "Task", "TASK", " task", "task ", "bogus", "tasks", None, 1, True,
                  ["task"], {"icon": "task"}], "task"),
        "pos": ([0, 1, 5, LIMIT - 1],
                [-1, LIMIT, LIMIT + 1, Number("1.0"), Number("1e3"), Number("-0"),
                 "1", True, False, None, [1]], 0),
        "done": ([True, False], [1, 0, "true", None, [], Number("1.0")], False),
        "deleted": ([True, False], [1, 0, "true", None, [], Number("1.0")], False),
    }
    for field, (good, bad, default) in cases.items():
        for value in good:
            raw(a, s, field, value)
            assert a.value(s, field) == value and type(a.value(s, field)) is type(value)
            # A value that is not allowed stays in the cache and the
            # default is what is read (1.6).
            for other in bad:
                raw(a, s, field, other)
                got = a.value(s, field)
                assert got == default and type(got) is type(default), (field, other)
                raw(a, s, field, value)


def test_only_s_and_16_hex_is_a_step(new=Install):
    # covers: 2.2
    a = install(new)
    t = task(a, 1)
    good = step(a, 2, t)
    for other in ("s" + "0" * 15, "s" + "0" * 17, "S" + "0" * 16, "s" + "0" * 15 + "A",
                  "s" + "0" * 15 + "g", "x" + "0" * 16, "s", ""):
        assert items.kind_of(other) is None
        for field, value in (("task", t), ("title", "y"), ("pos", 1)):
            raw(a, other, field, value)
    assert items.kind_of("s0123456789abcdef") == "s"
    assert a.steps(t) == [good] and a.step_ids() == [good]


# ---- on the reference with a folder ----------------------------------------

ON_THE_APP = [test_minutes_are_whole_integers, test_a_time_of_day_is_0_to_1439,
              test_a_character_is_a_code_point, test_step_defaults,
              test_step_allowed_values, test_only_s_and_16_hex_is_a_step]


@pytest.mark.parametrize("test", ON_THE_APP, ids=[t.__name__ for t in ON_THE_APP])
def test_on_the_app(test):
    # covers: 0.2, 0.5, 2.2
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

def reads(wanted_field, ok, as_value=lambda raw_value: raw_value, kinds="ts"):
    """An Install that also takes a raw value `ok` accepts for a field."""
    class Lenient(Install):
        def value(self, item, field):
            entry = self.cache().get((item, field))
            if (entry is not None and field == wanted_field
                    and items.kind_of(item) in tuple(kinds) + ("settings",)
                    and not items.allowed(item, field, entry[1].value)
                    and ok(entry[1].value)):
                return as_value(entry[1].value)
            return super().value(item, field)
    return Lenient


def _number(v):
    return isinstance(v, Number)


def _place_with(test):
    return lambda v: (isinstance(v, dict) and set(v) == {"day", "part", "start", "at"}
                      and test(v["start"], v["part"]))


MinutesWithAFraction = reads("len", _number, lambda v: int(float(v.text)))
KeptWithAFraction = reads("kept", _number, lambda v: int(float(v.text)))
MinutesAsText = reads("len", lambda v: isinstance(v, str) and v.isdigit(), int)
MinutesTrue = reads("len", lambda v: v is True, int)
BudgetWithAFraction = reads(
    "budget", lambda v: isinstance(v, list) and len(v) == 7 and any(map(_number, v)),
    lambda v: [int(float(x.text)) if _number(x) else x for x in v])
StartAt1440 = reads("place", _place_with(lambda s, p: s == 1440 and p == 3))
StartWithAFraction = reads("place", _place_with(lambda s, p: _number(s)))
StartBelowZero = reads("place", _place_with(lambda s, p: s == -1 and p == 1))

PosAt2To53 = reads("pos", lambda v: v == LIMIT)
PosBelowZero = reads("pos", lambda v: v == -1)
PosWithAFraction = reads("pos", _number, lambda v: int(float(v.text)))
PosFromABoolean = reads("pos", lambda v: v is True, int)
DoneFromANumber = reads("done", lambda v: v == 1, bool, kinds="s")
DeletedFromText = reads("deleted", lambda v: v == "true", bool, kinds="s")
StepTitleOf201 = reads("title", lambda v: isinstance(v, str) and len(v) == 201, kinds="s")
StepTitleWithSpaceAtTheEnd = reads("title", lambda v: v == "x ", kinds="s")
StepTaskNull = reads("task", lambda v: v is None, lambda v: "null")


class StepDefaultPosIsOne(Install):
    def value(self, item, field):
        if (item, field) not in self.cache() and field == "pos":
            return 1
        return super().value(item, field)


class StepDoneByDefault(Install):
    def value(self, item, field):
        if (item, field) not in self.cache() and items.kind_of(item) == "s" and field == "done":
            return True
        return super().value(item, field)


class AnyIdStartingWithSIsAStep(Install):
    def step_ids(self):
        return sorted({i for i, _ in self.cache() if i.startswith("s") and len(i) >= 16
                       and i != "settings"})

    def value(self, item, field):
        if items.kind_of(item) is None and item.startswith("s"):
            entry = self.cache().get((item, field))
            return entry[1].value if entry else items.FIELDS["s"][field][1]
        return super().value(item, field)


class TitleCountsUtf16Units(Install):
    def create_task(self, text, day=None, part=None, prio=0):
        units = text.encode("utf-16-le")
        if len(units) > 400:
            text = units[:400].decode("utf-16-le")
        return super().create_task(text, day, part, prio=prio)


class StepTitleCountsBytes(Install):
    def create_step(self, task, text):
        return super().create_step(task, text.encode()[:200].decode(errors="ignore"))


TitleLimitCountsAMarkWithItsLetter = reads(
    "title", lambda v: isinstance(v, str) and v == "e\u0301" * 100 + "x")


class AllowsShortTitlesOnly(Install):
    """Counts UTF-16 units in the limit of 2.1."""
    def value(self, item, field):
        got = super().value(item, field)
        if field == "title" and len(got.encode("utf-16-le")) > 400:
            return ""
        return got


def clean_ascii_only(text):
    text = text.strip(" \t\n\r\x0b\x0c")
    return text[:200].rstrip(" \t\n\r\x0b\x0c") if len(text) > 200 else text


def clean_like_python(text):
    text = text.strip()                 # also takes U+001C to U+001F
    return text[:200].rstrip() if len(text) > 200 else text


def clean_zero_width_too(text):
    return items.clean_title(text.strip("​﻿"))


def clean_the_front_only(text):
    cleaned = items.clean_title(text)
    return cleaned + text[text.index(cleaned) + len(cleaned):] if cleaned else cleaned


def allowed_ascii_only(item, field, value):
    if field == "title" and isinstance(value, str):
        return 1 <= len(value) <= 200 and value == value.strip(" \t\n\r\x0b\x0c")
    return items.allowed(item, field, value)


def allowed_with_no_break_space(item, field, value):
    if field == "title" and isinstance(value, str) and value[-1:] == " ":
        return True
    return items.allowed(item, field, value)


def fold_prefix_greater(edits):
    def rank(edit, write):
        return (edit.l, edit.c, edit.d, write.value_bytes.ljust(64, b"\xff"))
    cache = {}
    for edit in edits:
        for write in edit.writes:
            key = (write.item, write.field)
            if key not in cache or rank(edit, write) > rank(*cache[key]):
                cache[key] = (edit, write)
    return cache


def fold_first_read_wins(edits):
    return fold(edits[:1])


def fold_longer_greater(edits):
    def rank(edit, write):
        return (edit.l, edit.c, edit.d, len(write.value_bytes), write.value_bytes)
    cache = {}
    for edit in edits:
        for write in edit.writes:
            key = (write.item, write.field)
            if key not in cache or rank(edit, write) > rank(*cache[key]):
                cache[key] = (edit, write)
    return cache


for _name, _made in list(globals().items()):
    if isinstance(_made, type) and _made.__name__ == "Lenient":
        _made.__name__ = _name

PLANTED = [
    (MinutesWithAFraction, test_minutes_are_whole_integers),
    (KeptWithAFraction, test_minutes_are_whole_integers),
    (MinutesAsText, test_minutes_are_whole_integers),
    (MinutesTrue, test_minutes_are_whole_integers),
    (BudgetWithAFraction, test_minutes_are_whole_integers),
    (StartAt1440, test_a_time_of_day_is_0_to_1439),
    (StartWithAFraction, test_a_time_of_day_is_0_to_1439),
    (StartBelowZero, test_a_time_of_day_is_0_to_1439),
    (clean_ascii_only, test_white_space_is_the_unicode_property),
    (clean_like_python, test_white_space_is_the_unicode_property),
    (clean_zero_width_too, test_white_space_is_the_unicode_property),
    (clean_the_front_only, test_white_space_is_the_unicode_property),
    (allowed_ascii_only, test_white_space_in_an_allowed_title),
    (allowed_with_no_break_space, test_white_space_in_an_allowed_title),
    (TitleCountsUtf16Units, test_a_character_is_a_code_point),
    (StepTitleCountsBytes, test_a_character_is_a_code_point),
    (AllowsShortTitlesOnly, test_a_character_is_a_code_point),
    (TitleLimitCountsAMarkWithItsLetter, test_a_character_is_a_code_point),
    (fold_prefix_greater, test_a_prefix_is_the_smaller_byte_string),
    (fold_longer_greater, test_a_prefix_is_the_smaller_byte_string),
    (fold_first_read_wins, test_a_prefix_is_the_smaller_byte_string),
    (StepDefaultPosIsOne, test_step_defaults),
    (StepDoneByDefault, test_step_defaults),
    (PosAt2To53, test_step_allowed_values),
    (PosBelowZero, test_step_allowed_values),
    (PosWithAFraction, test_step_allowed_values),
    (PosFromABoolean, test_step_allowed_values),
    (DoneFromANumber, test_step_allowed_values),
    (DeletedFromText, test_step_allowed_values),
    (StepTitleOf201, test_step_allowed_values),
    (StepTitleWithSpaceAtTheEnd, test_step_allowed_values),
    (StepTaskNull, test_step_allowed_values),
    (AnyIdStartingWithSIsAStep, test_only_s_and_16_hex_is_a_step),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 0.2, 0.5, 2.2
    with pytest.raises(AssertionError):
        test(planted)
