"""The reference for items, actions and day fit, on examples from SPEC.md."""

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference import items
from harness.reference.install import Install

MONDAY = "2026-12-07"
TUESDAY = "2026-12-08"


def install(day=MONDAY):
    days = (items.to_date(day) - items.FIRST_DAY).days
    return Install("00000000000000aa", FakeClock(now_ms=days * 86_400_000), FakeRandom(3))


def test_minutes_text():
    # covers: 0.4
    assert [items.minutes_text(n) for n in (0, 59, 60, 61, 120, 1440)] == \
        ["0 min", "59 min", "1 h", "1 h 1", "2 h", "24 h"]


def test_days():
    # covers: 0.1
    assert items.to_date("2026-02-30") is None
    assert items.to_date("1969-12-31") is None
    assert items.to_date("2026-2-03") is None
    assert items.to_date("20261207") is None
    assert items.to_date(20261207) is None
    assert items.weekday(MONDAY) == "Monday"
    assert items.day_after("2024-02-28") == "2024-02-29"
    assert items.day_after("9999-12-31") is None
    assert [items.part_of(s) for s in (0, 719, 720, 1079, 1080, 1439)] == [1, 1, 2, 2, 3, 3]


def test_entered_text_and_clean_title():
    # covers: 0.3, 3.1
    assert items.entered_text("a\tb\nc\x7f\x9fd\ud800e") == "a b c  de"
    assert items.clean_title("  　x y  ") == "x y"
    assert items.clean_title("a" * 199 + " " + "b") == "a" * 199
    assert items.clean_title("   ") == ""


def test_allowed_values():
    # covers: 1.6, 2.1, 2.3, 2.4, 2.5
    t = "t" + "0" * 16
    ok = {"day": MONDAY, "part": 2, "start": 720, "at": 5}
    assert items.allowed(t, "place", ok)
    assert items.allowed(t, "place", dict(ok, part=0, start=None))
    assert not items.allowed(t, "place", dict(ok, part=1))
    assert not items.allowed(t, "place", dict(ok, extra=1))
    assert not items.allowed(t, "place", {k: v for k, v in ok.items() if k != "at"})
    assert not items.allowed(t, "place", dict(ok, day="2026-02-30"))
    assert not items.allowed(t, "len", 1441) and not items.allowed(t, "len", True)
    assert not items.allowed(t, "title", " x") and not items.allowed(t, "title", "")
    assert not items.allowed(t, "title", "x" * 201) and items.allowed(t, "title", "x" * 200)
    assert not items.allowed(t, "icon", "star") and items.allowed(t, "icon", "people")
    g = "g" + "0" * 16
    seg = {"task": t, "by": "0" * 16, "start": 1, "end": 2}
    assert items.allowed(g, "seg", seg) and not items.allowed(g, "seg", dict(seg, end=1))
    assert not items.allowed(g, "seg", None)
    assert not items.allowed("settings", "budget", [480] * 6)
    assert items.kind_of("t" + "0" * 15) is None and items.kind_of("x" + "0" * 16) is None


def test_a_value_that_is_not_allowed_shows_the_default():
    # covers: 1.6, 2.6
    a = install()
    task = a.create_task("  Write report ")
    assert a.value(task, "title") == "Write report" and a.visible(task)
    a.edit(a.now() + 1, [(task, "len", 5000), (task, "title", " bad")])
    assert a.value(task, "len") == 0
    assert a.value(task, "title") == "" and not a.visible(task)
    assert a.create_task(" \t ") is None


def test_an_edit_that_changes_nothing_writes_nothing():
    # covers: 1.12
    a = install()
    task = a.create_task("x")
    size = len(a.log)
    a.set_length(task, 0)
    a.untick(task)
    a.put_on_todo(task)
    assert len(a.log) == size
    a.set_length(task, 9999)
    assert a.value(task, "len") == 1440


def test_put_and_start():
    # covers: 3.6, 3.7
    a = install()
    task = a.create_task("x", MONDAY, 0)
    at = a.value(task, "place")["at"]
    a.clock.advance(5)
    a.set_start(task, 600)
    assert a.value(task, "place") == {"day": MONDAY, "part": 1, "start": 600, "at": at}
    a.put_on_day(task, TUESDAY, 1)
    assert a.value(task, "place") == {"day": TUESDAY, "part": 1, "start": 600, "at": at + 5}
    a.put_on_day(task, TUESDAY, 2)
    assert a.value(task, "place")["start"] is None
    a.put_on_todo(task)
    a.set_start(task, 600)
    assert a.value(task, "place") is None


def test_day_line_and_panel_texts():
    # covers: 5.2, 5.3, 5.4, 5.5
    a = install()
    for index in range(7):
        a.clock.advance(1)
        a.change_budget(index, 60)
    assert a.day_line(MONDAY) == ("1 h free", False)
    big = a.create_task("big", MONDAY, 0)
    small = a.create_task("small", MONDAY, 0)
    a.set_length(big, 60)
    assert a.day_line(MONDAY) == ("Fits exactly", False)
    assert a.offers(MONDAY) == []
    a.set_length(small, 30)
    assert a.day_line(MONDAY) == ("30 min over", True)
    got = a.offers(MONDAY)
    assert [(o["task"], o["first"], o["first_amber"], o["second"], o["blue"]) for o in got] == [
        (big, "Monday then has 30 min free", False, None, True),
        (small, "Monday then fits exactly", False, None, True)]
    other = a.create_task("other", TUESDAY, 0)
    a.set_length(other, 45)
    got = {o["task"]: o for o in a.offers(MONDAY)}
    assert got[big]["second"] == "Tuesday would be 45 min over" and not got[big]["blue"]
    assert got[small]["second"] == "Tuesday would be 15 min over"
    assert [o["task"] for o in a.offers(MONDAY)] == [big, small]
    assert a.offers(TUESDAY) == []
    a.set_length(small, 100)
    a.set_length(big, 20)
    first = {o["task"]: o for o in a.offers(MONDAY)}[big]
    assert (first["first"], first["first_amber"]) == ("Monday is still 40 min over", True)
    a.clock.advance(86_400_000)
    assert a.offers(MONDAY) == []           # a day before today offers nothing
