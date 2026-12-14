""""Usually" on the reference: SPEC.md section 8 and the sentence of 10.4
about the note.

Every test takes the class of the reference, so that the planted bugs at
the end can be run through the same tests (STYLE.md TEST-5).
"""

import unicodedata

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.storage import App
from harness.reference.usually import (
    AMBER, GREY, UNICODE_VERSION, round_usual, simple_lower, title_key)
from harness.tests.lists_kit import MONDAY, TUESDAY, count, install, last, later, raw, task, tid
from harness.tests.screen_kit import M, bare, fall_behind, sample, stop_edits, texts


def usual(colour, n="30 min"):
    return {"text": "usually " + n, "colour": colour, "tappable": True}


GUESS = {"text": "guess", "colour": GREY, "tappable": False}


def with_samples(new, minutes, length=0, title="Report"):
    """An install with done tasks like "Report" that took these minutes
    (ticked in this order), and the task X, on Monday morning, with this
    length."""
    a = install(new)
    for n, m in enumerate(minutes):
        sample(a, 100 + n, title, m)
    x = task(a, 1, "Report", MONDAY, 1)
    if length:
        later(a, a.set_length, x, length)
    return a, x


# ---- 8.1 -------------------------------------------------------------------

SAME_KEY = [
    ("Write Report", "write report"),
    ("é", "é"),                      # NFC
    ("Å", "å"),                       # NFC, then lowercase
    ("a  b", "a b"),
    ("a  　 b", "a b"),           # one run of white space
    ("a\u0085b", "a b"),
    ("a  b", "a b"),
    ("İstanbul", "istanbul"),              # the simple mapping of U+0130
    ("ΟΔΟΣ", "οδοσ"),   # no final sigma
    ("STRAẞE", "straße"),
    ("ǅ", "ǆ"),
]
OTHER_KEY = [
    ("a b", "ab"),
    ("a b", "a  c"),
    ("straße", "strasse"),                 # lowercase is not case folding
    ("οδος", "οδοσ"),
    ("a​b", "a b"),                        # U+200B is not white space
    ("a\x1cb", "a b"),                          # nor is U+001C
    ("ﬁ", "fi"),                           # NFC is not NFKC
    ("é", "e"),
    ("é", "e"),
]


def test_title_key(new=Install):
    # covers: 8.1, 0.5
    a = install(new)
    n = 0
    for one, two in SAME_KEY + OTHER_KEY:
        n += 2
        raw(a, tid(n), "title", one)
        raw(a, tid(n + 1), "title", two)
        assert a.value(tid(n), "title") == one and a.value(tid(n + 1), "title") == two
        same = a.key(tid(n)) == a.key(tid(n + 1))
        assert same == ((one, two) in SAME_KEY), (one, two)
    raw(a, tid(1), "title", "Write  the  RÉPORT")
    assert a.key(tid(1)) == "write the réport"
    # The key is computed, never stored or synced.
    assert all(field in items.FIELDS["t"] for item, field in a.cache() if item == tid(1))
    assert count(a) == 0


def test_the_reference_runs_on_unicode_15_1(version=None):
    # covers: 8.1
    # The case mapping and normalisation of 8.1 come from Python's
    # unicodedata; the reference is written for Unicode 15.1 (Python 3.13).
    assert (version or unicodedata.unidata_version) == UNICODE_VERSION == "15.1.0"


def test_another_unicode_version_is_noticed():
    with pytest.raises(AssertionError):
        test_the_reference_runs_on_unicode_15_1("15.0.0")


def test_title_key_function():
    # covers: 8.1, 0.5
    for one, two in SAME_KEY:
        assert title_key(one) == title_key(two), (one, two)
    for one, two in OTHER_KEY:
        assert title_key(one) != title_key(two), (one, two)
    assert title_key("") == ""
    # Every code point of the White_Space property, and no other, is
    # white space (0.5); the list is that of Unicode 15.1.
    test_the_reference_runs_on_unicode_15_1()
    white = [cp for cp in range(0x110000) if not 0xD800 <= cp <= 0xDFFF
             and title_key("a%sb" % chr(cp)) == "a b"]
    assert white == sorted(items.WHITE_SPACE) and len(white) == 25
    # The simple lowercase mapping is one code point for one code point.
    for cp in range(0x110000):
        if not 0xD800 <= cp <= 0xDFFF:
            assert len(simple_lower(chr(cp))) == 1
    assert simple_lower("İ") == "i" and simple_lower("Σ") == "σ"


# ---- 8.2 -------------------------------------------------------------------

