#!/usr/bin/env python3
"""Write the vector files the C checks of the core read (docs/PLAN.md H4).

    python3 -I harness/vectors/gen.py OUT_DIR [MODULE ...]

Every expected value comes from the reference model (harness/reference)
or, where the reference has no function for it, from Python's standard
library as named next to the generator.  The random parts use fixed
seeds, so the files are the same on every run (TEST-11: a new phase goes
at the end of its generator).

Format (harness/ctests/vec.h): one vector per line, fields separated by a
tab, byte strings as lowercase hex, "-" for none.
"""
import datetime
import os
import random
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, REPO)

from harness.reference import items  # noqa: E402
from harness.reference.line import crc32  # noqa: E402

GENERATORS = {}


def generator(module):
    def register(f):
        GENERATORS[module] = f
        return f
    return register


def hx(b):
    return b.hex() if b else "-"


# ---- crc32 (WO-1.01): 1.3 (a), 1.7 ------------------------------------------

@generator("crc32")
def gen_crc32(rows):
    rng = random.Random(101)
    fixed = [b"", b"123456789", b"\x00", b"\xff" * 64, bytes(range(256)),
             b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["t0123456789abcdef","title","x"]]}']
    for data in fixed:
        rows.append(("crc", hx(data), "%08x" % crc32(data)))
    for _ in range(2000):
        n = rng.choice((1, 2, 3, 7, 8, 15, 16, 31, 64, 255, 256, 1000, rng.randrange(1, 5000)))
        data = rng.randbytes(n)
        rows.append(("crc", hx(data), "%08x" % crc32(data)))


# ---- day (WO-1.12): 0.1, section 2 (day), 10.2 ------------------------------

MONTHS = ("January", "February", "March", "April", "May", "June", "July",
          "August", "September", "October", "November", "December")


def long_text(date):
    """10.2: "7 December 2026".  Python's datetime is the reference here."""
    return "%d %s %04d" % (date.day, MONTHS[date.month - 1], date.year)


def today(y, m, d):
    """0.1 and WO-1.12: the device's date clamped to 1970-01-01..9999-12-31;
    an impossible month or day clamps to the nearest real date of that
    month."""
    if (y, m, d) < (1970, 1, 1):
        return items.FIRST_DAY
    if (y, m, d) > (9999, 12, 31):
        return items.LAST_DAY
    m = min(max(m, 1), 12)
    last = (datetime.date(y + (m == 12), m % 12 + 1, 1) - datetime.timedelta(days=1)).day \
        if (y, m) != (9999, 12) else 31
    return datetime.date(y, m, min(max(d, 1), last))


