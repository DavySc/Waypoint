"""The golden lines of 1.3, run through an implementation's entry point
"apply one line" (wp_test_apply_line of core/include/waypoint_test.h;
`Install.apply_line` on the reference), HARNESS.md layer 6.

The lines: the VALID and INVALID tables and the framing cases of
test_line_format.py, each with the verdict the rule book gives it, and
near misses made from every valid line by changing one byte of its JSON
text and putting the right checksum in front (their verdict is the
reference's).  An implementation must give every line the same verdict.

The C core is run when WAYPOINT_CORE_LIB names its shared library, built
with waypoint_test.h compiled in.
"""
# covers: 0.6, 1.3, 1.4

import os

import pytest

from harness.compare import plants
from harness.fakes.interfaces import FakeClock, FakeDisk, FakePrivateStorage, FakeRandom
from harness.reference.install import Install
from harness.reference.line import Invalid, crc32, parse_line
from harness.reference.storage import App
from harness.tests.test_line_format import INVALID, VALID, good, line

ID = "00000000000000aa"


def framing():
    """Lines whose framing or bytes are wrong (1.3), and the verdict."""
    ok = line(good())
    return [
        (ok, True),
        (ok[:-1], False),                                   # no final newline
        (ok + b"\n", False),                                # two lines
        (ok[:8] + b"  " + ok[9:], False),                   # the space
        (ok[:8].upper() + ok[8:], ok[:8] == ok[:8].upper()),     # (a) upper case
        (b"00000000" + ok[8:], False),                      # (a)
        (ok[:20] + bytes([ok[20] ^ 1]) + ok[21:], False),   # one bit flipped
        (line(b"\xef\xbb\xbf" + good().encode()), False),   # (b) byte order mark
        (line(good(w='[["t","f","\xff"]]').encode("latin-1")), False),     # (b) not UTF-8
        (line(good(w='[["t","f","X"]]').encode().replace(b"X", b"\xed\xa0\x80")), False),
        (line(good(w='[["t","f","X"]]').encode().replace(b"X", b"\xc0\x80")), False),
        (line(good(w='[["T","f",1]]', d='"0123456789ABCDEF"')), False),    # (f)
    ]


REPLACEMENTS = (b'"', b"\\", b"}", b"]", b",", b"0", b"A", b"\xff", b"", None)


def near_misses():
    """Every valid line with one byte of J replaced, dropped or doubled,
    with a correct checksum: the lines a careless parser gets wrong."""
    out = []
    for j in VALID:
        j = j.encode("utf-8")
        for i in range(len(j)):
            for new in REPLACEMENTS:
                k = j[:i] + (j[i:i + 1] * 2 if new is None else new) + j[i + 1:]
                out.append(line(k))
    return out


def verdict(raw):
    try:
        parse_line(raw)
    except Invalid:
        return False
    return True


TABLE = [(line(j), True) for j in VALID] + [(line(j), False) for j in INVALID] \
    + framing()
MISSES = [(raw, verdict(raw)) for raw in near_misses()]


class Reference:
    """"Apply one line" on the reference."""

    def __init__(self, cls=Install):
        self.install = cls(ID, FakeClock(now_ms=1), FakeRandom(1))

    def apply_line(self, raw):
        return self.install.apply_line(raw)


class Core:
    """wp_test_apply_line of the C core, on fresh fakes."""

    def __init__(self, library):
        from harness.compare.core_adapter import Core as Process
        self.process = Process(library)
        disk = FakeDisk()
        self.process.start(FakeClock(now_ms=1), FakeRandom(1), FakePrivateStorage(), disk)

    def apply_line(self, raw):
        return self.process.apply_line(raw)


def implementations():
    out = [pytest.param(Reference, id="reference")]
    library = os.environ.get("WAYPOINT_CORE_LIB")
    out.append(pytest.param(
        (lambda: Core(library)) if library else None, id="core",
        marks=() if library else pytest.mark.skip(reason="WAYPOINT_CORE_LIB is not set")))
    return out


def differences(new, lines):
    """The lines `new()` gives another verdict, with the verdict wanted."""
    impl = new()
    return [(raw, want) for raw, want in lines if impl.apply_line(raw) is not want]


@pytest.mark.parametrize("new", implementations())
def test_the_golden_lines(new):
    # covers: 1.3, 1.4, 0.6
    assert len(TABLE) > 70
    assert differences(new, TABLE) == []


@pytest.mark.parametrize("new", implementations())
def test_the_near_misses(new):
    # covers: 1.3
    assert len(MISSES) > 5000 and 0.1 < sum(v for _, v in MISSES) / len(MISSES) < 0.9
    assert differences(new, MISSES) == []


def on_install(plant):
    """A parser plant of compare/plants.py on `Install`, whose "apply one
    line" is the reference's wp_test_apply_line."""
    bases = tuple(b for b in plant.__bases__ if b is not App) + (Install,)
    return lambda: Reference(type(plant.__name__, bases, dict(vars(plant))))


PARSER_PLANTS = [cls for cls in plants.NEW if issubclass(cls, plants._Parser)]


@pytest.mark.parametrize("plant", PARSER_PLANTS, ids=[p.__name__ for p in PARSER_PLANTS])
def test_every_parser_plant_gives_a_line_another_verdict(plant):
    # covers: 1.3
    assert differences(on_install(plant), TABLE + MISSES)


def test_one_parser_plant_per_part_of_1_3():
    # covers: 1.3
    parts = sorted(p.__doc__.split("1.3 (")[1].split(")")[0] for p in PARSER_PLANTS)
    assert parts == ["a", "b", "b2", "c", "d", "e", "f", "g"]
    assert crc32(b"") == 0              # the line helper's checksum is 1.3 (a)'s