def test_samples(new=Install):
    # covers: 8.2
    a = install(new)
    x = task(a, 1, "Report")
    s = [sample(a, 10 + n, "report", m) for n, m in enumerate((10, 20, 30, 40))]
    # By `done` descending; the first three.
    assert a.samples(x) == [s[3], s[2], s[1]] and a.usually(x) == 30
    # Not like this.
    sample(a, 20, "Report 2", 50)
    # Not done.
    undone = task(a, 21, "REPORT")
    a.start_timer(undone)
    a.clock.advance(50 * M)
    a.stop_timer()
    assert a.measured_minutes(undone) == 50
    # Measured minutes below 1.
    quick = task(a, 22, "report")
    a.start_timer(quick)
    a.clock.advance(M - 1)
    a.tick(quick)
    never = task(a, 23, "report")
    later(a, a.tick, never)
    assert a.measured_minutes(quick) == a.measured_minutes(never) == 0
    assert a.samples(x) == [s[3], s[2], s[1]]
    # One minute is enough.
    one = sample(a, 24, "RePoRt", 1)
    assert a.samples(x) == [one, s[3], s[2]] and a.usually(x) == 30
    # Not visible.
    later(a, a.delete, one)
    assert a.samples(x) == [s[3], s[2], s[1]]
    raw(a, s[3], "title", "")
    assert a.samples(x) == [s[2], s[1], s[0]] and a.usually(x) == 20
    raw(a, s[3], "title", "REPORT")
    # Not the task itself, also when it is done and measured.
    a.clock.advance(1)
    a.start_timer(x)
    a.clock.advance(90 * M)
    a.tick(x)
    assert a.samples(x) == [s[3], s[2], s[1]]
    assert a.samples(s[3]) == [x, s[2], s[1]] and a.usually(s[3]) == 30
    # Equal `done`: by id, ascending.
    raw(a, s[1], "done", a.value(s[3], "done"))
    raw(a, s[0], "done", a.value(s[3], "done"))
    assert a.samples(x) == [s[0], s[1], s[3]] and a.usually(x) == 20
    # With two the greater; with fewer than two there is no "usually".
    later(a, a.untick, s[0])
    assert a.samples(x) == [s[1], s[3], s[2]] and a.usually(x) == 30
    later(a, a.untick, s[1])
    assert a.samples(x) == [s[3], s[2]] and a.usually(x) == 40
    later(a, a.untick, s[3])
    assert a.samples(x) == [s[2]] and a.usually(x) is None
    assert a.usually(tid(99)) is None


# ---- 8.3 -------------------------------------------------------------------

def test_usually_is_the_middle_sample_rounded(new=Install):
    # covers: 8.3
    for minutes, u in (((1, 1, 1), 5), ((2, 7, 90), 5), ((8, 8, 8), 10),
                       ((12, 300, 1), 10), ((13, 13, 600), 15), ((500, 22, 23), 25),
                       ((60, 10, 47), 45), ((48, 60, 10), 50), ((3, 1437, 1500), 1435),
                       ((1438, 1438, 2), 1440), ((1500, 1600, 5), 1440),
                       ((3000, 3000, 3000), 1440)):
        a, x = with_samples(new, minutes)
        assert a.usually(x) == u, minutes
    assert [round_usual(m) for m in (1, 7, 8, 12, 13, 1437, 1438, 9999)] == \
        [5, 5, 10, 10, 15, 1435, 1440, 1440]
    # Only the newest three count.
    a, x = with_samples(new, (10, 10, 30, 40, 50))
    assert a.usually(x) == 40


# ---- 8.4 -------------------------------------------------------------------

def test_note(new=Install):
    # covers: 8.4, 10.7
    a, x = with_samples(new, (30, 31, 29))
    assert a.usually(x) == 30
    # 3.2: created with len = U, so no note.
    assert a.note(x) is None and texts(a, x) == ["30 min"]
    # With no length, U is 10 or more away: the note (8.4).
    later(a, a.set_length, x, 0)
    assert a.note(x) == usual(AMBER) and texts(a, x) == ["usually 30 min"]
    for length, note in ((40, usual(AMBER)), (39, None), (30, None), (21, None),
                         (20, usual(AMBER)), (1, usual(AMBER)), (1440, usual(AMBER))):
        later(a, a.set_length, x, length)
        assert a.note(x) == note, length
        assert a.card_texts(x)[1:] == ([note] if note else []), length
    assert texts(a, x) == ["24 h", "usually 30 min"]
    assert a.card_line(x) == "24 h · usually 30 min"
    # `kept` = U: grey, still tappable.
    raw(a, x, "kept", 30)
    assert a.note(x) == usual(GREY) and a.card_texts(x)[1] == usual(GREY)
    raw(a, x, "kept", 1440)                     # the length is not what counts
    assert a.note(x) == usual(AMBER)
    raw(a, x, "kept", 31)
    assert a.note(x) == usual(AMBER)
    raw(a, x, "kept", "30")                     # not allowed: 0 (1.6)
    assert a.note(x) == usual(AMBER)
    # Not for a done task, nor for one that is not visible.
    later(a, a.tick, x)
    assert a.note(x) is None and texts(a, x) == ["24 h", "how long?"]
    later(a, a.untick, x)
    assert a.note(x) == usual(AMBER)
    later(a, a.delete, x)
    assert a.note(x) is None
    # No "usually": a guess, grey, not tappable.
    a, x = with_samples(new, (30,), length=45)
    assert a.note(x) == GUESS and a.card_texts(x)[1] == GUESS
    assert a.card_line(x) == "45 min · guess"
    later(a, a.set_length, x, 0)
    assert a.note(x) is None
    later(a, a.set_length, x, 1)
    assert a.note(x) == GUESS
    later(a, a.tick, x)
    assert a.note(x) is None
    # U as text (0.4).
    a, x = with_samples(new, (90, 88, 300), length=5)
    assert a.note(x) == usual(AMBER, "1 h 30")


def test_no_note_on_the_running_card(new=Install):
    # covers: 10.4, 8.4
    a, x = with_samples(new, (30, 31, 29), length=60)
    assert texts(a, x) == ["1 h", "usually 30 min"]
    later(a, a.start_timer, x)
    assert a.running_card() == x and texts(a, x) == ["Now · 1 h left"]
    assert a.card_note(x) is None
    later(a, a.stop_timer)
    assert texts(a, x) == ["1 h", "usually 30 min"]
    a, x = with_samples(new, (30,), length=60)
    later(a, a.start_timer, x)
    assert texts(a, x) == ["Now · 1 h left"]    # no "guess" either