@generator("day")
def gen_day(rows):
    rng = random.Random(112)
    one = datetime.timedelta(days=1)

    def day_row(date):
        day = items.to_day(date)
        nxt = items.day_after(day) or "-"
        prv = "-" if date == items.FIRST_DAY else items.to_day(date - one)
        rows.append(("day", day, str(date.weekday()), long_text(date), nxt, prv))

    date = items.FIRST_DAY
    while date.year <= 2100:
        day_row(date)
        date += one
    for y in (2399, 2400, 2401, 9998, 9999):
        date = datetime.date(y, 1, 1)
        while date.year == y:
            day_row(date)
            if date == items.LAST_DAY:
                break
            date += one
    span = (items.LAST_DAY - items.FIRST_DAY).days
    for _ in range(20000):
        day_row(items.FIRST_DAY + datetime.timedelta(days=rng.randrange(span + 1)))

    # Parsing (section 2): valid days, and strings that are not days.
    texts = ["2026-02-28", "2026-02-29", "2026-02-30", "2024-02-29", "2100-02-29",
             "2000-02-29", "1900-02-28", "1969-12-31", "1970-01-01", "9999-12-31",
             "10000-01-01", "0000-01-01", "2026-00-10", "2026-13-01", "2026-01-00",
             "2026-01-32", "2026-1-01", "2026-01-1", " 2026-01-01", "2026-01-01 ",
             "2026/01/01", "+026-01-01", "-026-01-01", "2026-01-0a", "", "2026-01-01\x00",
             "２０２６-01-01", "2026-04-31", "2026-06-31", "2026-12-31"]
    for _ in range(3000):
        texts.append("%04d-%02d-%02d" % (rng.randrange(1960, 10000), rng.randrange(0, 14),
                                         rng.randrange(0, 33)))
    for t in texts:
        b = t.encode("utf-8")
        date = items.to_date(t)
        if date is None:
            rows.append(("parse", hx(b), "0", "0", "0", "0"))
        else:
            rows.append(("parse", hx(b), "1", str(date.year), str(date.month), str(date.day)))

    # Today (0.1): any ints the device gives.
    big = 2 ** 31 - 1
    cases = [(1969, 12, 31), (1970, 1, 1), (9999, 12, 31), (10000, 1, 1), (-big - 1, 1, 1),
             (big, big, big), (2026, 2, 30), (2026, 13, 5), (2026, 0, 5), (2026, 5, 0),
             (2026, 5, -big - 1), (2024, 2, 31), (9999, 12, 32), (1970, 0, 0), (2026, 12, 7)]
    for _ in range(3000):
        cases.append((rng.randrange(1950, 10020), rng.randrange(-2, 15), rng.randrange(-2, 34)))
    for y, m, d in cases:
        rows.append(("today", str(y), str(m), str(d), items.to_day(today(y, m, d))))


# ---- id (WO-1.15): 0.3, 1.2, section 2 -------------------------------------

@generator("id")
def gen_id(rows):
    rng = random.Random(115)
    for kind in "tsg":
        for _ in range(200):
            b = rng.randbytes(8)
            rows.append(("gen", kind, hx(b), kind + b.hex()))
    for b in (b"\x00" * 8, b"\xff" * 8, bytes(range(8))):
        rows.append(("install", hx(b), b.hex()))
    for _ in range(200):
        b = rng.randbytes(8)
        rows.append(("install", hx(b), b.hex()))
    names = {"t": "task", "s": "step", "g": "segment", "r": "run", "settings": "settings",
             None: "other"}
    ids = ["settings", "Settings", "settings ", "setting", "", "t", "t0123456789abcdef",
           "T0123456789abcdef", "t0123456789ABCDEF", "t0123456789abcde", "t0123456789abcdef0",
           "x0123456789abcdef", "r0123456789abcdef", "s0123456789abcdef", "g0123456789abcdef",
           "t0123456789abcdeg", "tt0123456789abcde", "t0123456789abcdef\x00"]
    for _ in range(500):
        k = rng.choice("tsgrxT")
        ids.append(k + "".join(rng.choice("0123456789abcdefA") for _ in range(rng.choice((15, 16, 16, 16, 17)))))
    for i in ids:
        rows.append(("kind", hx(i.encode("utf-8")), names[items.kind_of(i)]))
    hexes = ["0123456789abcdef", "0123456789ABCDEF", "0123456789abcde", "0123456789abcdef0",
             "", "ghijklmnopqrstuv", "0123456789abcde\x00"]
    for h in hexes:
        ok = len(h) == 16 and all(c in "0123456789abcdef" for c in h)
        rows.append(("hex16", hx(h.encode("utf-8")), "1" if ok else "0"))


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    out = argv[1]
    os.makedirs(out, exist_ok=True)
    wanted = argv[2:] or sorted(GENERATORS)
    for module in wanted:
        rows = []
        GENERATORS[module](rows)
        path = os.path.join(out, module + ".tsv")
        with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as f:
            f.write("# generated by harness/vectors/gen.py; do not edit\n")
            for row in rows:
                for field in row:
                    if "\t" in field or "\n" in field:
                        raise SystemExit(f"{module}: a field holds a tab or newline: {field!r}")
                f.write("\t".join(row) + "\n")
        os.replace(path + ".tmp", path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