# ---- 8.5 -------------------------------------------------------------------

def opened(new, length=60):
    a, x = with_samples(new, (30, 31, 29), length)
    later(a, a.press, "open_note", x)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 30 min",
                                  "keep": "Keep " + items.minutes_text(length), "minutes": 30}
    return a, x


def test_open_a_note(new=Install):
    # covers: 8.5, 10.2
    a, x = with_samples(new, (30, 31, 29), length=60)
    assert a.screen()["note"] is None
    # Only a tappable note opens: not a guess, not a task without a note.
    plain = task(a, 2, "Something else", MONDAY, 1)
    guess = task(a, 3, "Another thing", MONDAY, 1)
    later(a, a.set_length, guess, 20)
    assert a.note(guess) == GUESS
    for t in (plain, guess, tid(99)):
        later(a, a.press, "open_note", t)
        assert a.screen()["note"] is None
    later(a, a.press, "open_note", x)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 30 min", "keep": "Keep 1 h", "minutes": 30}
    # N is the U shown when the note was opened; N' is `len` at each moment.
    sample(a, 200, "report", 90)
    sample(a, 201, "report", 91)
    assert a.usually(x) == 90 and a.note(x) == usual(AMBER, "1 h 30")
    later(a, a.set_length, x, 75)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 30 min", "keep": "Keep 1 h 15", "minutes": 30}
    # A tap on the text of a note that is open does nothing: its N stays.
    later(a, a.press, "open_note", x)
    assert a.screen()["note"]["use"] == "Use 30 min"
    later(a, a.press, "close_note")
    assert a.screen()["note"] is None
    later(a, a.press, "open_note", x)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 1 h 30", "keep": "Keep 1 h 15", "minutes": 90}
    # Nothing of this is an edit.
    before = count(a)
    later(a, a.press, "close_note")
    later(a, a.press, "close_note")
    assert count(a) == before


def test_use_and_keep(new=Install):
    # covers: 8.5, 7.1
    a, x = opened(new)
    now, before = a.now() + 1, count(a)
    later(a, a.press, "use_usual")
    assert last(a) == [(x, "len", 30)] and count(a) == before + 1
    assert a.entry(x, "len")[0] == now and a.screen()["note"] is None
    # "Use N" is a change of `len` like any other: Undo is on offer.
    assert a.len_undo_line(x) == "Changed from 1 h · Undo"
    later(a, a.press, "use_usual")              # no note is open: nothing
    assert count(a) == before + 1

    a, x = opened(new)
    before = count(a)
    later(a, a.press, "keep_length")
    assert last(a) == [(x, "kept", 30)] and count(a) == before + 1
    assert a.screen()["note"] is None and a.value(x, "len") == 60
    assert a.note(x) == usual(GREY)
    # The grey note opens too; "Keep" then writes nothing and closes it.
    later(a, a.press, "open_note", x)
    assert a.screen()["note"]["use"] == "Use 30 min"
    later(a, a.press, "keep_length")
    assert count(a) == before + 1 and a.screen()["note"] is None

    # "Use N" writes the N of the opening, also when U has moved since;
    # with `len` already N the write is dropped and the note closes.
    a, x = opened(new, 90)
    sample(a, 200, "report", 62)
    sample(a, 201, "report", 61)
    assert a.usually(x) == 60
    later(a, a.set_length, x, 30)
    assert a.note(x) == usual(AMBER, "1 h") and a.screen()["note"]["use"] == "Use 30 min"
    before = count(a)
    later(a, a.press, "use_usual")
    assert count(a) == before and a.value(x, "len") == 30
    assert a.screen()["note"] is None
    later(a, a.press, "open_note", x)
    later(a, a.press, "keep_length")
    assert last(a) == [(x, "kept", 60)]
    # "Keep" writes the N of the opening too.
    a, x = opened(new, 200)
    sample(a, 200, "report", 62)
    sample(a, 201, "report", 61)
    later(a, a.press, "keep_length")
    assert last(a) == [(x, "kept", 30)] and a.note(x) == usual(AMBER, "1 h")


def test_note_stays_open_when_the_edit_stops(new=Install):
    # covers: 8.5, 1.12
    for tap in ("use_usual", "keep_length"):
        a, x = opened(new)
        stop_edits(a)
        before = count(a)
        later(a, a.press, tap)
        assert count(a) == before and a.screen()["note"] is not None, tap
        assert a.value(x, "len") == 60 and a.value(x, "kept") == 0


def test_note_stays_open_when_the_own_log_is_behind(new=App):
    # covers: 8.5, 1.12
    for tap in ("use_usual", "keep_length"):
        a, x = opened(new)
        fall_behind(a)
        later(a, a.press, tap)
        assert a.screen()["note"] is not None and a.value(x, "len") == 60
        later(a, a.press, tap)                  # caught up now
        assert a.screen()["note"] is None


def test_note_closes_by_itself(new=Install):
    # covers: 8.5
    # 8.4 no longer gives the task a "usually" note.
    for change in ("near", "no length", "tick", "delete", "untitled", "no usually"):
        a, x = opened(new)
        if change == "near":
            later(a, a.set_length, x, 39)
        elif change == "no length":
            # 8.4: no length and no U (with U the note stays, below).
            later(a, a.set_length, x, 0)
            later(a, a.delete, tid(100))
            later(a, a.delete, tid(101))
        elif change == "tick":
            later(a, a.tick, x)
        elif change == "delete":
            later(a, a.delete, x)
        elif change == "untitled":
            raw(a, x, "title", "")
        else:
            later(a, a.delete, tid(100))
            later(a, a.delete, tid(101))
            assert a.note(x) == GUESS
        assert a.screen()["note"] is None, change
        # It does not come back by itself.
        if change == "near":
            later(a, a.set_length, x, 60)
            assert a.note(x) == usual(AMBER) and a.screen()["note"] is None
    # The task's card becomes the running card.
    a, x = opened(new)
    later(a, a.start_timer, x)
    assert a.screen()["note"] is None
    later(a, a.stop_timer)
    assert a.screen()["note"] is None
    # Anything else leaves it open: another length, another U, `kept`,
    # a timer on another task.
    a, x = opened(new)
    later(a, a.set_length, x, 200)
    raw(a, x, "kept", 30)
    sample(a, 200, "report", 120)
    sample(a, 201, "report", 120)
    later(a, a.start_timer, task(a, 300, "else"))
    assert a.usually(x) == 120
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 30 min", "keep": "Keep 3 h 20", "minutes": 30}
    # No length, with U 120: it stays, and its Keep says so (8.5).
    later(a, a.set_length, x, 0)
    assert bare(a.screen()["note"]) == {"task": x, "use": "Use 30 min", "keep": "Keep no length",
                                        "minutes": 30}


def note_lines(a):
    note = a.screen()["note"]
    assert all(not line["tappable"] for line in note["lines"])
    return [(line["text"], line["colour"]) for line in note["lines"]]


def test_note_lines(new=Install):
    # covers: 8.6
    a, x = opened(new)                  # samples 30, 31, 29 min, the newest last
    # Monday: budget 8 h, X 1 h, so 7 h free; "Use 30 min" frees 30 more.
    assert note_lines(a) == [("Last three times: 29 min \u00b7 31 min \u00b7 30 min", GREY),
                             ("Monday would have 7 h 30 free", GREY)]
    big = task(a, 2, "Big", MONDAY, 2)
    later(a, a.set_length, big, 450)
    assert note_lines(a)[1] == ("Monday would fit exactly", GREY)
    later(a, a.set_length, big, 451)
    assert note_lines(a)[1] == ("Monday would be 1 min over", AMBER)
    # `len` at each moment: r = free - (N - len) whatever X's length.
    later(a, a.set_length, x, 100)
    assert note_lines(a)[1] == ("Monday would be 1 min over", AMBER)
    later(a, a.set_length, big, 600)
    assert note_lines(a)[1] == ("Monday would be 2 h 30 over", AMBER)
    # The samples at each moment; N stays the one of the opening.
    sample(a, 200, "report", 120)
    sample(a, 201, "report", 125)
    assert a.usually(x) == 120 and a.screen()["note"]["minutes"] == 30
    assert note_lines(a) == [("Last three times: 2 h 5 \u00b7 2 h \u00b7 29 min", GREY),
                             ("Monday would be 2 h 30 over", AMBER)]

    # On another day: its own weekday and its own free time.
    a = install(new)
    for n, m in enumerate((40, 50, 45)):
        sample(a, 100 + n, "Report", m)
    z = task(a, 1, "Report", TUESDAY, 1)
    later(a, a.set_length, z, 90)
    later(a, a.press, "set_day_count", 3)
    later(a, a.press, "open_note", z)
    assert a.screen()["note"]["use"] == "Use 45 min"
    assert note_lines(a) == [("Last three times: 45 min \u00b7 50 min \u00b7 40 min", GREY),
                             ("Tuesday would have 7 h 15 free", GREY)]

    # A task with no day: the first line only.
    a = install(new)
    for n, m in enumerate((40, 50, 45)):
        sample(a, 100 + n, "Report", m)
    y = task(a, 1, "Report")
    later(a, a.set_length, y, 90)
    later(a, a.press, "open_note", y)
    assert note_lines(a) == [("Last three times: 45 min \u00b7 50 min \u00b7 40 min", GREY)]


TESTS = [test_title_key, test_samples, test_usually_is_the_middle_sample_rounded,
         test_note, test_no_note_on_the_running_card, test_open_a_note,
         test_use_and_keep, test_note_stays_open_when_the_edit_stops,
         test_note_closes_by_itself, test_note_lines]


@pytest.mark.parametrize("test", TESTS, ids=[t.__name__ for t in TESTS])
def test_on_the_app(test):
    # covers: 8.1, 8.2, 8.3, 8.4, 8.5, 8.6
    test(App)


# ---- planted bugs: each must make a test above fail (STYLE.md TEST-5) -------

def _collapse(title, white=items.WHITE_SPACE):
    out = []
    for ch in title:
        if ord(ch) in white:
            if not out or out[-1] != " ":
                out.append(" ")
        else:
            out.append(ch)
    return "".join(out)


def _lower(title):
    return "".join(simple_lower(ch) for ch in title)


class _Key(Install):
    """key again, as a function of the title."""
    def make(self, title):
        return title_key(title)

    def key(self, task):
        return self.make(self.value(task, "title"))


class KeyIsTheTitle(_Key):
    def make(self, title):
        return title


class KeyWithoutNFC(_Key):
    def make(self, title):
        return _lower(_collapse(title))


class KeyWithNFKC(_Key):
    def make(self, title):
        return _lower(_collapse(unicodedata.normalize("NFKC", title)))


class KeyWithTheFullLowercase(_Key):
    def make(self, title):
        return _collapse(unicodedata.normalize("NFC", title)).lower()


class KeyWithCaseFolding(_Key):
    def make(self, title):
        return _collapse(unicodedata.normalize("NFC", title)).casefold()


class KeyKeepsCase(_Key):
    def make(self, title):
        return _collapse(unicodedata.normalize("NFC", title))


class KeyKeepsRunsOfWhiteSpace(_Key):
    def make(self, title):
        return _lower(unicodedata.normalize("NFC", title))


class KeyKeepsTheKindOfWhiteSpace(_Key):
    def make(self, title):
        out = unicodedata.normalize("NFC", title)
        for cp in items.WHITE_SPACE:
            while chr(cp) * 2 in out:
                out = out.replace(chr(cp) * 2, chr(cp))
        return _lower(out)


class KeyDropsWhiteSpace(_Key):
    def make(self, title):
        return title_key(title).replace(" ", "")


class KeyWithPythonWhiteSpace(_Key):
    def make(self, title):
        return _lower(" ".join(unicodedata.normalize("NFC", title).split()))


class KeyWithAsciiWhiteSpace(_Key):
    def make(self, title):
        return _lower(_collapse(unicodedata.normalize("NFC", title), (0x20, 0x09)))


class KeyWithoutU0085(_Key):
    def make(self, title):
        return _lower(_collapse(unicodedata.normalize("NFC", title),
                                items.WHITE_SPACE - {0x85}))


class KeyWithU200B(_Key):
    def make(self, title):
        return _lower(_collapse(unicodedata.normalize("NFC", title),
                                items.WHITE_SPACE | {0x200B}))


class _Samples(Install):
    """samples and usually again, with places to plant a bug."""
    limit = 3
    least = 2

    def counts(self, t, task):
        return (t != task and self.visible(t) and self.key(t) == self.key(task)
                and self.value(t, "done") is not None and self.measured_minutes(t) >= 1)

    def order(self, t):
        return (-self.value(t, "done"), t.encode())

    def samples(self, task):
        found = sorted((t for t in self.task_ids() if self.counts(t, task)), key=self.order)
        return found[:self.limit]

    def middle(self, minutes):
        return sorted(minutes)[1]

    def round(self, m):
        return min(1440, max(5, (m + 2) // 5 * 5))

    def usually(self, task):
        samples = self.samples(task)
        if len(samples) < self.least:
            return None
        return self.round(self.middle([self.measured_minutes(t) for t in samples]))


class SamplesIncludeTheTask(_Samples):
    def counts(self, t, task):
        return t == task and self.value(t, "done") is not None or super().counts(t, task)


class SamplesIncludeUndoneTasks(_Samples):
    def counts(self, t, task):
        return (t != task and self.visible(t) and self.key(t) == self.key(task)
                and self.measured_minutes(t) >= 1)

    def order(self, t):
        return (-(self.value(t, "done") or 0), t.encode())


class SamplesIncludeUnmeasuredTasks(_Samples):
    def counts(self, t, task):
        return (t != task and self.visible(t) and self.key(t) == self.key(task)
                and self.value(t, "done") is not None)


class SamplesNeedTwoMinutes(_Samples):
    def counts(self, t, task):
        return super().counts(t, task) and self.measured_minutes(t) >= 2


class SamplesIncludeDeletedTasks(_Samples):
    def counts(self, t, task):
        return (t != task and self.value(t, "title") != "" and self.key(t) == self.key(task)
                and self.value(t, "done") is not None and self.measured_minutes(t) >= 1)


class SamplesIncludeUntitledTasks(_Samples):
    def counts(self, t, task):
        return (t != task and not self.value(t, "deleted")
                and self.value(t, "done") is not None and self.measured_minutes(t) >= 1
                and (self.key(t) == self.key(task) or self.value(t, "title") == ""))


class SamplesWithTheSameTitleOnly(_Samples):
    def counts(self, t, task):
        return super().counts(t, task) and self.value(t, "title") == "report"


class SamplesWhateverTheTitle(_Samples):
    def counts(self, t, task):
        return (t != task and self.visible(t)
                and self.value(t, "done") is not None and self.measured_minutes(t) >= 1)


class SamplesOldestFirst(_Samples):
    def order(self, t):
        return (self.value(t, "done"), t.encode())


class SamplesTieByTheGreatestId(_Samples):
    def order(self, t):
        return (-self.value(t, "done"), [-b for b in t.encode()])


class SamplesByIdOnly(_Samples):
    def order(self, t):
        return t.encode()


class SamplesByCreated(_Samples):
    def order(self, t):
        return (-self.value(t, "created"), t.encode())


class SamplesAllOfThem(_Samples):
    limit = None


class SamplesFour(_Samples):
    limit = 4


class UsuallyIsTheMean(_Samples):
    def middle(self, minutes):
        return sum(minutes) // len(minutes)


class UsuallyIsTheNewest(_Samples):
    def middle(self, minutes):
        return minutes[0]


class UsuallyIsTheSecondNewest(_Samples):
    def middle(self, minutes):
        return minutes[1]


class UsuallyIsTheLongest(_Samples):
    def middle(self, minutes):
        return max(minutes)


class UsuallyRoundsDown(_Samples):
    def round(self, m):
        return min(1440, max(5, m // 5 * 5))


class UsuallyRoundsUp(_Samples):
    def round(self, m):
        return min(1440, max(5, (m + 4) // 5 * 5))


class UsuallyRoundsHalfUp(_Samples):
    def round(self, m):
        return min(1440, max(5, (m + 3) // 5 * 5))


class UsuallyNotRounded(_Samples):
    def round(self, m):
        return min(1440, max(5, m))


class UsuallyCanBeZero(_Samples):
    def round(self, m):
        return min(1440, (m + 2) // 5 * 5)


class UsuallyHasNoUpperLimit(_Samples):
    def round(self, m):
        return max(5, (m + 2) // 5 * 5)


class _Note(Install):
    """note again, with places to plant a bug."""
    apart = 10
    guess = dict(GUESS)
    words = "usually %s"

    def has_note(self, task):
        return (self.visible(task) and self.value(task, "done") is None
                and self.value(task, "len") > 0)

    def kept(self, task, usual):
        return self.value(task, "kept") == usual

    def note(self, task):
        if not self.has_note(task):
            return None
        usual = self.usually(task)
        if usual is None:
            return dict(self.guess)
        if abs(usual - self.value(task, "len")) < self.apart:
            return None
        return {"text": self.words % items.minutes_text(usual),
                "colour": GREY if self.kept(task, usual) else AMBER, "tappable": True}


class NoteFromNineApart(_Note):
    apart = 9


class NoteFromElevenApart(_Note):
    apart = 11


class NoteOnlyWhenTheLengthIsShorter(_Note):
    def note(self, task):
        usual = self.usually(task)
        if self.has_note(task) and usual is not None and self.value(task, "len") > usual:
            return None
        return super().note(task)


class GuessIsTappable(_Note):
    guess = {"text": "guess", "colour": GREY, "tappable": True}


class GuessIsAmber(_Note):
    guess = {"text": "guess", "colour": AMBER, "tappable": False}


class GuessWithItsDot(_Note):
    guess = {"text": "· guess", "colour": GREY, "tappable": False}


class NoGuess(_Note):
    def note(self, task):
        return None if self.usually(task) is None else super().note(task)


class NoteWithItsDot(_Note):
    words = "· usually %s"


class NoteWithACapital(_Note):
    words = "Usually %s"


class NoteInPlainMinutes(_Note):
    def note(self, task):
        out = super().note(task)
        if out is not None and out["tappable"]:
            out["text"] = "usually %d min" % self.usually(task)
        return out


class KeptNoteStaysAmber(_Note):
    def kept(self, task, usual):
        return False


class KeptNoteIsNotTappable(_Note):
    def note(self, task):
        out = super().note(task)
        if out is not None and out["colour"] == GREY:
            out["tappable"] = False
        return out


class KeptIsComparedWithTheLength(_Note):
    def kept(self, task, usual):
        return self.value(task, "kept") == self.value(task, "len")


class KeptAnyValueIsGrey(_Note):
    def kept(self, task, usual):
        return self.value(task, "kept") != 0


class KeptFromTheRawValue(_Note):
    def kept(self, task, usual):
        entry = self.cache().get((task, "kept"))
        return entry is not None and str(entry[1].value) == str(usual)


class NoteForADoneTask(_Note):
    def has_note(self, task):
        return self.visible(task) and self.value(task, "len") > 0


class NoteForAHiddenTask(_Note):
    def has_note(self, task):
        return self.value(task, "done") is None and self.value(task, "len") > 0


class NoteWithoutALength(_Note):
    def has_note(self, task):
        return self.visible(task) and self.value(task, "done") is None


class NoteOnTheRunningCard(Install):
    def card_note(self, task):
        return self.note(task)


class GuessOnTheRunningCard(Install):
    def card_note(self, task):
        note = self.note(task)
        return None if note and note["tappable"] and task == self.running_card() else note


class OpensANoteThatIsNotTappable(Install):
    def _control(self, name, args):
        if name == "open_note":
            return True if self.note(args[0]) is not None else None
        return super()._control(name, args)

    def _note_stays(self, task):
        return self.note(task) is not None

    def _note(self):
        return {"task": self.ui.note[0]}


class OpensANoteForAnyTask(Install):
    def _control(self, name, args):
        if name == "open_note":
            return True if self.visible(args[0]) else None
        return super()._control(name, args)

    def _note_stays(self, task):
        return True

    def _note(self):
        return {"task": self.ui.note[0]}


class TapOnAnOpenNoteOpensItAgain(Install):
    def _open_note(self, task, in_task_view):
        self.ui.note = None
        super()._open_note(task, in_task_view)


class NoteShowsTheUsualOfNow(Install):
    def _note(self):
        self.ui.note = (self.ui.note[0], self.usually(self.ui.note[0]))
        return super()._note()


class KeepShowsTheLengthAtTheOpening(Install):
    def _open_note(self, task, in_task_view):
        if self.ui.note is None:
            self.opened_with = self.value(task, "len")
        super()._open_note(task, in_task_view)

    def _note(self):
        out = super()._note()
        out["keep"] = "Keep " + items.minutes_text(self.opened_with)
        return out


class KeepShowsN(Install):
    def _note(self):
        out = super()._note()
        out["keep"] = "Keep " + items.minutes_text(self.ui.note[1])
        return out


class NoteInPlainNumbers(Install):
    def _note(self):
        task, n = self.ui.note
        return {"task": task, "use": "Use %d" % n,
                "keep": "Keep %d" % self.value(task, "len"), "minutes": n}


class UseWritesTheUsualOfNow(Install):
    def use_usual(self, task, n):
        super().use_usual(task, self.usually(task))


class UseWritesKept(Install):
    def use_usual(self, task, n):
        self._act(self.now(), [(task, "len", n), (task, "kept", n)])


class UseFillsNoUndoSlot(Install):
    def use_usual(self, task, n):
        self.last_outcome = self.edit(self.now(), [(task, "len", n)])[0]


class KeepWritesTheLength(Install):
    def keep_length(self, task, n):
        super().keep_length(task, self.value(task, "len"))


class KeepWritesTheUsualOfNow(Install):
    def keep_length(self, task, n):
        super().keep_length(task, self.usually(task))


class NoteStaysOpenAfterATap(Install):
    def _note_tap(self, action):
        action(*self.ui.note)


class NoteStaysOpenWhenTheWriteIsDropped(Install):
    def _note_tap(self, action):
        note = self.ui.note
        super()._note_tap(action)
        if self.last_outcome == "dropped":
            self.ui.note = note


class NoteClosesWhenTheEditStops(Install):
    def _note_tap(self, action):
        action(*self.ui.note)
        self.ui.note = None


class NoteClosesWhenTheEditStopsOnTheApp(App):
    def _note_tap(self, action):
        action(*self.ui.note)
        self.ui.note = None


class NoteNeverClosesByItself(Install):
    def _note_stays(self, task):
        return True


class NoteStaysOpenOnTheRunningCard(Install):
    def _note_stays(self, task):
        note = self.note(task)
        return note is not None and note["tappable"]


class NoteStaysOpenAsAGuess(Install):
    def _note_stays(self, task):
        return self.note(task) is not None and task != self.running_card()


class NoteStaysOpenWhileTheTaskIsVisible(Install):
    def _note_stays(self, task):
        return self.visible(task) and self.value(task, "done") is None \
            and task != self.running_card()


class NoteClosesWhenTheUsualMoves(Install):
    def _note_stays(self, task):
        return super()._note_stays(task) and self.usually(task) == self.ui.note[1]


class NoteClosesWhenTheLengthChanges(Install):
    def refresh(self):
        note = self.ui.note
        seen = (note, note and self.value(note[0], "len"))
        if note and self.__dict__.setdefault("_seen", seen) != seen:
            self.ui.note = None
        if self.ui.note is None:
            self.__dict__.pop("_seen", None)
        super().refresh()


class _Lines(Install):
    """note_lines again, with places to plant a bug."""
    def ordered(self, task):
        return self.samples(task)

    def length_text(self, m):
        return items.minutes_text(m)

    def day_of(self, task):
        place = self.value(task, "place")
        return None if place is None else place["day"]

    def name_of(self, day):
        return items.weekday(day)

    def rest(self, task, n, day):
        return self.free(day) - (n - self.value(task, "len"))

    def after(self, name, r):
        if r > 0:
            return "%s would have %s free" % (name, items.minutes_text(r)), GREY
        if r == 0:
            return "%s would fit exactly" % name, GREY
        return "%s would be %s over" % (name, items.minutes_text(-r)), AMBER

    def note_lines(self, task, n):
        lines = [("Last three times: " + " \u00b7 ".join(
            self.length_text(self.measured_minutes(t)) for t in self.ordered(task)), GREY)]
        day = self.day_of(task)
        if day is not None:
            lines.append(self.after(self.name_of(day), self.rest(task, n, day)))
        return lines


class LinesNewestLast(_Lines):
    def ordered(self, task):
        return self.samples(task)[::-1]


class LinesInPlainNumbers(_Lines):
    def length_text(self, m):
        return str(m)


class LinesWithoutTheOwnLength(_Lines):
    def rest(self, task, n, day):
        return self.free(day) - n


class LinesWithTheUsualOfNow(_Lines):
    def rest(self, task, n, day):
        return super().rest(task, self.usually(task) or n, day)


class LinesSayNoneFree(_Lines):
    def after(self, name, r):
        if r == 0:
            return "%s would have 0 min free" % name, GREY
        return super().after(name, r)


class LinesOverInGrey(_Lines):
    def after(self, name, r):
        return super().after(name, r)[0], GREY


class LinesWithTheWeekdayOfToday(_Lines):
    def name_of(self, day):
        return items.weekday(self.today())


class LinesOfTodayForATaskWithNoDay(_Lines):
    def day_of(self, task):
        return super().day_of(task) or self.today()


class LinesKeptFromTheOpening(_Lines):
    def note_lines(self, task, n):
        memo = self.__dict__.setdefault("_lines_at_opening", {})
        return memo.setdefault((task, n), super().note_lines(task, n))


PLANTED = [
    (KeyIsTheTitle, test_title_key),
    (KeyWithoutNFC, test_title_key),
    (KeyWithNFKC, test_title_key),
    (KeyWithTheFullLowercase, test_title_key),
    (KeyWithCaseFolding, test_title_key),
    (KeyKeepsCase, test_title_key),
    (KeyKeepsRunsOfWhiteSpace, test_title_key),
    (KeyKeepsTheKindOfWhiteSpace, test_title_key),
    (KeyDropsWhiteSpace, test_title_key),
    (KeyWithPythonWhiteSpace, test_title_key),
    (KeyWithAsciiWhiteSpace, test_title_key),
    (KeyWithoutU0085, test_title_key),
    (KeyWithU200B, test_title_key),
    (KeyIsTheTitle, test_samples),
    (SamplesIncludeTheTask, test_samples),
    (SamplesIncludeUndoneTasks, test_samples),
    (SamplesIncludeUnmeasuredTasks, test_samples),
    (SamplesNeedTwoMinutes, test_samples),
    (SamplesIncludeDeletedTasks, test_samples),
    (SamplesIncludeUntitledTasks, test_samples),
    (SamplesWithTheSameTitleOnly, test_samples),
    (SamplesWhateverTheTitle, test_samples),
    (SamplesOldestFirst, test_samples),
    (SamplesTieByTheGreatestId, test_samples),
    (SamplesByIdOnly, test_samples),
    (SamplesByCreated, test_samples),
    (SamplesAllOfThem, test_samples),
    (SamplesFour, test_samples),
    (SamplesAllOfThem, test_usually_is_the_middle_sample_rounded),
    (UsuallyIsTheMean, test_usually_is_the_middle_sample_rounded),
    (UsuallyIsTheNewest, test_usually_is_the_middle_sample_rounded),
    (UsuallyIsTheSecondNewest, test_usually_is_the_middle_sample_rounded),
    (UsuallyIsTheLongest, test_usually_is_the_middle_sample_rounded),
    (UsuallyRoundsDown, test_usually_is_the_middle_sample_rounded),
    (UsuallyRoundsUp, test_usually_is_the_middle_sample_rounded),
    (UsuallyRoundsHalfUp, test_usually_is_the_middle_sample_rounded),
    (UsuallyNotRounded, test_usually_is_the_middle_sample_rounded),
    (UsuallyCanBeZero, test_usually_is_the_middle_sample_rounded),
    (UsuallyHasNoUpperLimit, test_usually_is_the_middle_sample_rounded),
    (NoteFromNineApart, test_note),
    (NoteFromElevenApart, test_note),
    (NoteOnlyWhenTheLengthIsShorter, test_note),
    (GuessIsTappable, test_note),
    (GuessIsAmber, test_note),
    (GuessWithItsDot, test_note),
    (NoGuess, test_note),
    (NoteWithItsDot, test_note),
    (NoteWithACapital, test_note),
    (NoteInPlainMinutes, test_note),
    (KeptNoteStaysAmber, test_note),
    (KeptNoteIsNotTappable, test_note),
    (KeptIsComparedWithTheLength, test_note),
    (KeptAnyValueIsGrey, test_note),
    (KeptFromTheRawValue, test_note),
    (NoteForADoneTask, test_note),
    (NoteForAHiddenTask, test_note),
    (NoteWithoutALength, test_note),
    (NoteOnTheRunningCard, test_no_note_on_the_running_card),
    (GuessOnTheRunningCard, test_no_note_on_the_running_card),
    (OpensANoteThatIsNotTappable, test_open_a_note),
    (OpensANoteForAnyTask, test_open_a_note),
    (TapOnAnOpenNoteOpensItAgain, test_open_a_note),
    (NoteShowsTheUsualOfNow, test_open_a_note),
    (KeepShowsTheLengthAtTheOpening, test_open_a_note),
    (KeepShowsN, test_open_a_note),
    (NoteInPlainNumbers, test_open_a_note),
    (NoteClosesWhenTheUsualMoves, test_open_a_note),
    (NoteClosesWhenTheLengthChanges, test_open_a_note),
    (UseWritesTheUsualOfNow, test_use_and_keep),
    (UseWritesKept, test_use_and_keep),
    (UseFillsNoUndoSlot, test_use_and_keep),
    (KeepWritesTheLength, test_use_and_keep),
    (KeepWritesTheUsualOfNow, test_use_and_keep),
    (NoteStaysOpenAfterATap, test_use_and_keep),
    (NoteStaysOpenWhenTheWriteIsDropped, test_use_and_keep),
    (NoteClosesWhenTheEditStops, test_note_stays_open_when_the_edit_stops),
    (NoteClosesWhenTheEditStopsOnTheApp, test_note_stays_open_when_the_own_log_is_behind),
    (NoteNeverClosesByItself, test_note_closes_by_itself),
    (NoteStaysOpenOnTheRunningCard, test_note_closes_by_itself),
    (NoteStaysOpenAsAGuess, test_note_closes_by_itself),
    (NoteStaysOpenWhileTheTaskIsVisible, test_note_closes_by_itself),
    (NoteClosesWhenTheUsualMoves, test_note_closes_by_itself),
    (NoteClosesWhenTheLengthChanges, test_note_closes_by_itself),
    (LinesNewestLast, test_note_lines),
    (LinesInPlainNumbers, test_note_lines),
    (LinesWithoutTheOwnLength, test_note_lines),
    (LinesWithTheUsualOfNow, test_note_lines),
    (LinesSayNoneFree, test_note_lines),
    (LinesOverInGrey, test_note_lines),
    (LinesWithTheWeekdayOfToday, test_note_lines),
    (LinesOfTodayForATaskWithNoDay, test_note_lines),
    (LinesKeptFromTheOpening, test_note_lines),
]


@pytest.mark.parametrize(
    "planted, test", PLANTED,
    ids=["%s-%s" % (planted.__name__, test.__name__) for planted, test in PLANTED])
def test_planted_bugs_are_caught(planted, test):
    # covers: 8.1, 8.2, 8.3, 8.4, 8.5, 8.6, 10.4
    with pytest.raises(AssertionError):
        test(planted)
