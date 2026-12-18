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
import unicodedata

# The core is pinned to Unicode 15.1 (utf8proc 2.9.0); the expected keys
# come from Python's unicodedata, so another Unicode version gives wrong
# vectors (Python 3.14 has 16.0).  Python 3.13 is the one that matches.
if unicodedata.unidata_version != "15.1.0":
    sys.exit(f"gen.py needs Unicode 15.1.0 (Python 3.13); this Python has {unicodedata.unidata_version}")

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, REPO)

from harness.reference import fields, items, views  # noqa: E402
from harness.reference import line as ref_line  # noqa: E402
from harness.reference import usually  # noqa: E402
from harness.reference.line import Edit as RefEdit  # noqa: E402
from harness.reference.line import Write as RefWrite  # noqa: E402
from harness.reference.line import crc32  # noqa: E402
from harness.reference.install import Install  # noqa: E402
from harness.reference.merge import fold, greatest_lc, next_stamp  # noqa: E402
from harness.reference.storage import App  # noqa: E402
from harness.fakes.interfaces import FakeClock, FakeRandom  # noqa: E402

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
             "d": "device", None: "other"}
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
    # 2.5a, the device item (docs/PLAN.md D-D; TEST-11: after the phases above).
    devices = ["d0123456789abcdef", "D0123456789abcdef", "d0123456789ABCDEF", "d0123456789abcde",
               "d0123456789abcdef0", "dd0123456789abcde", "d0123456789abcdeg", "d",
               "d0123456789abcdef\x00"]
    for _ in range(100):
        devices.append("d" + "".join(rng.choice("0123456789abcdefA")
                                     for _ in range(rng.choice((15, 16, 16, 16, 17)))))
    for i in devices:
        rows.append(("kind", hx(i.encode("utf-8")), names[items.kind_of(i)]))


# ---- utf8 (WO-1.03): 1.3 (b), 0.3 --------------------------------------------

def first_code_point(b, errors):
    """Length and value of the code point at the start of b, or (0, 0).
    Python's codec is the reference: 'strict' is UTF-8 of scalar values,
    'surrogatepass' also takes encoded surrogates (WTF-8, CONV-11)."""
    for n in range(1, min(4, len(b)) + 1):
        try:
            s = b[:n].decode("utf-8", errors)
        except UnicodeDecodeError:
            continue
        if len(s) == 1:
            return n, ord(s)
    return 0, 0


def valid_utf8(b):
    try:
        b.decode("utf-8")
        return True
    except UnicodeDecodeError:
        return False


@generator("utf8")
def gen_utf8(rows):
    rng = random.Random(103)
    seqs = []
    for lead in range(256):
        seqs.append(bytes([lead]))
        for cont in (0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0, 0x41):
            seqs.append(bytes([lead, cont]))
            seqs.append(bytes([lead, cont, 0x80]))
            seqs.append(bytes([lead, cont, 0x80, 0x80]))
            seqs.append(bytes([lead, cont, 0xBF, 0xBF]))
    for cp in (0, 0x7F, 0x80, 0x7FF, 0x800, 0xD7FF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xE000,
               0xFFFD, 0xFFFF, 0x10000, 0x10FFFF):
        seqs.append(chr(cp).encode("utf-8", "surrogatepass"))
    for _ in range(5000):
        seqs.append(rng.randbytes(rng.randrange(1, 5)))
    for _ in range(2000):
        cp = rng.randrange(0x110000)
        seqs.append(chr(cp).encode("utf-8", "surrogatepass") + rng.randbytes(rng.randrange(0, 2)))
    for b in seqs:
        n, cp = first_code_point(b, "strict")
        wn, wcp = first_code_point(b, "surrogatepass")
        rows.append(("decode", hx(b), str(n), str(cp), str(wn), str(wcp)))
    texts = [b"", b"plain", "\u00e9t\u00e9 \u20ac \U0001f600".encode(), b"\xef\xbb\xbfbom",
             b"\xc0\xaf", b"\xe0\x80\xaf", b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"a\xc3"]
    for _ in range(3000):
        if rng.random() < 0.5:
            t = "".join(chr(rng.choice((rng.randrange(0x80), rng.randrange(0x80, 0xD800),
                                         rng.randrange(0xE000, 0x110000))))
                        for _ in range(rng.randrange(0, 20))).encode()
            if t and rng.random() < 0.5:
                i = rng.randrange(len(t))
                t = t[:i] + bytes([rng.randrange(256)]) + t[i + 1:]
        else:
            t = rng.randbytes(rng.randrange(0, 12))
        texts.append(t)
    for t in texts:
        rows.append(("valid", hx(t), "1" if valid_utf8(t) else "0"))


# ---- fmt (WO-1.13): 0.4, 1.9, 10.4, 10.7 ---------------------------------------

@generator("fmt")
def gen_fmt(rows):
    for n in list(range(0, 1441)) + [1500, 6000, 59999, 100000, 2 ** 31 - 1]:
        rows.append(("minutes", str(n), items.minutes_text(n)))
    for t in range(1440):
        rows.append(("time_of_day", str(t), "%02d:%02d" % (t // 60, t % 60)))
    rng = random.Random(113)
    ms = [0, 1, 999, 1000, 59999, 60000, 60001, 599999, 3599999, 3600000, 2 ** 53 - 1, 2 ** 53]
    ms += [rng.randrange(2 ** 53) for _ in range(2000)] + [rng.randrange(10 ** 7) for _ in range(2000)]
    for m in ms:
        # 10.4: whole minutes without upper limit, colon, two-digit seconds, rounded down.
        rows.append(("timer", str(m), "%d:%02d" % (m // 60000, m % 60000 // 1000)))
    for n in (1, 2, 9, 10, 1000, 2 ** 53):
        rows.append(("damaged", str(n), "1 damaged line skipped" if n == 1
                     else "%d damaged lines skipped" % n))
    # Minutes past 2^31 (a free value of many tasks, a timer whose clock
    # jumped): 0.4 has no upper limit (MEM-2).
    for n in (2 ** 31, 2 ** 31 + 1, 2 ** 32 * 60, 2 ** 53 // 60000 + 59, 2 ** 53):
        rows.append(("minutes", str(n), items.minutes_text(n)))
    # 1.15 (docs/PLAN.md D-D; TEST-11: after the phases above): the conflict copies and the
    # last change of a device, counted in days back from the start of today.
    from harness.reference.install import last_change_text
    for n in (1, 2, 9, 10, 1000, 2 ** 53):
        rows.append(("conflicts", str(n), "1 conflict copy in the folder" if n == 1
                     else "%d conflict copies in the folder" % n))
    day = 86_400_000
    starts = [0, day, 7 * day + 600 * 60_000, 2 ** 53 - 1, 1_765_065_600_000]
    for start in starts:
        ls = [start, start + 1, 2 ** 53 - 1, start - 1, start - day, start - day - 1,
              start - 2 * day, start - 2 * day - 1, start - 40 * day + 1, 0, 1]
        ls += [rng.randrange(2 ** 53) for _ in range(40)]
        for l in ls:
            if 0 <= l < 2 ** 53:
                rows.append(("last_change", str(l), str(start),
                             "last change " + last_change_text(l, start)))


# ---- unicode (H3): 0.5 --------------------------------------------------------

@generator("unicode")
def gen_unicode(rows):
    # Every code point that is White_Space by the reference (items.WHITE_SPACE);
    # the C check tests all others are not.
    for cp in sorted(items.WHITE_SPACE):
        rows.append(("white", str(cp)))


# ---- input (WO-1.04): 0.3 ----------------------------------------------------

def wtf8_code_points(b):
    """Code points of WTF-8 or CESU-style bytes, surrogates included; a byte
    that does not start a valid sequence is skipped (CONV-11)."""
    out, i = [], 0
    while i < len(b):
        n, cp = first_code_point(b[i:], "surrogatepass")
        if n == 0:
            i += 1
            continue
        out.append(cp)
        i += n
    return out


@generator("input")
def gen_input(rows):
    rng = random.Random(104)
    texts = ["", "plain", "tab\there", "line\nbreak\r\n", "nul\x00x", "\x7f\x80\x85\x9f\xa0",
             "\ud83d\ude00", "a\ud83db", "a\ude00b", "\ude00\ud83d", "\ud83d\ud83d\ude00",
             "\u2028\u2029", "e\u0301"]
    pool = [0x0, 0x9, 0xA, 0x1F, 0x20, 0x41, 0x7E, 0x7F, 0x85, 0x9F, 0xA0, 0xE9, 0x2028,
            0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xFFFD, 0x1F600]
    for _ in range(3000):
        texts.append("".join(chr(rng.choice(pool) if rng.random() < 0.6 else rng.randrange(0x110000))
                             for _ in range(rng.randrange(0, 16))))
    for t in texts:
        b = t.encode("utf-8", "surrogatepass")
        rows.append(("clean", hx(b), hx(items.entered_text(t).encode("utf-8"))))
    for _ in range(1000):
        b = rng.randbytes(rng.randrange(1, 16))
        t = "".join(chr(cp) for cp in wtf8_code_points(b))
        rows.append(("clean", hx(b), hx(items.entered_text(t).encode("utf-8"))))


# ---- title (WO-1.05): 0.5, 3.1 -------------------------------------------------

@generator("title")
def gen_title(rows):
    rng = random.Random(105)
    ws = sorted(items.WHITE_SPACE)
    texts = ["", " ", "a", " a ", "\u3000a\u00a0", "\u200ba\u200b", "\ufeffa", "a\u0085"]
    for n in (199, 200, 201, 250):
        for pad in ("", " ", "\u2003\u2003"):
            texts.append(pad + "x" * n + pad)
            texts.append("x" * (n - 1) + " " + "y" * 5)
            texts.append("é" * n)
    for _ in range(3000):
        n = rng.choice((rng.randrange(0, 10), rng.randrange(190, 215)))
        texts.append("".join(chr(rng.choice(ws)) if rng.random() < 0.3
                             else chr(rng.choice((0x61, 0xE9, 0x20AC, 0x1F600, rng.randrange(0x20, 0xD800))))
                             for _ in range(n)))
    for t in texts:
        rows.append(("title", hx(t.encode("utf-8")), hx(items.clean_title(t).encode("utf-8"))))


# ---- numfield (WO-1.14): 0.7 ----------------------------------------------------

@generator("numfield")
def gen_numfield(rows):
    rng = random.Random(114)
    texts = ["", "0", "0042", "480", "12345", "1a2b3c4d5", "١٢٣", "１２", "-5", "1.5", "9999",
             "abc", " 7 ", "٣4"]
    for _ in range(2000):
        texts.append("".join(rng.choice("0123456789abc -.١２é") for _ in range(rng.randrange(0, 10))))
    for t in texts:
        c = fields.number_content(t)
        v = fields.number_value(c)
        rows.append(("filter", hx(t.encode("utf-8")), c or "-", "-" if v is None else str(v)))


# ---- json (WO-1.06): 0.6, 1.3 (b, b2, c) ---------------------------------------

def json_valid(b):
    """1.3 (b), (b2), (c) by the reference: UTF-8, no BOM, the parser."""
    try:
        b.decode("utf-8")
    except UnicodeDecodeError:
        return False
    if b.startswith(b"\xef\xbb\xbf"):
        return False
    try:
        ref_line._Json(b).text()
    except ref_line.Invalid:
        return False
    except RecursionError:
        raise
    return True


def json_dump(b):
    """Preorder nodes of a valid JSON text, as the C check prints them:
    kind letter, raw start+length, then for a string '=' and the decoded
    bytes in hex, for an array or object '#' and the count.  Object
    members are a string node (the name) followed by the value."""
    out = []
    i = 0

    def white():
        nonlocal i
        while i < len(b) and b[i] in b" \t\n\r":
            i += 1

    def string():
        nonlocal i
        start = i
        p = ref_line._Json(b)
        p.i = i
        s = p.string()
        i = p.i
        out.append("s%d+%d=%s" % (start, i - start, s.encode("utf-8").hex()))

    def value():
        nonlocal i
        white()
        start = i
        c = b[i:i + 1]
        if c == b'"':
            string()
        elif c in (b"[", b"{"):
            at = len(out)
            out.append(None)
            i += 1
            count = 0
            white()
            close = b"]" if c == b"[" else b"}"
            if b[i:i + 1] != close:
                while True:
                    white()
                    if c == b"{":
                        string()
                        white()
                        i += 1  # :
                    value()
                    count += 1
                    white()
                    if b[i:i + 1] == b",":
                        i += 1
                        continue
                    break
            i += 1
            out[at] = "%s%d+%d#%d" % ("a" if c == b"[" else "o", start, i - start, count)
        else:
            m = ref_line._NUMBER.match(b, i)
            for word, k in ((b"true", "t"), (b"false", "f"), (b"null", "z")):
                if b.startswith(word, i):
                    i += len(word)
                    out.append("%s%d+%d" % (k, start, len(word)))
                    return
            i = m.end()
            out.append("n%d+%d" % (start, i - start))

    value()
    return ",".join(out)


@generator("json")
def gen_json(rows):
    rng = random.Random(106)
    fixed = [b"", b" ", b"null", b"true", b"false", b"0", b"-0", b"01", b"1.", b".5", b"1e5",
             b"1E+5", b"-1.5e-3", b"+1", b"0x10", b"NaN", b"Infinity", b"\"\"", b"\"a\"",
             b"\"\\u0061\"", b"\"\\u0000\"", b"\"\\ud83d\\ude00\"", b"\"\\ud83d\"", b"\"\\ude00\"",
             b"\"\\ud83dx\"", b"\"\\ud83d\\u0041\"", b"\"\\x\"", b"\"\\/\\b\\f\\n\\r\\t\"",
             b"\"tab\there\"", b"\"\x7f\"", "\"\u00e9\u20ac\"".encode(), b"\"\xc3\"", b"\"\xed\xa0\x80\"",
             b"[]", b"[1,]", b"[,1]", b"[1 2]", b"{}", b"{\"a\":1}", b"{\"a\":1,}", b"{\"a\" 1}",
             b"{a:1}", b"{\"a\":1,\"a\":2}", b"{\"a\":1,\"\\u0061\":2}", b"{\"a\":{\"a\":1}}",
             b"[{\"b\":1,\"a\":2,\"c\":3,\"b2\":[1,{}]}]", b"\xef\xbb\xbf{}", b"{} x", b"{}{}",
             b"/*c*/1", b"[1]//", b"'a'", b"[\"a\" , 1 ,\ttrue\n,\rnull]", b"1 ", b" \n1\t",
             b"tru", b"nul", b"[-]", b"-", b"2.", b"1e", b"1e+", b"123456789012345678901234567890",
             b"{\"\":0}", b"[[[[[[[[[[1]]]]]]]]]]"]
    gen = []
    alphabet = [b"{", b"}", b"[", b"]", b",", b":", b" ", b"\"a\"", b"\"b\"", b"1", b"-0",
                b"true", b"null", b"\"\\u00e9\"", b"2.5e3", b"\"\\ud83d\\ude00\""]

    def rand_value(depth):
        k = rng.randrange(8 if depth < 5 else 5)
        if k == 0:
            return json_number()
        if k == 1:
            return rng.choice([b"true", b"false", b"null"])
        if k in (2, 3, 4):
            return json_string()
        if k == 5:
            return b"[" + b",".join(rand_value(depth + 1) for _ in range(rng.randrange(4))) + b"]"
        names = rng.sample(["a", "b", "c", "\u00e9", "x y", "", "aa"], rng.randrange(4))
        return b"{" + b",".join(json_string_of(n) + b":" + rand_value(depth + 1) for n in names) + b"}"

    def json_number():
        return rng.choice([b"0", b"-1", b"42", b"9007199254740991", b"1.25", b"-0.5e-3", b"3E2"])

    def json_string_of(s):
        out = b'"'
        for ch in s:
            r = rng.random()
            if ch in '"\\':
                out += b"\\" + ch.encode()
            elif r < 0.2:
                out += b"\\u%04x" % ord(ch) if ord(ch) < 0x10000 else ch.encode()
            else:
                out += ch.encode()
        return out + b'"'

    def json_string():
        return json_string_of("".join(rng.choice(["a", "é", "\"", "\\", "\U0001f600", "\u20ac", " "])
                                      for _ in range(rng.randrange(5))))

    for _ in range(4000):
        gen.append(rand_value(0))
    for _ in range(3000):
        gen.append(b"".join(rng.choice(alphabet) for _ in range(rng.randrange(1, 9))))
    for _ in range(1000):
        v = bytearray(rand_value(0))
        if v:
            v[rng.randrange(len(v))] = rng.randrange(256)
        gen.append(bytes(v))
    for b in fixed + gen:
        if json_valid(b):
            rows.append(("json", hx(b), "1", json_dump(b)))
        else:
            rows.append(("json", hx(b), "0", "-"))


def ref_parse(b):
    return ref_line._Json(b).text()


def json_samples(seed, count):
    """Valid JSON texts: the parser's vectors plus values of section 2."""
    rows = []
    gen_json(rows)
    texts = [bytes.fromhex(r[1]) if r[1] != "-" else b"" for r in rows if r[2] == "1"]
    rng = random.Random(seed)
    shapes = [b'{"at":5,"start":null,"part":1,"day":"2026-12-07"}',
              b'{"day":"2026-12-07","part":2,"start":750,"at":9}',
              b'{"end":9,"start":2,"by":"0123456789abcdef","task":"t0123456789abcdef"}',
              b'{"start":3,"task":"x"}', b'{"task":"x","start":3,"extra":1}',
              b'[{"start":1,"task":"y"},{"at":1,"day":"d","start":null,"part":0}]',
              b'{"x":{"start":1,"task":"y"}}', b'"\\u007f\\u0000\\u001f\\"\\\\/"', b'-0',
              b'1.0', b'1E3', b'[480,480,480,480,480,480,480]']
    rng.shuffle(texts)
    return shapes + texts[:count]


# ---- json_equal (WO-1.07): 0.6 ---------------------------------------------------

@generator("json_equal")
def gen_json_equal(rows):
    rng = random.Random(107)
    texts = json_samples(1071, 600)
    pairs = [(b"1", b"1.0"), (b"0", b"-0"), (b'"a"', b'"\\u0061"'), (b'{"a":1,"b":2}', b'{"b":2,"a":1}'),
             (b'{"a":1}', b'{"a":1,"b":2}'), (b"[1,2]", b"[2,1]"), (b"true", b"1"), (b"null", b"false"),
             (b"1e3", b"1E3"), (b"[]", b"{}"), (b'""', b"[]"), (b'{"a":[1,{"b":null}]}', b'{"a":[1,{"b":null}]}')]
    for _ in range(3000):
        a = rng.choice(texts)
        b = a if rng.random() < 0.3 else rng.choice(texts)
        if rng.random() < 0.2:
            b = ref_line.value_text(ref_parse(a)).encode("utf-8")
        pairs.append((a, b))
    for a, b in pairs:
        eq = ref_line.equal(ref_parse(a), ref_parse(b))
        rows.append(("eq", hx(a), hx(b), "1" if eq else "0"))


# ---- json_write (WO-1.08): 1.12 step 4 ---------------------------------------------

@generator("json_write")
def gen_json_write(rows):
    for t in json_samples(1081, 3000):
        rows.append(("node", hx(t), hx(ref_line.value_text(ref_parse(t)).encode("utf-8"))))
    rng = random.Random(108)
    strs = ["", "a", '"', "\\", "/", "\x00", "\x1f", "\x7f", " ", "é€😀", "tab\there"]
    for _ in range(500):
        strs.append("".join(chr(rng.choice((rng.randrange(0x20), rng.randrange(0x20, 0x80),
                                            rng.randrange(0x80, 0xD800), 0x1F600)))
                            for _ in range(rng.randrange(8))))
    for t in strs:
        rows.append(("string", hx(t.encode("utf-8")), hx(ref_line._string(t).encode("utf-8"))))
    for n in (0, 1, -1, 9, 10, 2 ** 53 - 1, -(2 ** 53), 2 ** 63 - 1, -(2 ** 63)):
        rows.append(("int", str(n), str(n)))


# ---- line (WO-1.09): 1.3, 1.4 -------------------------------------------------------

def line_rows(rows, lines):
    for ln in lines:
        try:
            e = ref_line.parse_line(ln)
        except ref_line.Invalid:
            rows.append(("line", hx(ln), "0", "-", "-", "-", "-"))
            continue
        writes = ";".join("%s:%s:%s" % (w.item.encode().hex(), w.field.encode().hex(), w.value_bytes.hex())
                          for w in e.writes)
        rows.append(("line", hx(ln), "1", str(e.l), str(e.c), e.d, writes or "-"))


def sample_lines(seed, count):
    rng = random.Random(seed)
    items_ = ["t0123456789abcdef", "s0123456789abcdef", "settings", "x", "", "é"]
    fields_ = ["title", "place", "len", "budget", "run", "zz"]
    values = [b'"Write"', b'null', b'true', b'0', b'1440', b'-1', b'1.5',
              b'{"day":"2026-12-07","part":1,"start":null,"at":5}', b'[480,480,480,480,480,480,480]',
              b'"\\u00e9 \\ud83d\\ude00"', b'{"b":1,"a":[2]}']
    lines = []
    for _ in range(count):
        n = rng.randrange(1, 4)
        ws = []
        used = set()
        for _ in range(n):
            it, fl = rng.choice(items_), rng.choice(fields_)
            if (it, fl) in used:
                continue
            used.add((it, fl))
            ws.append(b"[" + ref_line._string(it).encode() + b"," + ref_line._string(fl).encode()
                      + b"," + rng.choice(values) + b"]")
        l = rng.choice([0, 1, 1765000000000, 2 ** 53 - 1])
        c = rng.choice([0, 3, 2 ** 53 - 1])
        d = "".join(rng.choice("0123456789abcdef") for _ in range(16))
        j = ('{"l":%d,"c":%d,"d":"%s","w":[' % (l, c, d)).encode() + b",".join(ws) + b"]}"
        lines.append(b"%08x %s\n" % (ref_line.crc32(j), j))
    return lines


def break_line(rng, ln):
    """One rule broken, or one byte changed (then the CRC usually breaks)."""
    body = ln[9:-1]
    k = rng.randrange(12)
    swaps = [(b'"l":', b'"L":'), (b'"w":[', b'"w":[ ['), (b'"d":"', b'"d":"A'), (b',"c":', b',"c":0'),
             (b'"l":', b'"l":-'), (b']}', b'],}'), (b'"w":[', b'"w":[],"x":['), (b'"c":', b'"c":1.0,"cc":'),
             (b'{', b'{"l":1,')]
    if k < len(swaps):
        a, b = swaps[k]
        body = body.replace(a, b, 1)
        return b"%08x %s\n" % (ref_line.crc32(body), body)
    if k == 9:
        return ln[:-1]
    if k == 10:
        return ln.upper()
    i = rng.randrange(len(ln) - 1)
    byte = rng.choice([b for b in range(256) if b != 0x0A])  # a '\n' inside is a caller error
    return ln[:i] + bytes([byte]) + ln[i + 1:]


def ref_valid(ln):
    try:
        ref_line.parse_line(ln)
    except ref_line.Invalid:
        return False
    return True


@generator("line")
def gen_line(rows):
    rng = random.Random(109)
    good = sample_lines(1091, 4000)
    lines = list(good)
    for ln in good:
        lines.append(break_line(rng, ln))
    def framed(j):
        return b"%08x %s\n" % (ref_line.crc32(j), j)
    lines += [framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":9007199254740991,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":9007199254740992,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":1,"c":0,"\\u0064":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1],["a","b",2]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1],["\\u0061","b",2]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b"]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1,2]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a",2,1]]}'),
              framed(b'{"l":01,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":1e0,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":true,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789ABCDEF","w":[["a","b",1]]}'),
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1]],}'),
              framed(b'\xef\xbb\xbf{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}'),
              framed(b' {"l":1 , "c":0,"d":"0123456789abcdef","w":[ ["a","b", {"z":1} ] ]} '),
              framed(b'[1]'), b"", b"\n", b"0000000 {}\n",
              framed(b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}').replace(b" ", b"  ", 1)]
    line_rows(rows, lines)

    # 1.3 (h), WO-2.02: lines of WP_LINE_MAX - 1, WP_LINE_MAX and WP_LINE_MAX + 1
    # bytes, '\n' included, each with a correct CRC.  Only the last is invalid.
    def sized(total):
        head, tail = b'{"l":1,"c":0,"d":"0123456789abcdef","w":[["a","b","', b'"]]}'
        pad = total - 10 - len(head) - len(tail)
        ln = framed(head + b"x" * pad + tail)
        assert len(ln) == total
        return ln
    long_lines = [sized(ref_line.LINE_MAX - 1), sized(ref_line.LINE_MAX), sized(ref_line.LINE_MAX + 1)]
    assert [ref_valid(ln) for ln in long_lines] == [True, True, False]
    line_rows(rows, long_lines)


# ---- stamp (WO-1.11): 1.5, 0.5 -------------------------------------------------------

@generator("stamp")
def gen_stamp(rows):
    rng = random.Random(111)
    ds = ["0123456789abcdef", "0123456789abcdee", "f123456789abcdef"]
    vals = [b"", b"1", b"10", b"2", b'"a"', b'"a', b"\xc3\xa9", b"\x7f", b"null"]
    for _ in range(5000):
        a = (rng.choice([0, 1, 2 ** 53 - 1]), rng.choice([0, 1, 2]), rng.choice(ds), rng.choice(vals))
        b = a if rng.random() < 0.1 else (rng.choice([a[0], 0, 1]), rng.choice([a[1], 1]),
                                          rng.choice([a[2]] + ds), rng.choice([a[3]] + vals))
        sign = (a > b) - (a < b)
        st = (a[:3] > b[:3]) - (a[:3] < b[:3])
        rows.append(("cmp", str(a[0]), str(a[1]), a[2], hx(a[3]), str(b[0]), str(b[1]), b[2],
                     hx(b[3]), str(sign), str(st)))


# ---- values (WO-1.16): 1.6, section 2 -------------------------------------------------

def value_candidates(rng):
    """The candidate JSON values of section 2 (gen_values; WO-3.03's record
    vectors use the same list)."""
    cand = [b"null", b"true", b"false", b"0", b"-1", b"1", b"3", b"4", b"719", b"720", b"1439",
            b"1440", b"1441", b"9007199254740991", b"9007199254740992", b"1.0", b"-0", b'""', b'" "',
            b'"a"', b'" a"', b'"a\\u3000"', b'"task"', b'"code"', b'"people"', b'"Task"',
            b'"0123456789abcdef"', b'"t0123456789abcdef"', b"[]", b"{}",
            b"[480,480,480,480,480,480,480]", b"[480,480,480,480,480,480]",
            b"[0,0,0,0,0,0,1440]", b"[0,0,0,0,0,0,1441]", b"[0,0,0,0,0,0,1.0]",
            b'"2"', b'" ' + b"x" * 199 + b'"', b'"\\u0074ask"', b'"\\u00e9t\\u00e9"',
            b'"' + b"x" * 200 + b'"', b'"' + b"x" * 201 + b'"', '"{}"'.format("é" * 200).encode()]
    cand += ['"{}"'.format(i).encode() for i in items.ICONS]
    days = ["2026-12-07", "2026-02-29", "2024-02-29", "1970-01-01", "9999-12-31", "1969-12-31", "x"]
    for _ in range(600):
        d = rng.choice(days)
        start = rng.choice(["null", "0", "719", "720", "1079", "1080", "1439", "1440", "-1", "1.0"])
        part = rng.choice(["0", "1", "2", "3", "4", "-1"])
        at = rng.choice(["0", "5", "9007199254740991", "9007199254740992", "-1"])
        members = [('"day"', '"%s"' % d), ('"part"', part), ('"start"', start), ('"at"', at)]
        if rng.random() < 0.1:
            members.pop(rng.randrange(4))
        if rng.random() < 0.1:
            members.append(('"x"', "1"))
        rng.shuffle(members)
        cand.append(("{" + ",".join(k + ":" + v for k, v in members) + "}").encode())
    for _ in range(300):
        st, en = rng.choice([0, 5, 2 ** 53 - 1]), rng.choice([0, 6, 2 ** 53 - 1, 2 ** 53])
        by = rng.choice(["0123456789abcdef", "0123456789ABCDEF", "x"])
        cand.append(('{"task":"t1","by":"%s","start":%d,"end":%d}' % (by, st, en)).encode())
        cand.append(('{"task":%s,"start":%d}' % (rng.choice(['"t1"', "1", "null"]), st)).encode())
    # 2.1 `repeat` and `occ` (docs/PLAN.md D-R-1, D-R-5): an `until` or `every` of another
    # type, a name that is no rule, a member missing.
    for every in ('"day"', '"weekday"', '"week"', '"month"', '"year"', '5', 'null'):
        for until in ('null', '"2026-12-01"', '"2026-13-01"', '5', '"x"'):
            cand.append(('{"every":%s,"until":%s}' % (every, until)).encode())
    cand += [b'{"every":"day"}', b'{"until":null}']
    for task in ('"t0123456789abcdef"', '"s0123456789abcdef"', '5'):
        for day in ('"2026-12-01"', '"2026-02-30"', '5'):
            cand.append(('{"task":%s,"day":%s}' % (task, day)).encode())
    return cand


@generator("values")
def gen_values(rows):
    rng = random.Random(116)
    ids = {"t": "t0123456789abcdef", "s": "s0123456789abcdef", "g": "g0123456789abcdef",
           "r": "r0123456789abcdef", "settings": "settings", None: "x"}
    cand = value_candidates(rng)
    fields_ = {"t": list(items.FIELDS["t"]) + ["zz"], "s": list(items.FIELDS["s"]) + ["seg"],
               "g": ["seg", "run"], "r": ["run", "seg"], "settings": ["budget", "title"], None: ["title"]}
    for kind, item in ids.items():
        for field in fields_[kind]:
            known = kind in items.FIELDS and field in items.FIELDS[kind]
            default = ref_line.value_text(items.default(item, field)) if known else "-"
            rows.append(("default", hx(item.encode()), hx(field.encode()), hx(default.encode()) if known else "-"))
            for v in cand:
                ok = known and items.allowed(item, field, ref_parse(v))
                rows.append(("allowed", hx(item.encode()), hx(field.encode()), hx(v), "1" if ok else "0"))
    for s_ in range(1440):
        rows.append(("part", str(s_), str(items.part_of(s_))))
    # 2.5a, the device item (docs/PLAN.md D-D; TEST-11: after the phases above).
    item = "d0123456789abcdef"
    for field in ("name", "title", "budget"):
        known = field == "name"
        default = ref_line.value_text(items.default(item, field)) if known else "-"
        rows.append(("default", hx(item.encode()), hx(field.encode()),
                     hx(default.encode()) if known else "-"))
        for v in cand + [b'"Office PC"', b'" Office PC"', b'"Office PC\\t"', b'5', b'null']:
            ok = known and items.allowed(item, field, ref_parse(v))
            rows.append(("allowed", hx(item.encode()), hx(field.encode()), hx(v),
                         "1" if ok else "0"))


# ---- key (WO-1.17): 8.1 ---------------------------------------------------------------

@generator("key")
def gen_key(rows):
    rng = random.Random(117)
    titles = ["", "Write", "WRITE  report", "été", "İstanbul", "STRASSE ẞ",
              "ΣΟΣ", "a　 b", " lead", "trail ", "Å", "Å",
              "ﬃ", "ǅ", "x\u0085y", "\U0001d400"]
    pool = [0x41, 0x5A, 0x61, 0xC0, 0xC9, 0x130, 0x1E9E, 0x3A3, 0x301, 0x20, 0x3000, 0xA0, 0x212B,
            0x1C5, 0x10400, 0x1D400, 0xFB03, 0x2160, 0x24B6]
    for _ in range(4000):
        titles.append("".join(chr(rng.choice(pool) if rng.random() < 0.7 else rng.randrange(0x20, 0x2FFFF))
                              for _ in range(rng.randrange(1, 12))))
    for t in titles:
        try:
            k = usually.title_key(t)
        except ValueError:
            continue
        if any(0xD800 <= ord(c) <= 0xDFFF for c in t):
            continue
        rows.append(("key", hx(t.encode("utf-8")), hx(k.encode("utf-8"))))


# ---- line_build (WO-1.10): 1.3, 1.12 step 4 ----------------------------------------

@generator("line_build")
def gen_line_build(rows):
    rng = random.Random(110)
    texts = [ref_parse(t) for t in json_samples(1101, 300)]
    names = ["t0123456789abcdef", "settings", "", "é", "a\"b", "\x01", "😀", "title", "place", "x" * 40]
    for k in range(5000):
        writes, used = [], set()
        for _ in range(rng.randrange(1, 5)):
            i, f = rng.choice(names), rng.choice(names)
            if (i, f) not in used:  # one write per (item, field): 1.3 g, 1.12 step 1
                used.add((i, f))
                writes.append((i, f, rng.choice(texts)))
        l = rng.choice([0, 1, 1765000000000, 2 ** 53 - 1])
        c = rng.choice([0, 7, 2 ** 53 - 1])
        d = "".join(rng.choice("0123456789abcdef") for _ in range(16))
        w = ";".join("%s:%s:%s" % (i.encode().hex(), f.encode().hex(),
                                   ref_line.value_text(v).encode().hex()) for i, f, v in writes)
        rows.append(("build", str(l), str(c), d, w, hx(ref_line.write_line(l, c, d, writes))))


# ---- Leaves of M4-M6 pulled forward (WO-4.01, WO-5.01, WO-5.02, WO-6.01) -----
# The texts below are the formulas of Install.day_line and Install.offers
# (install.py), Timer.running_text, timer_display and took_text (timer.py)
# and Usually.note (usually.py), taken out of their methods so that they
# can be fed numbers; every piece of text comes from the reference's own
# helpers (items.minutes_text, items.WEEKDAYS, timer.minutes_seconds,
# usually.round_usual, timer.union_ms).

def flag(b):
    return "1" if b else "0"


@generator("fit")
def gen_fit(rows):
    mt = items.minutes_text
    big = [-(2 ** 53), -(2 ** 40), -(2 ** 31) - 1, -(2 ** 31), 2 ** 31, 2 ** 40]
    for free in list(range(-3000, 3001)) + big:
        if free > 0:
            text, amber = mt(free) + " free", False
        elif free == 0:
            text, amber = "Fits exactly", False
        else:
            text, amber = mt(-free) + " over", True
        rows.append(("day", str(free), text, flag(amber)))

    def offer(free_day, free_next, length, wd):
        src, dst = free_day + length, free_next - length
        name, after = items.WEEKDAYS[wd], items.WEEKDAYS[(wd + 1) % 7]
        if src > 0:
            first = "%s then has %s free" % (name, mt(src))
        elif src == 0:
            first = "%s then fits exactly" % name
        else:
            first = "%s is still %s over" % (name, mt(-src))
        second = "%s would be %s over" % (after, mt(-dst)) if dst < 0 else "-"
        rows.append(("offer", str(free_day), str(free_next), str(length), str(wd), first,
                     flag(src < 0), second, flag(src >= 0 and dst >= 0)))

    for wd in range(7):
        for length in (1, 30, 59, 60, 61, 90, 1440):
            for d in (-1, 0, 1, -59, 61):
                for e in (-1, 0, 1, 59, -61):
                    # free_day just below, at and above -length; free_next at length +- 1.
                    offer(-length + d, length + e, length, wd)
    rng = random.Random(401)
    for _ in range(3000):
        offer(rng.randrange(-10000, 0), rng.randrange(-3000, 3000), rng.randrange(1, 1441),
              rng.randrange(7))
    for fd in (-(2 ** 53), -(2 ** 40), -(2 ** 31) - 1441):
        offer(fd, fd, 1440, 6)

    ids = ["t" + "".join(rng.choice("0123456789abcdef") for _ in range(16)) for _ in range(6)]
    ids += ["t00000000000000000", "tffffffffffffffff"]
    keys = [(b, n, i) for b in (True, False) for n in (1, 30, 1440) for i in ids[:3]]
    keys += [(rng.random() < 0.5, rng.choice((1, 30, 1440)), rng.choice(ids)) for _ in range(30)]

    def sort_key(k):
        return (not k[0], -k[1], k[2].encode())
    for a in keys:
        for b in keys:
            sign = (sort_key(a) > sort_key(b)) - (sort_key(a) < sort_key(b))
            rows.append(("order", flag(a[0]), str(a[1]), a[2], flag(b[0]), str(b[1]), b[2],
                         str(sign)))


@generator("measured")
def gen_measured(rows):
    from harness.reference.timer import MINUTE, union_ms

    def add(iv):
        total = union_ms([(s, e) for s, e in iv if e > s])
        text = ";".join("%d:%d" % p for p in iv) or "-"
        rows.append(("set", text, str(total), str(total // MINUTE)))
    M, L = MINUTE, 2 ** 53
    fixed = [
        [], [(0, 1)], [(0, M)], [(0, M - 1)], [(0, M), (M, 2 * M)], [(M, 2 * M), (0, M)],
        [(0, 10 * M), (2 * M, 3 * M)], [(5, 10), (5, 10)], [(5, 10), (5, 20)], [(5, 20), (5, 10)],
        [(0, 5), (3, 8), (7, 12), (11, 20)], [(30, 40), (10, 20), (0, 5)],
        [(0, L - 1)], [(L - 2, L - 1), (0, 1)], [(0, L // 2), (L // 4, L - 1)],
        [(10, 10)], [(10, 5)], [(10, 5), (0, 3)], [(0, 3), (2, 2), (2, 9)],
    ]
    for iv in fixed:
        add(iv)
        add(list(reversed(iv)))
    rng = random.Random(501)
    for i in range(2000):
        span = rng.choice((100, 10 * M, 1000 * M, L - 1))
        iv = []
        for _ in range(rng.randrange(0, 41)):
            s = rng.randrange(0, span - 1)
            iv.append((s, min(span, s + 1 + rng.randrange(max(1, span // rng.choice((2, 10, 100)))))))
        add(iv)
        add(list(reversed(iv)))


@generator("timertext")
def gen_timertext(rows):
    from harness.reference.timer import MINUTE, minutes_seconds
    mt = items.minutes_text
    L = 2 ** 53
    for now, start in [(0, 0), (60000, 0), (59999, 0), (119999, 0), (0, 1), (5, 60005),
                       (L - 1, 0), (0, L - 1), (L - 1, L - 1), (L - 1, L - 60001)]:
        rows.append(("elapsed", str(now), str(start), str(max(0, (now - start) // MINUTE))))
    rng = random.Random(502)
    for _ in range(500):
        now, start = rng.randrange(L), rng.randrange(L)
        rows.append(("elapsed", str(now), str(start), str(max(0, (now - start) // MINUTE))))

    def now_text(length, e):
        if length == 0:
            return "Now · " + mt(e), False
        if e < length:
            return "Now · " + mt(length - e) + " left", False
        if e == length:
            return "Now · time is up", False
        return "Now · " + mt(e - length) + " over", True
    for length in range(1441):
        for e in sorted({0, max(0, length - 1), length, length + 1, length + 60, 2 * length + 7}):
            text, amber = now_text(length, e)
            rows.append(("now", str(length), str(e), text, flag(amber)))
    for e in (0, 1, 59, 60, 1440, 100000, 2 ** 31, L // MINUTE):
        for length in (0, 1440):
            text, amber = now_text(length, e)
            rows.append(("now", str(length), str(e), text, flag(amber)))

    def display(length, now, start):
        gone = now - start
        left = length * MINUTE - gone
        text = minutes_seconds(left) if length > 0 and left > 0 else minutes_seconds(max(0, gone))
        rows.append(("display", str(length), str(now), str(start), text))
    start = 1_700_000_000_000
    for length in (0, 1, 2, 25, 60, 1440):
        for gone in sorted({0, 1, 999, 1000, 1001, 59999, 60000, 60001,
                            length * MINUTE - 1001, length * MINUTE - 1000, length * MINUTE - 999,
                            length * MINUTE - 1, length * MINUTE, length * MINUTE + 1,
                            length * MINUTE + 1000, 3 * length * MINUTE + 12345, -1, -60000}):
            display(length, start + gone, start)
    for _ in range(1000):
        display(rng.randrange(1441), rng.randrange(L), rng.randrange(L))
    display(1440, L - 1, 0)
    display(0, 0, L - 1)

    for length in (0, 1, 59, 60, 61, 1440):
        for n in (1, 2, 59, 60, 61, 1440, 1441, 100000, 2 ** 31, L // MINUTE):
            text = (mt(length) + " · took " + mt(n)) if length > 0 else "took " + mt(n)
            rows.append(("took", str(length), str(n), text))


@generator("usually")
def gen_usually(rows):
    import itertools
    mt = items.minutes_text
    big = 2 ** 53 // 60000
    values = sorted({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 13, 1434, 1435, 1437, 1438, 1440,
                     1442, 1443, 1500, 2 ** 31, big})
    rng = random.Random(601)
    triples = [(a, a, a) for a in values]
    triples += [(1, m, big) for m in values] + [(m, m + 1, 1) for m in values]
    triples += [tuple(rng.choice(values) for _ in range(3)) for _ in range(200)]
    triples += [tuple(rng.randrange(1, 2000) for _ in range(3)) for _ in range(300)]
    for t in triples:
        for p in sorted(set(itertools.permutations(t))):
            rows.append(("round", str(p[0]), str(p[1]), str(p[2]),
                         str(usually.round_usual(sorted(p)[1]))))

    def note(length, kept, u):
        # The branches of Usually.note for a visible task with done null.
        if u is None:
            return ("guess", "guess") if length > 0 else ("none", "-")
        if abs(u - length) < 10:
            return "none", "-"
        return ("grey" if kept == u else "amber"), "usually " + mt(u)
    for length in range(1441):
        for u in sorted({None, 5, 1440} | {x for x in (length - 10, length - 9, length + 9,
                                                       length + 10) if 5 <= x <= 1440},
                        key=lambda x: -1 if x is None else x):
            for kept in sorted({0, length, 1440} | ({u} if u is not None else set())):
                kind, text = note(length, kept, u)
                rows.append(("note", str(length), str(kept), flag(u is not None),
                             str(u if u is not None else 0), kind, text))
    # Two samples (8.3, edge batch 2): m the greater of the two, in both orders.  New phase, last.
    pairs = [(a, a) for a in values] + [(1, m) for m in values]
    pairs += [(rng.choice(values), rng.choice(values)) for _ in range(100)]
    pairs += [(rng.randrange(1, 2000), rng.randrange(1, 2000)) for _ in range(200)]
    for a, b in pairs:
        for p in sorted({(a, b), (b, a)}):
            rows.append(("round2", str(p[0]), str(p[1]),
                         str(usually.round_usual(sorted(p)[1]))))


# ---- notes: 8.2-8.4 over records, 10.4, 8.6 ------------------------------------

@generator("notes")
def gen_notes(rows):
    """task ID VISIBLE DONE DONE_AT MEASURED KEYHEX LEN KEPT DAY (DAY "-": no day), one row per
    record, then: case X RUN BUDGET N SAMPLES USUAL KIND CARD_USUAL LAST AFTER AMBER, for the
    records before it.  RUN "-" when the run is null; BUDGET seven comma-separated minutes;
    SAMPLES the indexes of 8.2 in order ("-": none); USUAL -1 without a "usually"; KIND the note
    of the card (none, guess, amber, grey; none on the running card) and CARD_USUAL its N;
    LAST "Last three times: ..." of the samples; AFTER the line of 8.6 with N, "-" without a
    day, AMBER 1 for "would be ... over".  The expected values follow Usually (usually.py) and
    free (install.py) branch by branch."""
    mt = items.minutes_text
    rng = random.Random(6150)
    big = 2 ** 53 // 60000
    days = ["2027-01-15", "2027-01-16", "2027-01-18", "1970-01-01", "9999-12-31"]
    for number in range(1200):
        n = rng.randrange(1, 11)
        ids = ["t%016x" % k for k in sorted(rng.sample(range(1, 60), n))]
        if rng.random() < 0.3:
            rng.shuffle(ids)                       # the records need not be in id order
        recs = []
        same_done = rng.choice([100, 2 ** 53 - 1])
        for i in range(n):
            done = rng.random() < 0.75
            recs.append({
                "id": ids[i], "visible": rng.random() < 0.9, "done": done,
                "done_at": rng.choice([same_done, same_done, 0, 50, 300, 2 ** 53 - 1]) if done else 0,
                "measured": rng.choice([0, 1, 2, 29, 30, 31, 61, 125, 130, 1440, 1442, big]),
                "key": rng.choice([b"report"] * 6 + [b"other", b"", b"r\xc3\xa9"]),
                "len": rng.choice([0, 5, 20, 30, 40, 60, 125, 1440]),
                "kept": 0, "day": rng.choice(days + [None, None])})
            recs[i]["kept"] = rng.choice([0, 30, recs[i]["len"], 125])
        x = rng.randrange(n)
        if rng.random() < 0.7:                     # mostly a task that can have a note
            recs[x].update(visible=True, done=False, done_at=0,
                           len=rng.choice([5, 20, 30, 60, 125, 1440]))
        samples = sorted((i for i, r in enumerate(recs)
                          if i != x and r["visible"] and r["done"] and r["measured"] >= 1
                          and r["key"] == recs[x]["key"]),
                         key=lambda i: (-recs[i]["done_at"], recs[i]["id"].encode()))[:3]
        usual = usually.round_usual(sorted(recs[i]["measured"] for i in samples)[1]) \
            if len(samples) >= 2 else None   # 8.3: the middle of three, the greater of two
        if usual is not None and rng.random() < 0.4:   # kept = U: the grey note
            recs[x]["kept"] = usual
        run = rng.choice([None, None, ids[x], ids[x], ids[0], "t-not-a-task"])
        budget = [rng.choice([0, 30, 200, 480, 1440]) for _ in range(7)]
        minutes = rng.choice([5, 30, 60, 125, 1440])
        for r in recs:
            rows.append(("task", r["id"], flag(r["visible"]), flag(r["done"]), str(r["done_at"]),
                         str(r["measured"]), hx(r["key"]), str(r["len"]), str(r["kept"]),
                         r["day"] or "-"))
        xr = recs[x]
        running = run == xr["id"] and xr["visible"] and not xr["done"]
        if running or not xr["visible"] or xr["done"]:
            kind = "none"
        elif usual is None:
            kind = "guess" if xr["len"] > 0 else "none"
        elif abs(usual - xr["len"]) < 10:
            kind = "none"
        else:
            kind = "grey" if xr["kept"] == usual else "amber"
        last = ("Last three times: " if len(samples) == 3 else "Last two times: ") + " \u00b7 ".join(mt(recs[i]["measured"]) for i in samples)
        after, amber = "-", False
        if xr["day"] is not None:
            day = xr["day"]
            free = budget[items.to_date(day).weekday()] - sum(
                r["len"] for r in recs if r["visible"] and r["day"] == day)
            rest = free - (minutes - xr["len"])
            name = items.weekday(day)
            after = ("%s would have %s free" % (name, mt(rest)) if rest > 0 else
                     "%s would fit exactly" % name if rest == 0 else
                     "%s would be %s over" % (name, mt(-rest)))
            amber = rest < 0
        # 8.2 for a task with x's key that does not exist yet (3.2, 3.11): x may be a sample.
        new = sorted((i for i, r in enumerate(recs)
                      if r["visible"] and r["done"] and r["measured"] >= 1
                      and r["key"] == xr["key"]),
                     key=lambda i: (-recs[i]["done_at"], recs[i]["id"].encode()))[:3]
        new_usual = usually.round_usual(sorted(recs[i]["measured"] for i in new)[1]) \
            if len(new) >= 2 else -1
        rows.append(("case", str(x), run or "-", ",".join(map(str, budget)), str(minutes),
                     ",".join(map(str, samples)) or "-", str(-1 if usual is None else usual),
                     kind, str(usual if kind in ("amber", "grey") else 0), last, after,
                     flag(amber), str(new_usual)))


# ---- logname (WO-2.03): 1.1, 1.7, 3.10 -------------------------------------

LOG_ID = "0123456789abcdef"


class _There:
    """A folder as `App._copy_name` reads it: one file, different bytes."""
    def size(self, name):
        return 1

    def read(self, name, off, length):
        return b"x"


def ref_copy_name(name, now, k):
    """The reference's 3.10 copy name for the k-th free try: the names
    `from-now-0` to `from-now-(k-1)` are taken."""
    from harness.reference import storage
    there = {name} | {"%s.from-%d-%d.log" % (name[:16], now, j) for j in range(k)}
    return storage.App._copy_name(None, _There(), there, name, b"y", now)


def ref_order(names, install_id):
    """The order of `App._read_logs` (1.7) for these log names."""
    from harness.reference import storage
    own = install_id + ".log"
    own_id = [n for n in names if n.startswith(install_id) and n != own]
    rest = [n for n in names if not n.startswith(install_id)]
    return [n for n in names if n == own] + storage.by_name(own_id) + storage.by_name(rest)


def name_hex(name):
    return name.encode("utf-8").hex()


@generator("logname")
def gen_logname(rows):
    from harness.reference import storage
    rng = random.Random(203)
    hexd = "0123456789abcdef"
    h16 = "0123456789abcdef"
    names = [
        h16 + ".log", h16 + ".LOG", h16 + ".Log", h16 + ".log.tmp", h16 + ".logx", h16 + "log",
        h16 + "xlog", h16 + ".lo", h16, ".log", "", "a", "0123456789abcdeF.log",
        "0123456789ABCDEF.log", "0123456789abcde.log", "0123456789abcdeg.log",
        "0123456789abcde.log.log", "0123456789abcdef0.log", h16 + "0.log",
        "0123456789abcdef.sync-conflict-20240101-120000-ABCDEFG.log", h16 + ".sync-conflict-x.log",
        h16 + ".from-1700000000000-0.log", h16 + ".log.log", " " + h16 + ".log", h16 + " .log",
        h16 + "\n.log", h16 + "\t.log", h16 + "\u00e9.log", h16 + "\u20ac.log",
        h16 + "\U0001f600.log", "\u00e90123456789abcde.log", "0123456789abcde\u00e9.log",
        "\u00e9" * 10 + ".log", "0123456789abcdef.log\u00e9", h16 + "\u00e9",
        "0123456789abcdef" + "." * 5 + "log", "g123456789abcdef.log", "0123456789abcdex.log",
        "0123456789abcde\x7f.log", "0123456789abcde/.log", "x" * 100 + ".log",
        "0" * 16 + ".log", "f" * 16 + ".log", "0" * 15 + ".log", "0" * 17 + ".log",
        "0" * 19 + ".log", "0" * 20 + ".log", "0" * 4 + ".log", "0" * 3 + ".log" + "0" * 13,
    ]
    for n in names:
        rows.append(("is", name_hex(n), "1" if storage.is_log(n) else "0"))
    for _ in range(500):
        n = "".join(rng.choice(hexd + "ABCDEFxg.-_\u00e9") for _ in range(rng.randrange(0, 30)))
        n = rng.choice(("", h16, "0123456789abcdef")) + n + rng.choice((".log", ".log", ".LOG", ""))
        rows.append(("is", name_hex(n), "1" if storage.is_log(n) else "0"))

    def sort_row(install_id, ns):
        ns = list(ns)
        rng.shuffle(ns)
        order = ref_order(ns, install_id)
        assert sorted(order) == sorted(ns) and all(storage.is_log(n) for n in ns)
        rows.append(("sort", install_id, ",".join(name_hex(n) for n in ns) or "-",
                     ",".join(name_hex(n) for n in order) or "-"))

    own = h16 + ".log"
    mine = [own, h16 + "0.log", h16 + "a.log", h16 + "a.log.log", h16 + ".sync-conflict-1.log",
            h16 + ".sync-conflict-2.log", h16 + ".from-5-0.log", h16 + ".from-5-1.log",
            h16 + ".from-10-0.log", h16 + "\u00e9.log", h16 + "z.log", h16 + "Z.log",
            h16 + "\U0001f600.log", h16 + "\x7f.log", h16 + "-.log", h16 + "..log",
            h16 + "\U00010000.log"]
    others = ["0000000000000000.log", "0123456789abcde0.log", "0123456789abcdee.log",
              "0123456789abcdf0.log", "0123456789abcdee.sync-conflict-1.log", "ffffffffffffffff.log",
              "0123456789abcdee.log.log", "00000000000000000.log", "0123456789abcdee\u00e9.log",
              "0123456789abcdef".replace("f", "e") + ".log"]
    sort_row(h16, [])
    sort_row(h16, [own])
    sort_row(h16, mine[1:2])
    sort_row(h16, mine[1:])               # the own log absent
    sort_row(h16, others)                 # no own-id log
    sort_row(h16, mine)
    sort_row(h16, mine + others)
    sort_row(h16, mine[1:] + others)
    sort_row("0000000000000000", mine + others)
    sort_row("0123456789abcdee", mine + others)
    sort_row("ffffffffffffffff", mine + others)
    for _ in range(40):
        install_id = "".join(rng.choice("01") for _ in range(16))
        pool = set()
        for _ in range(rng.randrange(0, 40)):
            head = rng.choice((install_id, install_id, "".join(rng.choice("01") for _ in range(16))))
            mid = "".join(rng.choice(".-a\u00e9\u20ac0z") for _ in range(rng.randrange(0, 4)))
            pool.add(head + mid + ".log")
        sort_row(install_id, pool)
    # many names in random order (2,000)
    install_id = "7f3a9c0e1b2d4f68"
    pool = {install_id + ".log"}
    while len(pool) < 2000:
        kind = rng.randrange(4)
        if kind == 0:
            head = install_id
        elif kind == 1:
            head = install_id[:rng.randrange(8, 16)] + "".join(rng.choice(hexd) for _ in range(16))
            head = head[:16]
        else:
            head = "".join(rng.choice(hexd) for _ in range(16))
        mid = "".join(rng.choice(".-a0z\u00e9\u20ac~") for _ in range(rng.randrange(0, 5)))
        pool.add(head + mid + ".log")
    sort_row(install_id, pool)

    for now, k in ((0, 0), (0, 1), (1, 0), (1700000000000, 0), (1700000000000, 9),
                   (1700000000000, 10), (1700000000000, 11), (9, 100), (10, 99),
                   (2 ** 63 - 1, 0), (0, 25)):
        for name in (h16 + ".log", h16 + ".sync-conflict-1.log", "ffffffffffffffff.log",
                     h16 + "\u00e9.log", h16 + ".from-1-2.log", "0000000000000000.log"):
            rows.append(("copy", name_hex(name), str(now), str(k),
                         name_hex(ref_copy_name(name, now, k))))
    for _ in range(100):
        name = "".join(rng.choice(hexd) for _ in range(16)) + rng.choice(("", ".x", "0", ".from-3-1"))
        name += ".log"
        now = rng.choice((rng.randrange(0, 10), rng.randrange(0, 2 ** 40), rng.randrange(0, 2 ** 63)))
        k = rng.randrange(0, 30)
        rows.append(("copy", name_hex(name), str(now), str(k), name_hex(ref_copy_name(name, now, k))))


# ---- hlc (WO-2.04): 0.1, 1.11, 1.12 step 3, 1.14 ----------------------------------------

LIM = 2 ** 53
INSTALL_IDS = ("0123456789abcdef", "ffffffffffffffff", "0000000000000000")


class ClockProbe(App):
    """The reference's own Install.now, App.clock_warning and merge.next_stamp,
    on a cache holding one entry at (L, C) (or none)."""

    def __init__(self, reading, big_l=None, big_c=0):
        self.clock = FakeClock(reading)
        self.edits = [] if big_l is None else [
            RefEdit(big_l, big_c, INSTALL_IDS[0], [RefWrite("x", "y", 1, b"1")])]
        self._folded = (-1, None)

    def cache_now(self, install_id):
        return next_stamp(self.cache(), self.now(), install_id)


def hlc_cases(rng):
    edge = [0, 1, 2, 3, 600000, 600001, 1765000000000, LIM - 3, LIM - 2, LIM - 1]
    readings = [-1, 0, 1, LIM - 1, LIM, LIM + 1, -2 ** 63, 2 ** 63 - 1, 2 ** 31, -2 ** 31]
    cases = []
    for big_l in edge:
        for big_c in (0, 1, LIM - 2, LIM - 1):
            for now in (big_l, big_l - 1, big_l + 1, big_l - 600000, big_l - 600001,
                        big_l + 600000):
                cases.append((big_l, big_c, now))
    for r in readings:
        for big_l in edge:
            cases.append((big_l, 0, r))
            cases.append((big_l, LIM - 1, r))
    for _ in range(3000):
        big_l = rng.choice(edge + [rng.randrange(LIM)])
        now = rng.choice([big_l, big_l - 1, big_l + 1, rng.randrange(-5, LIM + 5)])
        cases.append((big_l, rng.choice([0, 1, LIM - 2, LIM - 1, rng.randrange(LIM)]), now))
    return cases


@generator("hlc")
def gen_hlc(rows):
    rng = random.Random(204)
    for r in (-1, 0, 1, 599999, 1765000000000, LIM - 2, LIM - 1, LIM, LIM + 1, 2 ** 62,
              2 ** 63 - 1, -2 ** 63, -2 ** 31, 2 ** 31):
        rows.append(("now", str(r), str(ClockProbe(r).now())))
    for big_l, big_c, reading in hlc_cases(rng):
        # 0.1: the reading is clamped first; the C functions take what now() gave.
        install_id = rng.choice(INSTALL_IDS)
        probe = ClockProbe(reading, big_l, big_c)
        got = probe.cache_now(install_id)
        want = ("-", "-", "-") if got is None else (str(got[0]), str(got[1]), got[2])
        rows.append(("next", str(big_l), str(big_c), str(reading), install_id) + want)
        rows.append(("warn", str(big_l), str(reading), "1" if probe.clock_warning() else "0"))
    # An empty cache is (0, 0) (1.11).
    for reading in (0, 1, -1, LIM - 1, LIM):
        got = ClockProbe(reading).cache_now(INSTALL_IDS[0])
        rows.append(("next", "0", "0", str(reading), INSTALL_IDS[0], str(got[0]), str(got[1]),
                     got[2]))


# ---- entries (WO-2.07): 1.5, 1.6, 1.11, S1, S2 -------------------------------------------

# JSON text of item and field names: decoded strings with escapes, NUL, and prefixes of each other.
NAME_JSON = [b'""', b'"a"', b'"\\u0061"', b'"a\\u0000"', b'"a\\u0000b"', b'"\\u0000"', b'"ab"',
             b'"\\ud83d\\ude00"', b'"\xc3\xa9"', b'"\\u00e9"', b'"t0123456789abcdef"', b'"title"',
             b'"x\\ny"', b'"q\\"r"', b'"\\\\"']
# Values: the same number in different bytes, prefixes of each other, escapes.
VALUE_JSON = [b'1', b'10', b'1.0', b'1e0', b'100', b'"a"', b'"a\\u0000"', b'"\xc3\xa9"',
              b'"\\u00e9"', b'null', b'true', b'{"a":1}', b'{"a":1,"b":2}', b'[1,2]', b'[1, 2]',
              b'0', b'-1', b'"x"', b'"xy"']


def framed_line(j):
    return b"%08x %s\n" % (ref_line.crc32(j), j)


def entries_lines(rng, count):
    lines = []
    while len(lines) < count:
        ws = []
        for _ in range(rng.randrange(1, 4)):
            ws.append(b"[" + rng.choice(NAME_JSON) + b"," + rng.choice(NAME_JSON) + b"," +
                      rng.choice(VALUE_JSON) + b"]")
        # Few distinct stamps, so that stamps are shared and the value bytes decide.
        l = rng.choice([0, 1, 2, 2 ** 53 - 1])
        c = rng.choice([0, 1, 2 ** 53 - 1])
        d = rng.choice(["0123456789abcdef", "0123456789abcdee", "ffffffffffffffff"])
        j = ('{"l":%d,"c":%d,"d":"%s","w":[' % (l, c, d)).encode() + b",".join(ws) + b"]}"
        ln = framed_line(j)
        if ref_valid(ln):   # a repeated (item, field) in one line makes it invalid
            lines.append(ln)
    return lines


def entry_text(edit, write):
    return ":".join((write.item.encode().hex(), write.field.encode().hex(), str(edit.l),
                     str(edit.c), edit.d, write.value_bytes.hex()))


def entries_row(lines, order):
    cache = fold([ref_line.parse_line(ln) for ln in lines])
    want = ";".join(sorted(entry_text(e, w) for e, w in cache.values())) or "-"
    big_l, big_c = greatest_lc(cache)
    return ("seq", ";".join(ln.hex() for ln in lines) or "-", ",".join(map(str, order)) or "-",
            want, str(big_l), str(big_c))


@generator("entries")
def gen_entries(rows):
    rng = random.Random(207)
    pool = entries_lines(rng, 400)
    rows.append(entries_row([], []))
    for _ in range(600):
        count = rng.choice([1, 2, 2, 3, 4, 6, 8, 12])
        lines = [rng.choice(pool) for _ in range(count)]    # a line may repeat
        order = list(range(count))
        rng.shuffle(order)
        rows.append(entries_row(lines, order))
    # Same stamp, same field, values that differ only in their bytes (1.5, 0.5).
    stamp = b'{"l":5,"c":1,"d":"0123456789abcdef","w":[["a","b",%s]]}'
    for pair in ((b"1", b"1.0"), (b"1", b"10"), (b'"a"', b'"a\\u0000"'), (b"1.0", b"1e0"),
                 (b'{"a":1}', b'{"a":1,"b":2}')):
        lines = [framed_line(stamp % v) for v in pair]
        rows.append(entries_row(lines, [0, 1]))
        rows.append(entries_row(lines, [1, 0]))
    # (L, C) is taken over all entries, whichever write wins (1.11): the greatest is not the last.
    lines = [framed_line(j) for j in (
        b'{"l":9,"c":0,"d":"0123456789abcdef","w":[["a","b",1]]}',
        b'{"l":9,"c":3,"d":"0123456789abcdef","w":[["a","c",1]]}',
        b'{"l":4,"c":99,"d":"0123456789abcdef","w":[["a","d",1]]}')]
    rows.append(entries_row(lines, [2, 1, 0]))
    rows.append(entries_row(lines, [0, 2, 1]))


# ---- effective (WO-2.08): 1.6, 1.12 step 1 -------------------------------------------------

EFF_ID = "0123456789abcdef"
EFF_ITEMS = {"t": "t0123456789abcdef", "s": "s0123456789abcdef", "g": "g0123456789abcdef",
             "r": "r0123456789abcdef", "settings": "settings"}
# Items of no kind: wrong letter, short, upper case, a NUL after a valid id, "settings" plus a byte.
EFF_OTHER = ["x0123456789abcdef", "t0123", "t0123456789ABCDEF", "t0123456789abcdef\u0000",
             "settings\u0000", "Settings", ""]
EFF_VALUES = [
    b'null', b'true', b'false', b'0', b'1', b'2', b'3', b'4', b'5', b'-1', b'7', b'719', b'720',
    b'1080', b'1439', b'1440', b'1441', b'1700000000000', b'9007199254740991',
    b'9007199254740992', b'1.5', b'1.0', b'1e0', b'', b'"task"', b'"code"', b'"nothing"',
    b'"a"', b'"\\u0061"', b'""', b'" a"', b'"a "', b'"0123456789abcdef"', b'"2026-12-08"',
    b'"\xc3\xa9"', b'"\\u00e9"', b'"' + b"x" * 200 + b'"', b'"' + b"x" * 201 + b'"',
    b'"t0123456789abcdef"', b'[]', b'[1,2]', b'[480,480,480,480,480,480,480]',
    b'[480,480,480,480,480,480,1441]', b'[480,480,480,480,480,480]',
    b'{"day":"2026-12-08","part":1,"start":null,"at":5}',
    b'{"at":5,"start":null,"part":1,"day":"2026-12-08"}',
    b'{"day":"2026-12-08","part":2,"start":800,"at":5}',
    b'{"day":"2026-12-08","part":1,"start":800,"at":5}',
    b'{"day":"2026-02-30","part":1,"start":null,"at":5}',
    b'{"task":"t0123456789abcdef","by":"0123456789abcdef","start":10,"end":20}',
    b'{"end":20,"start":10,"by":"0123456789abcdef","task":"t0123456789abcdef"}',
    b'{"task":"t0123456789abcdef","by":"0123456789abcdef","start":20,"end":20}',
    b'{"task":"t0123456789abcdef","start":10}', b'{"start":10,"task":"t0123456789abcdef"}',
    b'{"a":1,"b":2}', b'{"b":2,"a":1}',
]
EFF_VALUES = [v for v in EFF_VALUES if v]
# Other bytes of a value that is equal to it by 0.6 (0.5, 0.6).
EFF_ALT = {
    b'1': [b'1.0', b'1e0', b' 1', b'10e-1'], b'0': [b'-0', b'0.0', b'0e5'],
    b'"a"': [b'"\\u0061"'], b'"\xc3\xa9"': [b'"\\u00e9"'], b'"task"': [b'"\\u0074ask"'],
    b'[1,2]': [b'[1, 2]', b'[1.0,2]'],
    b'{"a":1,"b":2}': [b'{"b":2,"a":1}', b'{ "a" : 1.0, "b":2 }'],
    b'[480,480,480,480,480,480,480]': [b'[480.0,480,480,480,480,480,4.8e2]'],
    b'{"day":"2026-12-08","part":1,"start":null,"at":5}': [
        b'{"at":5,"start":null,"part":1,"day":"2026-12-08"}'],
    b'null': [b' null '], b'true': [b'true '],
}


def json_dump_ref(value):
    import json as pyjson
    return pyjson.dumps(value, ensure_ascii=False, separators=(",", ":")).encode()


def eff_line(item, field, value):
    import json as pyjson
    j = (b'{"l":5,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
         % (pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), value))
    return framed_line(j)


def eff_rows(rows, item, field, value, candidates):
    """Rows for one (item, field) and its entry (None: no entry)."""
    from harness.reference.install import Install
    inst = Install(EFF_ID, FakeClock(), None)
    ln = None
    if value is not None:
        ln = eff_line(item, field, value)
        if not inst.apply_line(ln):     # a value or name no valid line can carry
            return
    try:
        got = inst.value(item, field)
        want = hx(json_dump_ref(got))
    except KeyError:
        want = "-"
    base = (hx(item.encode()), hx(field.encode()), hx(ln) if ln else "-")
    rows.append(("value",) + base + (want,))
    for cand in candidates:
        try:
            parsed = ref_parse(cand)
        except ref_line.Invalid:
            continue
        try:
            same = "0" if inst._kept(inst.cache(), [(item, field, parsed)]) else "1"
        except KeyError:
            same = "0"      # no entry and no default: never the same
        rows.append(("same",) + base + (hx(cand), same))


@generator("effective")
def gen_effective(rows):
    rng = random.Random(208)
    from harness.reference import items as ref_items
    # The kinds before the device item (2.5a): its phase is the last (TEST-11).
    all_fields = sorted({f for k, fs in ref_items.FIELDS.items() if k != "d" for f in fs})
    for kind, item in EFF_ITEMS.items():
        own = list(ref_items.FIELDS[kind])
        for field in all_fields + ["zzz", "Title", "title\u0000", ""]:
            if field in own:
                pool = EFF_VALUES
            else:
                pool = rng.sample(EFF_VALUES, 5) + [b'""', b'0']      # an unknown field
            entries = [None] + pool
            for value in entries:
                cands = []
                if value is not None:
                    cands = [value] + EFF_ALT.get(value, [])
                dflt = ref_items.FIELDS[kind].get(field)
                if dflt is not None:
                    cands.append(json_dump_ref(dflt[1]))
                cands += rng.sample(EFF_VALUES, 3)
                eff_rows(rows, item, field, value, cands)
    for item in EFF_OTHER:
        for field in ("title", "budget", "zzz", "seg"):
            for value in (None, b'"a"', b'1', b'null'):
                eff_rows(rows, item, field, value, [b'"a"', b'1', b'null', b'""'])
    # The trap of WO-2.08: "" is not an allowed title, and a write of "" to a task with no entry
    # is dropped, for it equals the default.
    eff_rows(rows, EFF_ITEMS["t"], "title", None, [b'""', b'"x"'])
    eff_rows(rows, EFF_ITEMS["t"], "title", b'""', [b'""', b'"x"'])
    # 2.5a, the device item (docs/PLAN.md D-D; TEST-11: after the phases above): its `name`
    # is a title; any other field is unknown, and a "d" id that is no install id is no item.
    device = "d0123456789abcdef"
    for field in ("name", "title", "budget", "zzz"):
        pool = EFF_VALUES if field == "name" else rng.sample(EFF_VALUES, 5) + [b'""', b'0']
        for value in [None] + pool:
            cands = [] if value is None else [value] + EFF_ALT.get(value, [])
            if field == "name":
                cands.append(b'""')
            cands += rng.sample(EFF_VALUES, 3)
            eff_rows(rows, device, field, value, cands)
    for item in ("d0123456789ABCDEF", "d0123"):
        eff_rows(rows, item, "name", b'"a"', [b'"a"', b'""'])


# ---- record (WO-3.03): 1.6, 2.1, 2.2, 2.5, 10.6 ---------------------------------------------

# Candidates beyond gen_values': what a record decodes in a way that could go wrong.
REC_EXTRA = [
    b'"a\\u0000b"', b'"\\u0000"', b'"\xf0\x9f\x98\x80"', b'"\\ud83d\\ude00"', b'"\xc3\xa9"',
    b'"\\u0063ode"', b'"\\u0050"', b'"x\\u0000"', b'"t0123456789abcdef"', b'""',
    b'"' + b"\xc3\xa9" * 200 + b'"', b'"s0123456789abcdef"', b'"\\u00e9\\u0000\\u00e9"',
    b'0', b'9007199254740991', b'1440', b'1', b'3', b'null', b'true', b'false',
    b'{"day":"2028-02-29","part":3,"start":1439,"at":9007199254740991}',
    b'{"day":"1970-01-01","part":0,"start":null,"at":0}',
    b'{"day":"9999-12-31","part":1,"start":0,"at":0}',
    b'{"day":"2026-12-0\\u0037","part":2,"start":720,"at":5}',
    b'{"at":7,"start":1079,"part":2,"day":"2026-12-07"}',
    b'{"at":7,"start":1080,"part":3,"day":"2026-12-07"}',
    b'{"at":7,"start":719,"part":1,"day":"2026-12-07"}',
    b'{"at":7,"start":null,"part":3,"day":"2026-12-07"}',
    b'[0,0,0,0,0,0,0]', b'[1440,1440,1440,1440,1440,1440,1440]', b'[1,2,3,4,5,6,7]',
    b'[480,0,480,1440,480,1,480]',
]


def record_candidates():
    rng = random.Random(303)
    cand = value_candidates(random.Random(116)) + REC_EXTRA
    seen, out = set(), []
    for c in cand:
        if c not in seen:
            seen.add(c)
            out.append(c)
    return out, rng


def _rec_install(item, ops):
    """An install with one write per op, each newer than the one before."""
    import json as pyjson
    from harness.reference.install import Install
    inst = Install(EFF_ID, FakeClock(), None)
    for i, (field, value) in enumerate(ops):
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
             % (i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), value))
        if not inst.apply_line(framed_line(j)):
            return None
    return inst


def _rec_text(v):
    return hx(v.encode("utf-8"))


def _rec_expected(kind, inst, item):
    val = inst.value
    if kind == "task":
        place = val(item, "place")
        place_text = "-" if place is None else "%s/%d/%d/%d" % (
            place["day"], place["part"], -1 if place["start"] is None else place["start"],
            place["at"])
        done = val(item, "done")
        return (_rec_text(val(item, "title")), str(val(item, "created")),
                str(items.ICONS.index(val(item, "icon"))), str(val(item, "prio")), place_text,
                str(val(item, "len")), "-" if done is None else str(done), str(val(item, "kept")),
                "1" if val(item, "deleted") else "0")
    if kind == "step":
        return (_rec_text(val(item, "task")), _rec_text(val(item, "title")), str(val(item, "pos")),
                "1" if val(item, "done") else "0", "1" if val(item, "deleted") else "0")
    return (",".join(str(n) for n in val(item, "budget")),)


@generator("record")
def gen_record(rows):
    cand, rng = record_candidates()
    item_of = {"task": EFF_ITEMS["t"], "step": EFF_ITEMS["s"], "budget": "settings"}
    kind_of = {"task": "t", "step": "s", "budget": "settings"}
    names = {k: list(items.FIELDS[kind_of[k]]) for k in item_of}
    unknown = {"task": ["seg", "run", "Title", "titl", "title\u0000", ""],
               "step": ["seg", "Task", "pos "], "budget": ["title", "budgets", "Budget"]}

    def row(kind, ops):
        item = item_of[kind]
        inst = _rec_install(item, ops)
        assert inst is not None, (kind, ops)
        text = ";".join(hx(f.encode("utf-8")) + ":" + hx(v) for f, v in ops) or "-"
        rows.append(("record", kind, text) + _rec_expected(kind, inst, item))

    def ok(kind, field, v):
        try:
            return items.allowed(item_of[kind], field, ref_parse(v))
        except ref_line.Invalid:
            return False

    for kind in item_of:
        row(kind, [])                                       # the defaults after init
        for field in names[kind]:
            allowed_values = [v for v in cand if ok(kind, field, v)]
            assert allowed_values, (kind, field)
            for v in allowed_values:
                row(kind, [(field, v)])
        for field in unknown[kind]:                         # a field the kind does not have
            for v in (b'"x"', b'1', b'null', b'{"a":1}'):
                row(kind, [(field, v)])
        # Several fields set one after the other on one record; a field twice.
        pools = {f: [v for v in cand if ok(kind, f, v)] for f in names[kind]}
        for _ in range({"task": 700, "step": 500, "budget": 80}[kind]):
            ops = []
            for _ in range(rng.randrange(2, 9)):
                if rng.random() < 0.12:
                    ops.append((rng.choice(unknown[kind]), rng.choice(cand)))
                else:
                    f = rng.choice(names[kind])
                    ops.append((f, rng.choice(pools[f])))
            row(kind, ops)
    # 10.6: the icon list in its order, and names that are not icons.
    for i, name in enumerate(items.ICONS):
        rows.append(("icon", hx(name.encode()), str(i)))
    for bad in ("Task", "", "task ", " task", "tasks", "tas", "TASK", "task\u0000", "peopl",
                "people\u0000", "é", "ta\u0000sk"):
        rows.append(("icon", hx(bad.encode("utf-8")), "-1"))
    # wp_values_int: an integer of 0.6 with 0 <= v < 2^53, from the reference's is_time.
    for v in cand + [b'12', b'007'[1:], b'9007199254740990', b'-9007199254740991', b'0.5e1']:
        try:
            parsed = ref_parse(v)
        except ref_line.Invalid:
            continue
        rows.append(("int", hx(v), str(parsed) if items.is_time(parsed) else "-"))


# ---- views (WO-3.04): 10.1, 10.2 ----------------------------------------------------------

class _BareViews(views.Views):
    """The reference's views with refresh switched off: the private transitions
    of 10.2 on a bare Ui, and whether a transition closed a task view."""

    def __init__(self, day):
        self.ui = views.Ui(day)
        self.closed = False
        self.minutes = 0

    def usually(self, task):
        return self.minutes

    def _close_task(self):
        if self.ui.task is not None:
            self.closed = True
        super()._close_task()

    def transition(self, op, args):
        """One transition of 10.2 by its name; True when it closed a task view."""
        self.closed = False
        if op == "go":
            self._go(("day", "todo", "settings")[args[0]], args[1])
        elif op == "open_note":
            self.minutes = args[2]
            self._perform("open_note", (args[0], bool(args[1])))
        elif op == "open_panel":
            self._perform(op, args or (self.ui.day,))      # no day: the first day shown
        else:
            self._perform(op, args)
        return self.closed

    def state(self):
        ui = self.ui
        return (str(VIEW_NUMBER[ui.view]), ui.day, ui.task or "-", "1" if ui.panel else "0",
                ui.note[0] if ui.note else "-", str(ui.note[1]) if ui.note else "0",
                ui.panel or "-", str(ui.days))


VIEW_NUMBER = {"day": 0, "todo": 1, "settings": 2}
VIEW_TASKS = ["t0123456789abcdef", "t00000000000000a1", "tfedcba9876543210", "t1111111111111111"]
VIEW_DAYS = ["1970-01-01", "1970-01-02", "2026-12-07", "2026-12-08", "2028-02-29", "9999-12-30",
             "9999-12-31", "2026-12-06"]


def view_op(rng):
    """A random transition: (name, args)."""
    pick = rng.choices(
        ("go", "show_previous_day", "show_next_day", "open_task", "close_task", "open_panel",
         "close_panel", "open_note", "close_note"), (12, 8, 8, 15, 6, 10, 5, 20, 6))[0]
    if pick == "go":
        return pick, (rng.randrange(3), rng.choice(VIEW_DAYS))
    if pick == "open_task":
        return pick, (rng.choice(VIEW_TASKS),)
    if pick == "open_note":
        return pick, (rng.choice(VIEW_TASKS[:2]), rng.randrange(2),
                      rng.choice((5, 15, 30, 45, 90, 480, 1440)))
    return pick, ()


def view_args_text(op, args):
    if op == "open_panel" and args:
        return (args[0], "-", "-")
    if op == "set_day_count":
        return (str(args[0]), "-", "-")
    if op == "go":
        return (str(args[0]), args[1], "-")
    if op == "open_task":
        return (args[0], "-", "-")
    if op == "open_note":
        return (args[0], str(args[1]), str(args[2]))
    return ("-", "-", "-")


def view_sequence(rows, number, day, ops):
    bare = _BareViews(day)
    rows.append(("init", str(number), day) + bare.state())
    for op, args in ops:
        flag = bare.transition(op, args)
        rows.append(("step", str(number), op) + view_args_text(op, args)
                    + ("1" if flag else "0",) + bare.state())


@generator("views")
def gen_views(rows):
    rng = random.Random(304)
    number = 0
    for _ in range(2000):                   # 2,000 random sequences of 40 transitions
        number += 1
        view_sequence(rows, number, rng.choice(VIEW_DAYS), [view_op(rng) for _ in range(40)])
    t0, t1 = VIEW_TASKS[:2]
    fixed = [
        # the edges: the first and the last day are not left by going further
        ("1970-01-01", [("show_previous_day", ())] * 3 + [("show_next_day", ())]),
        ("9999-12-31", [("show_next_day", ())] * 3 + [("show_previous_day", ())]),
        ("1970-01-01", [("open_task", (t0,)), ("show_previous_day", ()), ("show_next_day", ())]),
        ("9999-12-31", [("open_panel", ()), ("show_next_day", ()), ("show_previous_day", ())]),
        # going where the user is closes nothing, not even the panel; another view, same day does
        ("2026-12-07", [("open_panel", ()), ("go", (0, "2026-12-07")), ("go", (1, "2026-12-07")),
                        ("go", (0, "2026-12-07"))]),
        ("2026-12-07", [("open_task", (t0,)), ("go", (0, "2026-12-07")), ("go", (2, "2026-12-07")),
                        ("go", (0, "2026-12-08")), ("go", (0, "2026-12-08"))]),
        # the note: in the task view it keeps the task view, on a card it closes it
        ("2026-12-07", [("open_task", (t0,)), ("open_note", (t0, 1, 30)), ("close_task", ())]),
        ("2026-12-07", [("open_task", (t0,)), ("open_note", (t0, 0, 30)), ("close_note", ())]),
        ("2026-12-07", [("open_task", (t0,)), ("open_note", (t1, 1, 15)),
                        ("open_note", (t1, 1, 45)), ("open_note", (t0, 1, 45)),
                        ("open_note", (t0, 0, 5))]),
        # reopening the same note keeps its N
        ("2026-12-07", [("open_note", (t0, 0, 30)), ("open_note", (t0, 0, 90)),
                        ("open_note", (t0, 1, 15)), ("open_note", (t1, 0, 90)),
                        ("open_note", (t0, 0, 90))]),
        # the panel and the task view exclude each other and the note
        ("2026-12-07", [("open_panel", ()), ("open_panel", ()), ("open_task", (t0,)),
                        ("open_task", (t0,)), ("open_task", (t1,)), ("open_panel", ()),
                        ("open_note", (t0, 0, 30)), ("close_panel", ()), ("close_note", ())]),
        ("2026-12-07", [("close_task", ()), ("close_panel", ()), ("close_note", ())]),
    ]
    for day, ops in fixed:
        number += 1
        view_sequence(rows, number, day, ops)
    # Design views (docs/PLAN.md D-V-1, D-V-3; TEST-11: after the phases above): the number of
    # days shown and the panel of a day other than the first.
    for _ in range(300):
        number += 1
        first = rng.choice(VIEW_DAYS)
        ops = []
        for _ in range(40):
            r = rng.random()
            if r < 0.15:
                ops.append(("set_day_count", (rng.choice((1, 3, 14)),)))
            elif r < 0.35:
                ops.append(("open_panel", (rng.choice(VIEW_DAYS + [first]),)))
            else:
                ops.append(view_op(rng))
        view_sequence(rows, number, first, ops)


# ---- storage (H11): the scenarios of harness/ctests/scenario.h ----------------

@generator("storage")
def gen_storage(rows):
    from harness.vectors import storage_scenarios
    storage_scenarios.generate(rows)


# ---- golden (WO-2.14): the committed golden folders of harness/golden ---------------

@generator("golden")
def gen_golden(rows):
    """harness/golden/golden.tsv is written by harness/golden/make.py and
    committed; it goes next to the other vectors so that the checks that
    run without Python (Wine, the emulator) find it."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "golden", "golden.tsv")
    with open(path, encoding="utf-8", newline="") as f:
        for text in f.read().split("\n"):
            if text and not text.startswith("#"):
                rows.append(tuple(text.split("\t")))


# ---- Wave 2 of M3 (WO-3.05, WO-3.06, WO-3.07) -------------------------------------------

def _w2_install(writes):
    """An install holding `writes` [(item, field, python value)], each in a line of its own with
    a newer stamp than the one before.  Values are written as 1.12 step 4 writes them."""
    import json as pyjson
    from harness.reference.install import Install
    inst = Install(EFF_ID, FakeClock(), None)
    for i, (item, field, value) in enumerate(writes):
        text = value if isinstance(value, bytes) else ref_line.value_text(value).encode("utf-8")
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
             % (i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), text))
        assert inst.apply_line(framed_line(j)), (item, field, value)
    return inst


# ---- items (WO-3.05): 1.6, 2.1, 2.2, 2.5, 2.6 --------------------------------------------

ITEMS_TASKS = ["t0000000000000001", "t0000000000000010", "t00000000000000a0", "t00000000000000a",
               "t0123456789abcdef", "t0123456789abcdee", "tffffffffffffffff", "t00000000000000aa"]
ITEMS_TASKS = [t for t in ITEMS_TASKS if len(t) == 17]
ITEMS_STEPS = ["s0000000000000001", "s0000000000000002", "s00000000000000b0", "s0123456789abcdef",
               "s0123456789abcdee", "sffffffffffffffff", "s00000000000000bb", "s1000000000000000"[:17]]
ITEMS_OTHER = ["g0123456789abcdef", "r0123456789abcdef", "settings", "x0123456789abcdef", "t0123",
               "T0123456789abcdef", "t0123456789abcdef\u0000", "settings\u0000", "Settings", "t0123456789abcdeg"]
ITEMS_EXTRA = "t00000000000000ff"
ITEMS_EXTRA_STEP = "s00000000000000ff"


def _items_dump(inst):
    """Tasks, steps and budget as the C check reads them (items.tsv)."""
    tids = inst.task_ids()
    sids = inst.step_ids()
    val = inst.value
    trecs = []
    for t in tids:
        place = val(t, "place")
        place_text = "-" if place is None else "%s/%d/%d/%d" % (
            place["day"], place["part"], -1 if place["start"] is None else place["start"],
            place["at"])
        done = val(t, "done")
        steps = inst.steps(t)
        trecs.append(":".join((
            t, _rec_text(val(t, "title")), str(val(t, "created")),
            str(items.ICONS.index(val(t, "icon"))), str(val(t, "prio")), place_text,
            str(val(t, "len")), "-" if done is None else str(done), str(val(t, "kept")),
            "1" if val(t, "deleted") else "0", "1" if inst.visible(t) else "0",
            str(len(steps)), str(sum(1 for s in steps if val(s, "done"))))))
    srecs = []
    for s in sids:
        task = val(s, "task")
        srecs.append(":".join((
            s, _rec_text(task), _rec_text(val(s, "title")), str(val(s, "pos")),
            "1" if val(s, "done") else "0", "1" if val(s, "deleted") else "0",
            "1" if inst.step_visible(s) else "0",
            str(tids.index(task)) if task in tids else "-")))
    budget = ",".join(str(n) for n in val("settings", "budget"))
    return (";".join(trecs) or "-", ";".join(srecs) or "-", budget)


_ITEMS_POOLS = {}


def _items_pools(cand):
    """The candidates each field of a task and of a step allows, by kind and field.  The same for
    every row of one candidate list, so worked out once: it parses every candidate for every
    field (half a minute when done per row)."""
    if cand not in _ITEMS_POOLS:
        parsed = []
        for v in cand:
            try:
                parsed.append((v, ref_parse(v)))
            except ref_line.Invalid:
                pass
        by_kind = {"t": {}, "s": {}}
        for kind, fs in (("t", items.FIELDS["t"]), ("s", items.FIELDS["s"])):
            for f in fs:
                ok = []
                for v, x in parsed:
                    try:
                        if items.allowed("t0123456789abcdef" if kind == "t" else
                                         "s0123456789abcdef", f, x):
                            ok.append(v)
                    except ref_line.Invalid:
                        pass
                by_kind[kind][f] = ok
        _ITEMS_POOLS[cand] = by_kind
    return _ITEMS_POOLS[cand]


def _items_lines(rng, cand):
    """Random lines of tasks, steps, settings, other kinds and ids, allowed and not."""
    import json as pyjson
    task_fields = list(items.FIELDS["t"]) + ["zz", "Title", "seg"]
    step_fields = list(items.FIELDS["s"]) + ["zz", "Task"]
    step_tasks = []
    for t in ITEMS_TASKS:
        step_tasks += [t, t, t + "\u0000", t + "0", t[:-1], t.upper()]
    step_tasks += ["", "settings", "x", "s0123456789abcdef", "t" * 40, "g0123456789abcdef"]
    by_kind = _items_pools(tuple(cand))
    lines = []
    for _ in range(rng.randrange(4, 14)):
        ws, seen = [], set()
        for _ in range(rng.randrange(1, 5)):
            r = rng.random()
            if r < 0.40:
                item = rng.choice(ITEMS_TASKS)
                field = rng.choice(task_fields)
                pool = by_kind["t"].get(field, [])
            elif r < 0.75:
                item = rng.choice(ITEMS_STEPS)
                field = rng.choice(step_fields)
                pool = by_kind["s"].get(field, [])
                if field == "task":
                    pool = [pyjson.dumps(x).encode() for x in step_tasks]
            elif r < 0.85:
                item, field, pool = "settings", rng.choice(["budget", "budget", "title"]), \
                    by_kind["t"]["place"]
                if field == "budget":
                    pool = [b"[480,480,480,480,480,480,480]", b"[1,2,3,4,5,6,7]",
                            b"[0,0,0,0,0,0,1440]", b"[0,0,0,0,0,0,1441]", b"[1,2]"]
            else:
                item = rng.choice(ITEMS_OTHER)
                field = rng.choice(["title", "budget", "seg", "run", "task", "done"])
                pool = [b'"x"', b"1", b"null", b"[480,480,480,480,480,480,480]"]
            if (item, field) in seen:
                continue
            seen.add((item, field))
            # Mostly an allowed value, sometimes any candidate.
            if pool and rng.random() < 0.7:
                value = rng.choice(pool)
            else:
                value = rng.choice(cand)
            ws.append(b"[" + pyjson.dumps(item).encode() + b"," + pyjson.dumps(field).encode() +
                      b"," + value + b"]")
        if not ws:
            continue
        l = rng.choice([1, 2, 3, 3, 7, 12])
        c = rng.choice([0, 1, 2])
        d = rng.choice(["0123456789abcdef", "0123456789abcdee", "ffffffffffffffff"])
        j = ('{"l":%d,"c":%d,"d":"%s","w":[' % (l, c, d)).encode() + b",".join(ws) + b"]}"
        ln = framed_line(j)
        if ref_valid(ln):
            lines.append(ln)
    # Deliberate writes, so that visible tasks and steps with ticked steps are common.
    for _ in range(rng.randrange(3, 9)):
        item = rng.choice(ITEMS_TASKS + ITEMS_STEPS)
        ws = []
        if item[0] == "t":
            ws = [(item, "title", b'"x"')]
            if rng.random() < 0.15:
                ws.append((item, "deleted", b"true"))
        else:
            ws = [(item, "task", pyjson.dumps(rng.choice(ITEMS_TASKS)).encode()),
                  (item, "title", b'"y"')]
            if rng.random() < 0.5:
                ws.append((item, "done", rng.choice([b"true", b"false"])))
            if rng.random() < 0.15:
                ws.append((item, "deleted", b"true"))
        body = b",".join(b"[" + pyjson.dumps(i).encode() + b"," + pyjson.dumps(f).encode() +
                         b"," + v + b"]" for i, f, v in ws)
        ln = framed_line(b'{"l":%d,"c":0,"d":"0123456789abcdef","w":[' % rng.choice([4, 8, 13])
                         + body + b"]}")
        if ref_valid(ln):
            lines.append(ln)
    return lines


def _items_extra():
    import json as pyjson
    ws = [(ITEMS_EXTRA, "title", b'"Extra"'), (ITEMS_EXTRA, "created", b"1"),
          (ITEMS_EXTRA_STEP, "task", pyjson.dumps(ITEMS_EXTRA).encode()),
          (ITEMS_EXTRA_STEP, "title", b'"e"'), (ITEMS_EXTRA_STEP, "pos", b"1"),
          (ITEMS_EXTRA_STEP, "done", b"true"), ("settings", "budget", b"[1,2,3,4,5,6,7]")]
    body = b",".join(b"[" + pyjson.dumps(i).encode() + b"," + pyjson.dumps(f).encode() + b"," + v +
                     b"]" for i, f, v in ws)
    return framed_line(b'{"l":99,"c":9,"d":"0123456789abcdef","w":[' + body + b"]}")


def _items_row(lines, extra):
    from harness.reference.install import Install
    inst = Install(EFF_ID, FakeClock(), None)
    for ln in lines:
        assert inst.apply_line(ln)
    a = _items_dump(inst)
    assert inst.apply_line(extra)
    b = _items_dump(inst)
    return ("items", ";".join(ln.hex() for ln in lines) or "-", extra.hex()) + a + b


@generator("items")
def gen_items(rows):
    rng = random.Random(305)
    cand, _ = record_candidates()
    extra = _items_extra()
    # The line the check applies to change the cache's token without changing a value.
    rows.append(("bump", framed_line(b'{"l":1,"c":0,"d":"0123456789abcdef",'
                                     b'"w":[["zzbump","zz",1]]}').hex()))
    rows.append(_items_row([], extra))
    # A step of a task that is invisible, deleted, missing, or not a task id (2.6).
    def three(task_ops, step_ops):
        writes = [(t, f, v) for t, f, v in task_ops] + [(s, f, v) for s, f, v in step_ops]
        lines = []
        for i, (item, field, value) in enumerate(writes):
            import json as pyjson
            text = value if isinstance(value, bytes) else ref_line.value_text(value).encode()
            lines.append(framed_line(
                b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
                % (i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), text)))
        rows.append(_items_row(lines, extra))
    T0, T1, T2 = ITEMS_TASKS[0], ITEMS_TASKS[1], ITEMS_TASKS[2]
    S0, S1, S2, S3 = ITEMS_STEPS[:4]
    three([(T0, "title", "a"), (T1, "title", "b"), (T1, "deleted", True), (T2, "title", "")],
          [(S0, "task", T0), (S0, "title", "s"), (S1, "task", T1), (S1, "title", "s"),
           (S2, "task", T2), (S2, "title", "s"), (S3, "task", "tffffffffffffffe"),
           (S3, "title", "s")])
    three([(T0, "title", "a")],
          [(S0, "task", T0 + "\u0000"), (S0, "title", "s"), (S1, "task", "settings"),
           (S1, "title", "s"), (S2, "task", S3), (S2, "title", "s"), (S3, "task", T0[:-1]),
           (S3, "title", "s")])
    three([(T0, "title", "a")],
          [(S0, "task", T0), (S0, "title", "s"), (S0, "done", True), (S1, "task", T0),
           (S1, "title", "s"), (S1, "done", True), (S1, "deleted", True), (S2, "task", T0),
           (S2, "title", "s")])
    for _ in range(300):
        rows.append(_items_row(_items_lines(rng, cand), extra))


# ---- lists (WO-3.06): 0.3, 4.1, 4.2, 4.3, 10.2, 10.7 ----------------------------------------

LISTS_TASKS = ["t0000000000000001", "t0000000000000002", "t00000000000000a1", "t00000000000000a2",
               "t0123456789abcdef", "t0123456789abcdee", "t1000000000000000", "tffffffffffffffe",
               "tfffffffffffffff0", "t0000000000000000"]
LISTS_TASKS = [t for t in LISTS_TASKS if len(t) == 17]
LISTS_STEPS = ["s0000000000000001", "s0000000000000002", "s0000000000000003", "s00000000000000a1",
               "s00000000000000a2", "s0123456789abcdef", "s0123456789abcdee", "sffffffffffffffe",
               "sfffffffffffffff0", "s0000000000000000", "s1000000000000000", "s0000000000000010"]
LISTS_STEPS = [s for s in LISTS_STEPS if len(s) == 17]
LISTS_DAYS = ["2026-12-07", "2026-12-08"]


def _lists_install(rng):
    writes = []
    for t in rng.sample(LISTS_TASKS, rng.randrange(2, len(LISTS_TASKS) + 1)):
        r = rng.random()
        writes.append((t, "title", "x" if r > 0.12 else ""))
        writes.append((t, "created", rng.choice([0, 1, 1, 2, 5])))
        writes.append((t, "prio", rng.choice([0, 1, 2, 3, 3])))
        if rng.random() < 0.8:
            writes.append((t, "len", rng.choice([0, 15, 60])))
        if rng.random() < 0.3:
            writes.append((t, "done", 9))
        if rng.random() < 0.08:
            writes.append((t, "deleted", True))
        if rng.random() < 0.7:
            start = rng.choice([None, None, 100, 100, 719, 720, 800, 1079, 1080, 1300])
            part = rng.randrange(4) if start is None else items.part_of(start)
            writes.append((t, "place", {"day": rng.choice(LISTS_DAYS + [LISTS_DAYS[0]]),
                                        "part": part, "start": start,
                                        "at": rng.choice([5, 5, 6, 7])}))
    tids = sorted({w[0] for w in writes})
    for s in rng.sample(LISTS_STEPS, rng.randrange(0, len(LISTS_STEPS) + 1)):
        writes.append((s, "task", rng.choice(tids + tids + ["", "t0000000000000fff", "settings"])))
        r = rng.random()
        writes.append((s, "title", "y" if r > 0.12 else ""))
        writes.append((s, "pos", rng.choice([0, 1, 2, 2, 3, 5, 9007199254740991])))
        if rng.random() < 0.3:
            writes.append((s, "done", True))
        if rng.random() < 0.08:
            writes.append((s, "deleted", True))
    return _w2_install(writes)


def _lists_task_text(inst, t, with_pos=False):
    place = inst.value(t, "place")
    place_text = "-" if place is None else "%s/%d/%d/%d" % (
        place["day"], place["part"], -1 if place["start"] is None else place["start"], place["at"])
    done = inst.value(t, "done")
    fields = (t, str(inst.value(t, "created")), str(inst.value(t, "prio")),
              "1" if inst.visible(t) else "0", place_text, "0" if done is None else str(done))
    if with_pos:
        fields += (str(inst.value(t, "pos")),)
    return ":".join(fields)


def _id_list(ids):
    return ",".join(ids) or "-"


@generator("lists")
def gen_lists(rows):
    rng = random.Random(306)
    from harness.reference import screen as ref_screen
    from harness.reference import lists as ref_lists
    from harness.reference import storage as ref_storage
    # labels (10.2 headings, 4.1 group headings, 10.7 priority text and step text, section 1).
    for i, name in enumerate(ref_screen.PART_HEADINGS):
        rows.append(("label_part", str(i), hx(name.encode())))
    for prio, name in ref_lists.TODO_GROUPS:
        rows.append(("label_group", str(prio), hx(name.encode())))
    rows.append(("label_done", hx(b"Done")))
    for prio in range(4):
        name = ref_screen.PRIORITIES.get(prio)
        rows.append(("label_priority", str(prio), hx(name.encode()) if name else "-"))
    for name, text in (("unavailable", ref_storage.BANNER), ("clock", ref_storage.CLOCK_WARNING),
                       ("folder_error", ref_storage.CANNOT_USE)):
        rows.append(("label_fixed", name, hx(text.encode())))
    for done, total in ((0, 0), (0, 1), (1, 1), (3, 12), (12, 12), (9, 10), (10, 99), (100, 1000),
                        (123456789, 9876543210), (2 ** 32, 2 ** 40), (2 ** 53, 2 ** 53 + 1)):
        rows.append(("label_steps", str(done), str(total), hx(("%d/%d" % (done, total)).encode())))
    for number in range(520):
        inst = _lists_install(rng)
        tids = inst.task_ids()
        shuffle = list(range(len(tids)))
        if number % 2:
            rng.shuffle(shuffle)
        arranged = [tids[i] for i in shuffle]
        text = ";".join(_lists_task_text(inst, t) for t in arranged) or "-"
        rows.append(("todo", text, _todo_want(inst), str(inst.today_start())))
        for day in LISTS_DAYS + ["1970-01-01"]:
            parts = inst.day_parts(day)
            rows.append(("day", day, text, "|".join(_id_list(p) for p in parts)))
        # 4.3: step records with the task_index of the reference.
        sids = inst.step_ids()
        order2 = list(sids)
        rng.shuffle(order2)
        srecs = []
        for s in order2:
            task = inst.value(s, "task")
            srecs.append("%s:%s:%d:%s" % (s, str(tids.index(task)) if task in tids else "-",
                                          inst.value(s, "pos"),
                                          "1" if inst.step_visible(s) else "0"))
        want_steps = "|".join(_id_list(inst.steps(t)) for t in tids)
        rows.append(("steps", str(len(tids)), ";".join(srecs) or "-", want_steps or "-"))
    # The hand order (3.6, docs/PLAN.md D-O-1): tasks with `pos`, the task's seventh field.  A
    # new phase goes last (TEST-11).
    hand = random.Random(4061)
    for number in range(400):
        inst = _lists_install(hand)
        for t in inst.task_ids():
            if hand.random() < 0.6:
                inst.apply_line(_lists_pos_line(t, hand.choice([0, 1, 1, 2, 3, 5, 2 ** 53 - 1])))
        tids = inst.task_ids()
        arranged = list(tids)
        if number % 2:
            hand.shuffle(arranged)
        text = ";".join(_lists_task_text(inst, t, True) for t in arranged) or "-"
        rows.append(("todo", text, _todo_want(inst), str(inst.today_start())))
        for day in LISTS_DAYS:
            rows.append(("day", day, text, "|".join(_id_list(p) for p in inst.day_parts(day))))
    # The "Done" group (4.1): tasks on the To-do list ticked before, at and after the start of
    # today, some at the same time (by id), with and without `pos`.  A new phase goes last
    # (TEST-11).
    done_rng = random.Random(4011)
    for number in range(400):
        inst = _lists_install(done_rng)
        start = inst.today_start()
        for i, t in enumerate(inst.task_ids()):
            if done_rng.random() < 0.5:
                when = done_rng.choice([9, start - 1, start, start, start + 1, start + 60000,
                                        start + 86399999, 2 ** 53 - 1])
                line = b'{"l":%d,"c":0,"d":"0123456789abcdef","w":[["%s","done",%d]]}' % (
                    200 + i, t.encode(), when)
                inst.apply_line(framed_line(line))
            if done_rng.random() < 0.3:
                inst.apply_line(_lists_pos_line(t, done_rng.choice([1, 2, 3])))
        arranged = list(inst.task_ids())
        done_rng.shuffle(arranged)
        text = ";".join(_lists_task_text(inst, t, True) for t in arranged) or "-"
        rows.append(("todo", text, _todo_want(inst), str(start)))


def _todo_want(inst):
    """4.1: the ids of the five groups, "High" first and "Done" last, joined by '|'."""
    from harness.reference import lists as ref_lists
    todo = {h: g for h, g in inst.todo_list()}
    heads = [h for _, h in ref_lists.TODO_GROUPS] + ["Done"]
    return "|".join(_id_list(todo.get(h, [])) for h in heads)


def _lists_pos_line(task, pos):
    return framed_line(b'{"l":99,"c":0,"d":"0123456789abcdef","w":[["%s","pos",%d]]}'
                       % (task.encode(), pos))


# ---- newvalue (WO-3.07): 1.12 step 4, 3.3, 3.6, 3.7, 3.8, 3.9 ---------------------------

def _place_text(place):
    if place is None:
        return "-"
    return "%s/%d/%d/%d" % (place["day"], place["part"],
                            -1 if place["start"] is None else place["start"], place["at"])


def _value_bytes_of_line(item, field, value):
    """The bytes of the value of a write as the reference's write_line makes them."""
    ln = ref_line.write_line(1, 0, "0123456789abcdef", [(item, field, value)])
    return ref_line.parse_line(ln).writes[0].value_bytes


def _task_with_place(place):
    task = "t0123456789abcdef"
    writes = [(task, "title", "x")]
    if place is not None:
        writes.append((task, "place", place))
    return task, _w2_install(writes)


@generator("newvalue")
def gen_newvalue(rows):
    rng = random.Random(307)
    from harness.reference.install import Install
    from harness.fakes.interfaces import FakeRandom
    # 3.3, 3.9: clamps.
    for v in (-10 ** 12, -10 ** 9, -1441, -1, 0, 1, 59, 60, 1439, 1440, 1441, 2 ** 31, 10 ** 12,
              -2 ** 53, 2 ** 53, -2 ** 63, 2 ** 63 - 1):
        rows.append(("minutes", str(v), str(min(max(v, 0), 1440))))
    # 3.6: put on a day.  The expected place is what the reference's put_on_day leaves.
    day_a, day_b = "2026-12-08", "2026-12-09"
    starts = (-1, 0, 719, 720, 1079, 1080, 1439)
    sources = [None]
    for start in starts:
        parts = range(4) if start == -1 else [items.part_of(start)]
        for part in parts:
            sources.append({"day": day_a, "part": part,
                            "start": None if start == -1 else start, "at": 7})
    nows = (5, 1800000000000, 2 ** 53 - 1, 0, 7)
    for place in sources:
        for target_day in (day_a, day_b, "1970-01-01", "9999-12-31"):
            for part in range(4):
                now = rng.choice(nows)
                task, inst = _task_with_place(place)
                inst.clock.now_ms = now
                inst.put_on_day(task, target_day, part)
                after = inst.value(task, "place")
                same = (place is not None and place["day"] == target_day
                        and place["part"] == part)
                rows.append(("put", _place_text(place), target_day, str(part), str(now),
                             "1" if same else "0", "-" if same else _place_text(after)))
    # 3.7: set and clear a start time of a task on a day.
    for place in sources[1:] + [{"day": "1970-01-01", "part": 0, "start": None, "at": 0},
                                {"day": "9999-12-31", "part": 3, "start": 1439,
                                 "at": 2 ** 53 - 1}]:
        for s in (None, 0, 719, 720, 1079, 1080, 1439):
            task, inst = _task_with_place(place)
            inst.set_start(task, s)
            rows.append(("start", _place_text(place), "-1" if s is None else str(s),
                         _place_text(inst.value(task, "place"))))
    # 1.12 step 4: the JSON of a place and of a budget, as write_line writes them.
    places = [None] + sources[1:] + [
        {"day": "1970-01-01", "part": 0, "start": None, "at": 0},
        {"day": "9999-12-31", "part": 3, "start": 1439, "at": 2 ** 53 - 1},
        {"day": "2024-02-29", "part": 2, "start": 720, "at": 1800000000000}]
    for place in places:
        rows.append(("place_json", _place_text(place),
                     hx(_value_bytes_of_line("t0123456789abcdef", "place", place))))
    budgets = [[480] * 7, [0] * 7, [1440] * 7, [1, 2, 3, 4, 5, 6, 7], [0, 10, 100, 1000, 1440, 59, 60]]
    for _ in range(40):
        budgets.append([rng.choice([0, 1, 9, 10, 99, 100, 480, 1439, 1440]) for _ in range(7)])
    for b in budgets:
        rows.append(("budget_json", ",".join(map(str, b)),
                     hx(_value_bytes_of_line("settings", "budget", b))))
    # 3.8 create: 1 + the largest pos of the visible steps, at most 2^53 - 1.
    big = 2 ** 53 - 1
    pos_lists = [[], [0], [1], [5, 2, 9], [3, 3], [1, 7, 7, 2], [4, 100, 4], [2 ** 53 - 2],
                 [big], [big, 1], [2 ** 53 - 3, big - 1], [0, 0, 0]]
    for _ in range(40):
        pos_lists.append([rng.choice([0, 1, 2, 2, 3, 10, 1000, big - 1, big])
                          for _ in range(rng.randrange(1, 8))])
    for plist in pos_lists:
        task = "t0123456789abcdef"
        writes = [(task, "title", "x")]
        for k, p in enumerate(plist):
            sid = "s%016x" % (k + 1)
            writes += [(sid, "task", task), (sid, "title", "y"), (sid, "pos", p)]
        inst = _w2_install(writes)
        inst.rng = FakeRandom(11)
        before = set(inst.step_ids())
        inst.create_step(task, "new")
        new = (set(inst.step_ids()) - before).pop()
        rows.append(("step_pos", ",".join(map(str, plist)) or "-", str(inst.value(new, "pos"))))
    # 3.8 move: every (n, from, before) up to n = 6, through the reference's move_step.
    for n in range(1, 7):
        for frm in range(n):
            for before in range(n + 1):
                task = "t0123456789abcdef"
                writes = [(task, "title", "x")]
                ids = ["s%016x" % (k + 1) for k in range(n)]
                for k, sid in enumerate(ids):
                    writes += [(sid, "task", task), (sid, "title", "y"), (sid, "pos", k + 1)]
                inst = _w2_install(writes)
                old = inst.steps(task)
                assert old == ids
                inst.move_step(ids[frm], None if before == n else ids[before])
                new = inst.steps(task)
                same = new == old
                rows.append(("step_order", str(n), str(frm), str(before),
                             "-" if same else ",".join(str(ids.index(s)) for s in new)))
    # 3.6 a drop at a position (docs/PLAN.md D-O-2): n cards of a part, some with a start (not
    # in the hand list), the task's own card among them or not, dropped before each card or at
    # the end; the new hand list as card indices, n for the task, through drop_on_day.
    day = "2026-12-08"
    hand_rng = random.Random(4062)
    for n in range(0, 7):
        for _ in range(12 if n else 1):
            timed = [hand_rng.random() < 0.3 for _ in range(n)]
            self_at = hand_rng.choice(list(range(n)) + [n, n]) if n else 0
            if self_at < n:
                timed[self_at] = False
            for before in range(n + 1):
                task = "t%016x" % 99
                ids = ["t%016x" % (k + 1) for k in range(n)]
                writes = [(task, "title", "x")]
                for k, tid in enumerate(ids):
                    tid = task if k == self_at else tid
                    ids[k] = tid
                    writes += [(tid, "title", "x"),
                               (tid, "place", {"day": day, "part": 1,
                                               "start": 600 if timed[k] else None,
                                               "at": 10 + k})]
                    if hand_rng.random() < 0.4:
                        writes.append((tid, "pos", hand_rng.choice([1, 2, 3])))
                inst = _w2_install(writes)
                shown = inst.day_parts(day)[1]
                assert sorted(shown) == sorted(ids), (shown, ids)
                n_edits = len(inst.edits)
                inst.clock = FakeClock(now_ms=50)
                inst.drop_on_day(task, day, 1, None if before == n else shown[before])
                hand = "".join("0" if inst.value(t, "place")["start"] is not None else "1"
                               for t in shown) or "-"
                me = shown.index(task) if task in shown else n
                if len(inst.edits) == n_edits:
                    want = "-"
                else:
                    after = [t for t in inst.day_parts(day)[1]
                             if inst.value(t, "place")["start"] is None]
                    want = ",".join(str(n if t == task else shown.index(t)) for t in after)
                rows.append(("hand_order", str(n), hand, str(me), str(before), want))


# ---- Wave 3 of M3 (WO-3.08, WO-3.09) -----------------------------------------------------

W3_INSTALL = "00000000000000aa"
W3_OTHER = "00000000000000bb"
W3_ROOT = "/private/logs"
W3_TASKS = ["t%016x" % n for n in (1, 2, 0xa1, 0xa2)]
W3_MISSING_TASK = "t%016x" % 0xdead
W3_STEPS = ["s%016x" % n for n in (1, 2, 3, 4, 5, 6)]
W3_MISSING_STEP = "s%016x" % 0xdead
W3_DAYS = ["2026-12-08", "2026-12-09", "1970-01-01", "9999-12-31"]
W3_TITLES = ["Write the report", "x", "é€\U0001f600", "a b", "Plan", "Q\"uo\\te", "Tabs",
             "café", "あい", "Call mum", "y" * 200]
W3_NOW = 1800000000000


def _w3_lines(writes):
    """The lines of `writes` [(item, field, python value)], each its own line with a newer l,
    and an install that holds them."""
    import json as pyjson
    from harness.reference.install import Install
    from harness.fakes.interfaces import FakeRandom
    inst = Install(EFF_ID, FakeClock(), FakeRandom(1))
    lines = []
    for i, (item, field, value) in enumerate(writes):
        text = value if isinstance(value, bytes) else ref_line.value_text(value).encode("utf-8")
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
             % (i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), text))
        ln = framed_line(j)
        assert inst.apply_line(ln), (item, field, value)
        lines.append(ln)
    return lines, inst


def _w3_state_writes(rng, now_like=(W3_NOW, 5)):
    """A random snapshot: tasks of W3_TASKS (some invisible, deleted, placed, done), steps of
    W3_STEPS (some of a task that is not there), the budget."""
    writes = []
    for t in W3_TASKS:
        if rng.random() < 0.15:
            continue
        r = rng.random()
        writes.append((t, "title", "" if r < 0.1 else rng.choice(W3_TITLES)))
        writes.append((t, "created", rng.choice([0, 1, 2, 5])))
        if rng.random() < 0.6:
            writes.append((t, "icon", rng.choice(items.ICONS)))
        if rng.random() < 0.6:
            writes.append((t, "prio", rng.choice([0, 1, 2, 3])))
        if rng.random() < 0.7:
            writes.append((t, "len", rng.choice([0, 15, 60, 480, 1440])))
        if rng.random() < 0.3:
            writes.append((t, "done", rng.choice(now_like)))
        if rng.random() < 0.08:
            writes.append((t, "deleted", True))
        if rng.random() < 0.65:
            start = rng.choice([None, None, 100, 719, 720, 1079, 1080, 1300])
            part = rng.randrange(4) if start is None else items.part_of(start)
            writes.append((t, "place", {"day": rng.choice(W3_DAYS), "part": part, "start": start,
                                        "at": rng.choice([5, 6, W3_NOW])}))
    for s in W3_STEPS:
        if rng.random() < 0.2:
            continue
        writes.append((s, "task", rng.choice(W3_TASKS + W3_TASKS + [W3_MISSING_TASK])))
        writes.append((s, "title", "" if rng.random() < 0.08 else rng.choice(["a", "b", "step c"])))
        writes.append((s, "pos", rng.choice([0, 1, 2, 2, 3, 5, 2 ** 53 - 2, 2 ** 53 - 1])))
        if rng.random() < 0.35:
            writes.append((s, "done", rng.choice([True, False])))
        if rng.random() < 0.08:
            writes.append((s, "deleted", True))
    if rng.random() < 0.4:
        writes.append(("settings", "budget", [rng.choice([0, 60, 480, 1440]) for _ in range(7)]))
    return writes


# ---- actions (WO-3.08): 1.12, 3.1-3.9 ----------------------------------------------------

W3_TEXTS = ["x", "New task", "  padded  ", " 　nbsp ", "   ", "", " ",
            "say \"hi\" \\ there", "café € \U0001f600", "a" * 200, "a" * 201, " " * 3 + "b" * 250,
            "c" * 199 + " dd", "é" * 201, "e" * 198 + "\U0001f600\U0001f600", "tab here",
            "end ", "  ", "q" * 150 + " " * 60 + "z", "<&>'", "﻿bom"]
W3_MINUTES = [-2 ** 63, -10 ** 12, -1441, -1, 0, 1, 59, 60, 480, 1439, 1440, 1441, 10 ** 12,
              2 ** 63 - 1]
W3_FAULTS = ["behind", "fail_append", "fail_flush", "cache_fail", "unavailable", "refused"]


def _a_text_token(text):
    return "x" + text.encode("utf-8").hex()


def _a_slots_text(app):
    """The undo slots of `app` (7.1) as "task,field,before,after,l,c,d" joined by ';', the
    values as hex of their JSON text, in the order task, place/len/deleted/seg ("-" for
    none)."""
    slots = app._slots()
    out = []
    for task in sorted({t for t, _ in slots}):
        for f in UNDO_FIELDS + ("seg",):
            if (task, f) in slots:
                before, after, stamp = slots[task, f]
                out.append(",".join((task, f, hx(ref_line.value_text(before).encode()),
                                     hx(ref_line.value_text(after).encode()), str(stamp[0]),
                                     str(stamp[1]), stamp[2])))
    return ";".join(out) or "-"


def _a_run(action, args, lines, own_pre, now, fault, force, pre=()):
    """Run one action on the reference's App over the Python fakes.  `args` are Python values
    (texts as str, `None` for NULL).  `pre` are the operations that come first on the same
    install: ("act", name, args, force), ("deliver", line) (another install's log gets it) and
    ("pass",) (a read pass); the fault is set after them.  Returns the row's expected columns."""
    from harness.fakes.interfaces import FakeDisk, FakeFolder, FakePrivateStorage
    from harness.vectors import storage_scenarios as ss
    clock = FakeClock(now_ms=now)
    rng = ss._Recording(5)
    private = FakePrivateStorage()
    private.put("install id", W3_INSTALL.encode())
    disk = FakeDisk()
    folder = disk.folders[W3_ROOT] = FakeFolder()
    if lines:
        folder.deliver(W3_OTHER + ".log", b"".join(lines))
    if own_pre:
        folder.deliver(W3_INSTALL + ".log", own_pre)
    if fault == "unavailable":
        folder.available = False
    app = App(clock, rng, private, disk)
    assert app.exit is None
    for op in pre:
        if op[0] == "act":
            if op[3]:
                rng.force(op[3])
            getattr(app, op[1])(*op[2])
            rng.forced.clear()      # bytes the operation did not draw are not the next one's
        elif op[0] == "deliver":
            name = W3_OTHER + ".log"
            folder.deliver(name, bytes(folder.files.get(name, b"")) + op[1])
        elif op[0] == "clock":
            clock.jump_to(op[1])
            app._slots()        # 7.4 at once, as the core's ui does before anything is shown
        else:
            app.read_pass()
        assert app.exit is None and (op[0] == "clock" or not app.unavailable)
    assert clock.now_ms == now, "the operations that come first must end at the row's NOW"
    behind_line = None
    if fault == "behind":
        behind_line = ref_line.write_line(1, 0, W3_INSTALL, [(W3_TASKS[0], "kept", 77)])
        folder.deliver(W3_INSTALL + ".log",
                       bytes(folder.files.get(W3_INSTALL + ".log", b"")) + behind_line)
    elif fault == "fail_append":
        folder.fail_append = 1
    elif fault == "fail_flush":
        folder.fail_flush = 1
    elif fault == "cache_fail":
        private.fail_cache_after, private.fail_cache = 0, 1
    if force:
        rng.force(force)
    rng.draws = []
    app.last_outcome = None
    outcomes = []
    plain_edit = app.edit

    def recording_edit(at, writes):
        result = plain_edit(at, writes)
        outcomes.append(result[0])
        return result

    app.edit = recording_edit
    before = bytes(folder.files.get(W3_INSTALL + ".log", b""))
    getattr(app, {"delete": "delete", "create_task": "create_task"}.get(action, action))(*args)
    after = bytes(folder.files.get(W3_INSTALL + ".log", b""))
    assert after.startswith(before), (action, fault)
    assert app.exit is None
    edited = app.last_outcome is not None
    if action == "undo":
        # Undo calls the edit itself: the outcome of its one edit (7.3).
        assert len(outcomes) <= 1
        edited = bool(outcomes)
        app.last_outcome = outcomes[0] if outcomes else None
    else:
        assert action != "move" or len(outcomes) <= 1
    return (behind_line, "1" if edited else "0", app.last_outcome if edited else "-",
            hx(after[len(before):]), str(len(rng.draws)), "1" if app.unavailable else "0",
            *_items_dump(app), _a_slots_text(app))


def _a_pre_text(pre):
    out = []
    for op in pre:
        if op[0] == "act":
            out.append("/".join(("act", op[1], ",".join(op[4]) or "-", hx(op[3] or b""))))
        elif op[0] == "deliver":
            out.append("deliver/" + op[1].hex())
        elif op[0] == "clock":
            out.append("clock/%d" % op[1])
        else:
            out.append("pass")
    return "|".join(out) or "-"


def _a_row(rows, action, args, tokens, lines, own_pre, now, fault, force, pre=()):
    behind, edited, outcome, appended, draws, mode, *state, slots = _a_run(
        action, args, lines, own_pre, now, fault, force, pre)
    fault_text = "-" if fault is None else fault
    if fault == "behind":
        fault_text = "behind:" + behind.hex()
    rows.append(("act", action, ";".join(ln.hex() for ln in lines) or "-", hx(own_pre or b""),
                 str(now), fault_text, hx(force or b""), ",".join(tokens) or "-", edited, outcome,
                 appended, draws, mode, *state, _a_pre_text(pre), slots))


def _a_lines_for_refused():
    return [ref_line.write_line(100, 2 ** 53 - 1, W3_OTHER, [(W3_TASKS[0], "kept", 5)])]


@generator("actions")
def gen_actions(rows):
    rng = random.Random(308)
    from harness.reference.install import Install

    def pick_task():
        return rng.choice(W3_TASKS + W3_TASKS + [W3_MISSING_TASK])

    def pick_step():
        return rng.choice(W3_STEPS + [W3_MISSING_STEP])

    def now_value():
        return rng.choice([W3_NOW, W3_NOW, W3_NOW, 5, 100, 2 ** 53 - 2, 2 ** 53 - 1, 2 ** 53, -1, 0])

    def make(action, count):
        for n in range(count):
            writes = _w3_state_writes(rng)
            lines, inst = _w3_lines(writes)
            own_pre = None
            if rng.random() < 0.2:
                own_pre = ref_line.write_line(1, 0, W3_INSTALL, [(W3_TASKS[1], "kept", 3)])
            now = now_value()
            force = rng.randbytes(8)
            one(action, lines, inst, own_pre, now, None, force)
        return None

    def one(action, lines, inst, own_pre, now, fault, force):
        # The arguments, from the state `inst` holds.
        tokens, args = [], []
        task = pick_task()
        if action == "create_task":
            text = rng.choice(W3_TEXTS)
            part = rng.choice([-1, -1, 0, 1, 2, 3])
            day = rng.choice(W3_DAYS)
            tokens = [_a_text_token(text), day if part >= 0 else "-", str(part)]
            args = [text, day if part >= 0 else None, part if part >= 0 else None]
        elif action == "set_title":
            text = rng.choice(W3_TEXTS + [inst.value(task, "title")])
            tokens, args = [task, _a_text_token(text)], [task, text]
        elif action == "set_icon":
            icon = rng.choice(items.ICONS)
            tokens, args = [task, str(items.ICONS.index(icon))], [task, icon]
        elif action == "set_priority":
            prio = rng.choice([0, 1, 2, 3, inst.value(task, "prio")])
            tokens, args = [task, str(prio)], [task, prio]
        elif action == "set_length":
            minutes = rng.choice(W3_MINUTES + [inst.value(task, "len")])
            tokens, args = [task, str(minutes)], [task, minutes]
        elif action in ("tick", "untick", "delete", "put_on_todo"):
            tokens, args = [task], [task]
        elif action == "put_on_day":
            place = inst.value(task, "place")
            day = place["day"] if place and rng.random() < 0.5 else rng.choice(W3_DAYS)
            part = place["part"] if place and rng.random() < 0.5 else rng.randrange(4)
            tokens, args = [task, day, str(part)], [task, day, part]
        elif action == "set_start":
            start = rng.choice([-1, 0, 1, 719, 720, 1079, 1080, 1439, 1439])
            place = inst.value(task, "place")
            if place and place["start"] is not None and rng.random() < 0.3:
                start = place["start"]
            tokens, args = [task, str(start)], [task, None if start < 0 else start]
        elif action == "create_step":
            text = rng.choice(W3_TEXTS)
            tokens, args = [task, _a_text_token(text)], [task, text]
        elif action == "rename_step":
            step = pick_step()
            text = rng.choice(W3_TEXTS + [inst.value(step, "title")])
            tokens, args = [step, _a_text_token(text)], [step, text]
        elif action in ("tick_step", "untick_step", "delete_step"):
            step = pick_step()
            tokens, args = [step], [step]
        elif action == "move_step":
            step = pick_step()
            mates = [s for s in W3_STEPS if s != step]
            r = rng.random()
            before = None if r < 0.25 else step if r < 0.3 else \
                W3_MISSING_STEP if r < 0.35 else rng.choice(mates)
            tokens, args = [step, before or "null"], [step, before]
        elif action == "change_budget":
            weekday = rng.randrange(7)
            minutes = rng.choice(W3_MINUTES + [inst.value("settings", "budget")[weekday]])
            tokens, args = [str(weekday), str(minutes)], [weekday, minutes]
        else:
            raise ValueError(action)
        _a_row(rows, action, args, tokens, lines, own_pre, now, fault, force)

    names = ["create_task", "set_title", "set_icon", "set_priority", "set_length", "tick", "untick",
             "delete", "put_on_todo", "put_on_day", "set_start", "create_step", "rename_step",
             "tick_step", "untick_step", "delete_step", "move_step", "change_budget"]
    for action in names:
        make(action, 45)
        # The same action under each fault of 1.12 (the state and arguments random).
        for fault in W3_FAULTS:
            for _ in range(2):
                writes = _w3_state_writes(rng)
                now = W3_NOW
                lines, inst = _w3_lines(writes)
                if fault == "refused":
                    lines = lines + _a_lines_for_refused()
                    now = 50
                    for ln in lines[-1:]:
                        inst.apply_line(ln)
                one(action, lines, inst, None, now, None if fault == "refused" else fault,
                    rng.randbytes(8))
    # Steps in one task: create_step and move_step on a task with several visible steps, the
    # case 3.8 is about (every position of the moved step and of `before`).
    task = W3_TASKS[0]
    for n in range(2, 6):
        writes = [(task, "title", "T")]
        ids = W3_STEPS[:n]
        for k, sid in enumerate(ids):
            writes += [(sid, "task", task), (sid, "title", "s"), (sid, "pos", [3, 1, 4, 1, 5][k])]
        lines, inst = _w3_lines(writes)
        for frm in range(n):
            for bef in range(n + 1):
                before = None if bef == n else ids[bef]
                _a_row(rows, "move_step", [ids[frm], before], [ids[frm], before or "null"], lines,
                       None, W3_NOW, None, b"")
        _a_row(rows, "create_step", [task, "next"], [task, _a_text_token("next")], lines, None,
               W3_NOW, None, rng.randbytes(8))
    # Move, Undo and the undo slots (WO-4.05): a new phase goes last (TEST-11).
    m4 = random.Random(405)
    _m4_targeted(rows, m4)
    _m4_random(m4, rows, 260)
    # The hand order (3.6, 5.6, docs/PLAN.md "Hand order"): states with `pos`, drops at a
    # position and the puts with none.
    _o_rows(rows, random.Random(4063))
    # Step icons (3.8, docs/PLAN.md "Step icons") (TEST-11).
    _i_rows(rows, random.Random(4064))
    # The timer (M5, docs/PLAN.md D-M5-10): 6.1, 6.2, the timer rule of 3.4 and 3.5, 6.3 at the
    # read passes, "Save" of 6.5.
    _t_rows(rows, random.Random(506))
    # The usual length of a new task (3.2, 7.1; docs/PLAN.md "Glance, next task, usual length").
    _l_rows(rows, random.Random(4066))
    # Time entered after the fact and its Undo (6.6, 7.1, 7.3; docs/PLAN.md "Learning beyond
    # the timer (edge batch 2)"): last (TEST-11).
    _y_rows(rows, random.Random(4067))


Y_MINUTES = [-1, 0, 1, 1, 25, 25, 90, 1439, 1440, 1441, 2 ** 40]


def _y_rows(rows, rng):
    """6.6 on states of tasks done today, before today or at 0, with segments of this install
    and of another (typed or not), this install's run on one of them, a missing task; minutes in
    and out of 1..1440; the faults of 1.12.  Then its Undo (7.3) after a Save of the same
    install (`pre`), with a stale and a missing segment id."""
    today_start = W3_NOW // 86_400_000 * 86_400_000
    for n in range(260):
        writes = []
        for k, t in enumerate(W3_TASKS):
            writes.append((t, "title", "T%d" % k))
            if rng.random() < 0.85:
                writes.append((t, "done", rng.choice([W3_NOW - 600_000, W3_NOW - 600_000,
                                                      today_start, today_start - 1, 0, 60_000,
                                                      W3_NOW + 60_000])))
            if rng.random() < 0.06:
                writes.append((t, "deleted", True))
            if rng.random() < 0.25:
                writes.append(("g%016x" % (0x71 + k), "seg", dict(
                    {"task": t, "by": rng.choice([W3_INSTALL, W3_OTHER]),
                     "start": W3_NOW - 3_600_000, "end": W3_NOW - 1_800_000},
                    **({"typed": True} if rng.random() < 0.5 else {}))))
        if rng.random() < 0.15:
            writes.append(("r" + W3_INSTALL, "run", {"task": rng.choice(W3_TASKS),
                                                     "start": W3_NOW - 60_000}))
        lines, _ = _w3_lines(writes)
        task = rng.choice(W3_TASKS + W3_TASKS + [W3_MISSING_TASK])
        m = rng.choice(Y_MINUTES)
        fault = rng.choice([None] * 6 + W3_FAULTS[:-1])
        _a_row(rows, "save_typed", [task, m], [task, str(m)], lines, None, W3_NOW, fault,
               rng.randbytes(8))
    for n in range(60):
        task = W3_TASKS[n % 2]
        writes = [(task, "title", "T"), (task, "done", W3_NOW - 600_000)]
        lines, _ = _w3_lines(writes)
        seg = "g" + "%016x" % (0x0900 + n)
        m = rng.choice([1, 25, 90])
        pre = [("act", "save_typed", [task, m], bytes.fromhex(seg[1:]), [task, str(m)])]
        item = rng.choice([seg, seg, seg, "g%016x" % 0x0999])
        fault = rng.choice([None] * 4 + [f for f in W3_FAULTS[:-1] if f != "unavailable"])
        _a_row(rows, "undo", [item, "seg"], [item, "seg"], lines, None, W3_NOW, fault, b"",
               pre=pre)
    # On 1970-01-01 (today starts at 0): a segment that would start before 0 starts at 0, and
    # none is written for a task done at 0 (it would last no time).
    for done in (0, 60_000, 1_800_000):
        lines, _ = _w3_lines([(W3_TASKS[0], "title", "T"), (W3_TASKS[0], "done", done)])
        for m in (1, 25, 90):
            _a_row(rows, "save_typed", [W3_TASKS[0], m], [W3_TASKS[0], str(m)], lines, None,
                   3_600_000, None, bytes(8))


L_TITLES = ["Report", "  report ", "REPORT", "Report", "report", "Reports", "re port", "x"]


def _l_rows(rows, rng):
    """3.2 with the U of the title's key (8.2, 8.3): states with zero to four timed tasks like
    "Report" (done or not, visible or not, timed or not), created on a day or the To-do list,
    with the faults of 1.12; the `len` write fills no undo slot (7.1)."""
    for n in range(220):
        writes = []
        for k in range(rng.choice([0, 2, 3, 4, 4, 4, 4])):
            t, g = "t%016x" % (0x51 + k), "g%016x" % (0x61 + k)
            writes += [(t, "title", rng.choice(["Report", "report", "REPORT", "Report", "Other"]))]
            if rng.random() < 0.95:
                writes.append((t, "done", rng.choice([10, 20, 30])))
            if rng.random() < 0.05:
                writes.append((t, "deleted", True))
            if rng.random() < 0.95:
                start = 1000 + 100_000_000 * k
                writes.append((g, "seg", {"task": t, "by": "00000000000000bb", "start": start,
                                          "end": start + rng.choice([30_000, 60_000, 1_800_000,
                                                                     1_800_000, 2_400_000,
                                                                     90_000_000])}))
        lines, inst = _w3_lines(writes) if writes else ([], None)
        text = rng.choice(L_TITLES)
        part = rng.choice([-1, -1, 0, 1, 2, 3])
        day = rng.choice(W3_DAYS)
        fault = rng.choice([None] * 6 + W3_FAULTS[:-1])
        _a_row(rows, "create_task", [text, day if part >= 0 else None, part if part >= 0 else None],
               [_a_text_token(text), day if part >= 0 else "-", str(part)], lines, None, W3_NOW,
               fault, rng.randbytes(8))


T_MINUTES = [0, 0, 1, 2, 30, 31, 45, 119, 120, 121, 500]
T_LENS = [0, 0, 1, 15, 60]


def _t_scene(rng):
    """Tasks for the timer rows: most visible and not done, with lengths whose thresholds of
    6.5 the clock steps of T_MINUTES reach."""
    writes = []
    for t in W3_TASKS:
        writes += [(t, "title", "" if rng.random() < 0.08 else "T" + t[-1]),
                   (t, "len", rng.choice(T_LENS))]
        r = rng.random()
        if r < 0.1:
            writes.append((t, "done", W3_NOW - 5))
        elif r < 0.16:
            writes.append((t, "deleted", True))
    return writes


def _t_op(rng, kind, at):
    """One operation of a timer row at clock time `at`: (name, args, tokens, force)."""
    task = rng.choice(W3_TASKS + W3_TASKS + [W3_MISSING_TASK])
    force = rng.randbytes(8)
    if kind == "stop_timer":
        return kind, [], [], force
    if kind == "save_minutes":
        m = rng.choice([0, 0, 1, 2, 30, 31, 44, 45, 46, 119, 120, 121, 500, 501, 9999, -1])
        return kind, [m], [str(m)], force
    return kind, [task], [task], force      # start_timer, tick, untick, delete


def _t_foreign(rng, at, k):
    """A line of another install that 6.3 looks at: a tick, an un-tick, a delete, an emptied
    title, or its own run with a stamp before or after this install's."""
    task = rng.choice(W3_TASKS)
    l = rng.choice([at - 600000, at - 1, at, at + 1 + k, at + 60000 + k, 3 + k])
    r = rng.random()
    if r < 0.3:
        write = (task, "done", rng.choice([at - 90000, at - 1, at, at + 90000, 5]))
    elif r < 0.4:
        write = (task, "done", None)
    elif r < 0.5:
        write = (task, "deleted", True)
    elif r < 0.56:
        write = (task, "title", "")
    else:
        run = rng.choice([{"task": rng.choice(W3_TASKS),
                           "start": rng.choice([at - 120000, at - 60000, at, at + 60000, 7])},
                          None])
        write = ("r" + rng.choice([W3_OTHER, W3_OTHER, "00000000000000cc"]), "run", run)
    return ref_line.write_line(max(l, 1), k, W3_OTHER, [write])


def _t_rows(rows, rng):
    kinds = ["start_timer"] * 5 + ["stop_timer"] * 3 + ["tick"] * 3 + ["delete"] * 2 + \
        ["untick", "save_minutes", "save_minutes"]
    for n in range(420):
        writes = _t_scene(rng)
        lines, _ = _w3_lines(writes)
        own_pre = None
        r = rng.random()
        if r < 0.3:
            # A run from before the start: 6.3 tests it in the startup pass.
            on = rng.choice(W3_TASKS + [W3_MISSING_TASK, "", "no task", "t" + "é" * 4])
            own_pre = ref_line.write_line(
                rng.choice([2, W3_NOW - 7200000]), 0, W3_INSTALL,
                [("r" + W3_INSTALL, "run",
                  {"task": on, "start": W3_NOW - 60000 * rng.choice(T_MINUTES)})])
            if rng.random() < 0.4:
                own_pre += ref_line.write_line(
                    W3_NOW - 7100000, 0, W3_INSTALL,
                    [("g" + "5" * 16, "seg",
                      {"task": rng.choice(W3_TASKS), "by": W3_INSTALL, "start": W3_NOW - 3600000,
                       "end": W3_NOW + rng.choice([-60000, 30000, 3600000])})])
        # The start is at the row's NOW (the last clock time); then the clock is set to the
        # base and goes on from there.
        at = W3_NOW
        pre = [("clock", at)]
        for k in range(rng.randrange(0, 5)):
            r = rng.random()
            if r < 0.4:
                at += 60000 * rng.choice(T_MINUTES) + rng.choice([0, 0, 1, 59999])
                if rng.random() < 0.08:
                    at -= 60000 * rng.choice([1, 31, 200])      # the clock goes back
                pre.append(("clock", at))
            elif r < 0.55:
                pre.append(("deliver", _t_foreign(rng, at, k)))
                pre.append(("pass",))
            else:
                name, args, tokens, force = _t_op(rng, rng.choice(kinds), at)
                pre.append(("act", name, args, force, tokens))
        main = _t_op(rng, rng.choice(kinds), at)
        fault = rng.choice(M4_FAULTS + [None, "unavailable", "refused"])
        if fault == "refused":
            pre.append(("deliver", _a_lines_for_refused()[0]))
            pre.append(("pass",))
            at = 50
            pre.append(("clock", at))
            fault = None
        elif fault == "unavailable":
            # From the start (1.10): nothing comes first but the clock.
            pre = [op for op in pre if op[0] == "clock"]
        name, args, tokens, force = main
        _a_row(rows, name, args, tokens, lines, own_pre, at, fault, force, pre)


def _i_rows(rows, rng):
    """3.8 (D-I-1, D-I-2): set_step_icon on states whose steps have icons, allowed or not, with the
    faults of 1.12; the same icon again (1.12 step 1), a step that is missing."""
    for n in range(160):
        writes = _w3_state_writes(rng)
        for s in W3_STEPS:
            if rng.random() < 0.5:
                writes.append((s, "icon", rng.choice(items.ICONS + ("bogus", "Task", 3))))
        lines, inst = _w3_lines(writes)
        step = rng.choice(W3_STEPS + W3_STEPS + [W3_MISSING_STEP])
        icon = inst.value(step, "icon") if rng.random() < 0.2 else rng.choice(items.ICONS)
        fault = rng.choice([None] * 6 + W3_FAULTS[:-1])
        _a_row(rows, "set_step_icon", [step, icon], [step, str(items.ICONS.index(icon))], lines,
               None, W3_NOW, fault, b"")


def _o_rows(rows, rng):
    for n in range(320):
        writes = _w3_state_writes(rng)
        for t in W3_TASKS:
            if rng.random() < 0.5:
                writes.append((t, "pos", rng.choice([0, 1, 2, 3, 2 ** 53 - 1])))
        lines, inst = _w3_lines(writes)
        action = ("drop_on_day", "drop_on_todo", "put_on_day", "put_on_todo")[n % 4]
        task = rng.choice(W3_TASKS + W3_TASKS + [W3_MISSING_TASK])
        before = rng.choice(W3_TASKS + [None, None, task, W3_MISSING_TASK])
        if action == "drop_on_day":
            place = inst.value(task, "place")
            day = place["day"] if place and rng.random() < 0.6 else rng.choice(W3_DAYS)
            part = place["part"] if place and rng.random() < 0.6 else rng.randrange(4)
            shown = inst.target_list(day, part)
            if shown and rng.random() < 0.7:
                before = rng.choice(shown + [None])
            tokens, args = [task, day, str(part), before or "null"], [task, day, part, before]
        elif action == "drop_on_todo":
            shown = inst.target_list(None, None)
            if shown and rng.random() < 0.7:
                before = rng.choice(shown + [None])
            tokens, args = [task, before or "null"], [task, before]
        elif action == "put_on_day":
            place = inst.value(task, "place")
            day = place["day"] if place and rng.random() < 0.5 else rng.choice(W3_DAYS)
            part = place["part"] if place and rng.random() < 0.5 else rng.randrange(4)
            tokens, args = [task, day, str(part)], [task, day, part]
        else:
            tokens, args = [task], [task]
        fault = rng.choice([None] * 8 + W3_FAULTS[:-1])
        _a_row(rows, action, args, tokens, lines, None, W3_NOW, fault, b"")


# ---- the slots and Move and Undo in the actions (WO-4.05): 5.6, 7.1, 7.3 -----------------
# Rows of the same form, with the operations that come first (column 16, see _a_run) and the
# undo slots after the action (column 17); the rows above have no operations first and the
# slots the reference holds after them.  The days are around M4_TODAY, the clock at its noon.

M4_TODAY = "2026-12-09"
M4_FAULTS = [None, None, None, None, "behind", "fail_append", "fail_flush", "cache_fail"]


def _m4_now(today):
    return (items.to_date(today).toordinal() - items.FIRST_DAY.toordinal()) * 86_400_000 + 43_200_000


def _m4_op(rng, today, kind, task, extra=None):
    """(name, args, tokens, force) of an operation of kind `kind` on `task`."""
    day = lambda k: _o_shift(today, k)                                  # noqa: E731
    if kind == "put_on_day":
        d, part = extra or (day(rng.choice([0, 0, 1, 2, 3])), rng.randrange(4))
        return "put_on_day", [task, d, part], [task, d, str(part)], b""
    if kind == "set_length":
        m = extra if extra is not None else rng.choice([0, 15, 30, 60, 90])
        return "set_length", [task, m], [task, str(m)], b""
    if kind == "set_start":
        st = extra if extra is not None else rng.choice([-1, 600, 800, 1100])
        return "set_start", [task, None if st < 0 else st], [task, str(st)], b""
    if kind == "move":
        d = extra or day(rng.choice([-1, 0, 0, 0, 1, 1]))
        return "move", [task, d], [task, d], b""
    if kind == "undo":
        f = extra or rng.choice(UNDO_FIELDS)
        return "undo", [task, f], [task, f], b""
    if kind == "recreate":
        d, part = extra if extra is not None else (day(rng.choice([0, 1, 2])), rng.randrange(4))
        withplace = d is not None
        return ("create_task", ["again", d if withplace else None, part if withplace else None],
                [_a_text_token("again"), d if withplace else "-", str(part) if withplace else "-1"],
                bytes.fromhex(task[1:]))
    return kind, [task], [task], b""        # put_on_todo, delete, tick, untick


def _m4_scene(rng, today):
    """The setup writes: a budget and four tasks around `today`, some over budget."""
    if rng.random() < 0.6:                  # tight: today and tomorrow over, to be moved
        writes = [("settings", "budget", [rng.choice([0, 20, 30, 45]) for _ in range(7)])]
        for t in W3_TASKS:
            writes += [(t, "title", "T" + t[-1]), (t, "len", rng.choice([15, 30, 45, 60, 90])),
                       (t, "place", {"day": _o_shift(today, rng.choice([0, 0, 1])),
                                     "part": rng.randrange(4), "start": None, "at": 5})]
            if rng.random() < 0.12:
                writes.append((t, rng.choice(["done", "deleted"]), 7))
                if writes[-1][1] == "deleted":
                    writes[-1] = (t, "deleted", True)
        live = [t for t in W3_TASKS if not any(w[0] == t and w[1] in ("done", "deleted")
                                               for w in writes)]
        if live and rng.random() < 0.15:
            writes.append(("r" + W3_INSTALL, "run", {"task": rng.choice(live), "start": 9}))
        return writes
    budget = [rng.choice([0, 15, 30, 45, 60]) for _ in range(7)]
    writes = [("settings", "budget", budget)]
    for t in W3_TASKS:
        if rng.random() < 0.1:
            continue
        writes.append((t, "title", rng.choice(["A", "Bb", "c d"])))
        writes.append((t, "created", 1))
        writes.append((t, "len", rng.choice([0, 15, 30, 45, 60, 60, 90])))
        if rng.random() < 0.9:
            start = rng.choice([None, None, None, None, None, 600, 800, 1100])
            writes.append((t, "place", {"day": _o_shift(today, rng.choice([-1, 0, 0, 0, 0, 1, 1, 2])),
                                        "part": rng.randrange(4) if start is None
                                        else items.part_of(start), "start": start, "at": 5}))
        if rng.random() < 0.1:
            writes.append((t, "done", 7))
        if rng.random() < 0.06:
            writes.append((t, "deleted", True))
    # A run of this install (6.3 would end it at the start of the App when its task is not
    # visible or done: M5), so on a visible task that is not done.
    live = [t for t in W3_TASKS if any(w[0] == t and w[1] == "title" for w in writes)
            and not any(w[0] == t and w[1] in ("done", "deleted") for w in writes)]
    if live and rng.random() < 0.15:
        writes.append(("r" + W3_INSTALL, "run", {"task": rng.choice(live), "start": 9}))
    return writes


def _m4_planted():
    """A line of another install that leaves no stamp (1.12 step 3 refuses)."""
    return ref_line.write_line(2 ** 53 - 1, 2 ** 53 - 1, "fedcba9876543210",
                               [(W3_TASKS[0], "kept", 5)])


def _m4_row(rows, writes, pre, main, fault, today=M4_TODAY, now=None):
    """One row: the install of `writes`, the operations `pre` (each (name, args, tokens, force)
    or ("deliver", line) or ("pass",)), then `main` under `fault`."""
    lines, inst = _w3_lines(writes)
    ops = []
    for op in pre:
        if isinstance(op[0], str) and op[0] in ("deliver", "pass"):
            ops.append(op)
        else:
            ops.append(("act", op[0], op[1], op[3], op[2]))
    name, args, tokens, force = main
    _a_row(rows, name, args, tokens, lines, None, _m4_now(today) if now is None else now, fault,
           force, ops)


def _m4_targeted(rows, rng):
    today = M4_TODAY
    day = lambda k: _o_shift(today, k)                                   # noqa: E731
    T1, T2, T3, T4 = W3_TASKS
    flat = [("settings", "budget", [60] * 7)]
    base = flat + [(T1, "title", "A"), (T1, "len", 60),
                   (T1, "place", {"day": today, "part": 1, "start": None, "at": 5}),
                   (T2, "title", "B"), (T2, "len", 45),
                   (T2, "place", {"day": today, "part": 2, "start": None, "at": 5}),
                   (T3, "title", "C"), (T3, "len", 30),
                   (T3, "place", {"day": day(1), "part": 0, "start": None, "at": 5}),
                   (T4, "title", "D")]

    def op(kind, task, extra=None):
        return _m4_op(rng, today, kind, task, extra)

    def faults(pre, main, writes=base, cases=("ok", "behind", "fail_append", "fail_flush",
                                              "cache_fail", "refused")):
        for c in cases:
            if c == "refused":
                _m4_row(rows, writes, list(pre) + [("deliver", _m4_planted()), ("pass",)], main,
                        None)
            else:
                _m4_row(rows, writes, pre, main, None if c == "ok" else c)

    # Move (5.6): offered, with every fault of 1.12 after a slot is there and when none is.
    faults([], op("move", T1, today))
    faults([], op("move", T2, today))
    faults([op("set_length", T1, 15)], op("move", T1, today))
    # Move of a task that is not offered at that moment does nothing.
    for pre in ([op("tick", T1)], [op("delete", T1)], [op("set_length", T1, 0)],
                [op("set_start", T1, 600)], [op("put_on_todo", T1)],
                [op("put_on_day", T1, (day(1), 1))], [op("move", T1, today)],
                [op("set_length", T2, 0), op("set_length", T1, 20)]):
        _m4_row(rows, base, pre, op("move", T1, today), None)
    _m4_row(rows, base, [], op("move", T4, today), None)                  # not placed
    _m4_row(rows, base, [], op("move", "t%016x" % 0xdead, today), None)   # unknown
    _m4_row(rows, base, [], op("move", T1, day(1)), None)                 # not on that day
    _m4_row(rows, base, [], op("move", T3, day(1)), None)                 # day not over
    _m4_row(rows, base, [], op("move", T1, day(-1)), None)
    # A past day, 5.3: over budget, but before today.
    past = flat + [(T1, "title", "A"), (T1, "len", 60),
                   (T1, "place", {"day": day(-1), "part": 1, "start": None, "at": 5}),
                   (T2, "title", "B"), (T2, "len", 45),
                   (T2, "place", {"day": day(-1), "part": 2, "start": None, "at": 5})]
    _m4_row(rows, past, [], op("move", T1, day(-1)), None)
    _m4_row(rows, past, [], op("move", T2, day(-1)), None)
    # Today itself and tomorrow: Move acts (the same rows on the day of `today`).
    # The last day has no next day (5.3), the day before it has.
    for last_day in ("9999-12-31", "9999-12-30"):
        edge = [("settings", "budget", [0] * 7), (T1, "title", "A"), (T1, "len", 60),
                (T1, "place", {"day": last_day, "part": 1, "start": None, "at": 5})]
        _m4_row(rows, edge, [], op("move", T1, last_day), None)
    # This install's run excludes its task (5.3), the other task is offered.
    run = base + [("r" + W3_INSTALL, "run", {"task": T1, "start": 9})]
    _m4_row(rows, run, [], op("move", T1, today), None)
    _m4_row(rows, run, [], op("move", T2, today), None)
    # Move keeps the part and drops the start (5.6): a task with a start is not offered, a part
    # other than 0 is kept.
    for part in range(4):
        w = flat + [(T1, "title", "A"), (T1, "len", 90),
                    (T1, "place", {"day": today, "part": part, "start": None, "at": 5})]
        _m4_row(rows, w, [], op("move", T1, today), None)
    # After a Move the next day may be over too: a second Move (offered on the next day).
    twice = [("settings", "budget", [30] * 7), (T1, "title", "A"), (T1, "len", 60),
             (T1, "place", {"day": today, "part": 1, "start": None, "at": 5}),
             (T2, "title", "B"), (T2, "len", 45),
             (T2, "place", {"day": day(1), "part": 2, "start": None, "at": 5})]
    _m4_row(rows, twice, [op("move", T1, today)], op("move", T1, day(1)), None)
    _m4_row(rows, twice, [op("move", T1, today)], op("undo", T1, "place"), None)
    _m4_row(rows, twice, [op("move", T1, today), op("undo", T1, "place")],
            op("undo", T1, "place"), None)
    _m4_row(rows, twice, [op("move", T1, today), op("undo", T1, "place")],
            op("move", T1, today), None)

    # Undo (7.3): each field, then the faults of 1.12 (the slot is kept) and the slot emptied
    # when 1.12 step 1 drops the write.
    for pre, field in (([op("put_on_day", T1, (day(2), 1))], "place"),
                       ([op("put_on_todo", T1)], "place"),
                       ([op("move", T1, today)], "place"),
                       ([op("set_length", T1, 15)], "len"),
                       ([op("set_length", T4, 30)], "len"),
                       ([op("delete", T1)], "deleted"),
                       ([op("delete", T4)], "deleted"),
                       ([op("put_on_day", T4, (day(1), 2))], "place")):
        faults(pre, op("undo", pre[0][1][0], field))
    # Undo of the other field or another task: no slot, nothing.
    _m4_row(rows, base, [op("set_length", T1, 15)], op("undo", T1, "place"), None)
    _m4_row(rows, base, [op("set_length", T1, 15)], op("undo", T2, "len"), None)
    _m4_row(rows, base, [], op("undo", T1, "len"), None)
    # Undo twice: the slot is gone after the first.
    _m4_row(rows, base, [op("set_length", T1, 15), op("undo", T1, "len")], op("undo", T1, "len"),
            None)
    # Undo of a slot that is not on offer (7.2): another install's later line to the field, a
    # later edit of the field by this install (that fills the slot afresh), the same value.
    later = ref_line.write_line(_m4_now(today) + 50_000, 0, "fedcba9876543210", [(T1, "len", 77)])
    _m4_row(rows, base, [op("set_length", T1, 15), ("deliver", later), ("pass",)],
            op("undo", T1, "len"), None)
    later = ref_line.write_line(_m4_now(today) + 50_000, 0, "fedcba9876543210",
                                [(T1, "len", 15)])
    _m4_row(rows, base, [op("set_length", T1, 15), ("deliver", later), ("pass",)],
            op("undo", T1, "len"), None)
    same = ref_line.write_line(_m4_now(today) + 50_000, 0, "fedcba9876543210", [(T1, "deleted", True)])
    _m4_row(rows, base, [op("delete", T1), ("deliver", same), ("pass",)], op("undo", T1, "deleted"),
            None)
    _m4_row(rows, base, [op("set_length", T1, 15), op("set_length", T1, 20)],
            op("undo", T1, "len"), None)
    _m4_row(rows, base, [op("set_length", T1, 15), op("set_length", T1, 20), op("undo", T1, "len")],
            op("undo", T1, "len"), None)
    # The slot's write dropped by step 1 (7.3): the raw value 1441 is not allowed, the
    # effective value is 0, so set_length 0 writes 0 over it, the slot is {0, 0}, and Undo's
    # write of 0 is dropped.
    bad_len = [("settings", "budget", [60] * 7), (T1, "title", "A"), (T1, "len", 1441),
               (T1, "place", {"day": today, "part": 1, "start": None, "at": 5})]
    faults([op("set_length", T1, 0)], op("undo", T1, "len"), bad_len,
           cases=("ok", "behind", "fail_append", "refused"))
    bad_place = [("settings", "budget", [60] * 7), (T1, "title", "A"),
                 (T1, "place", {"day": "x"})]
    # Not allowed raw place: the effective place is none; a write of null is kept (it differs
    # from the raw text), before and after are both null: the slot is emptied, not set (7.1).
    _m4_row(rows, bad_place, [], op("put_on_todo", T1), None)
    _m4_row(rows, bad_place, [op("put_on_day", T1, (day(1), 2))], op("put_on_todo", T1), None)
    lateplace = ref_line.write_line(_m4_now(today) + 50_000, 0, "fedcba9876543210",
                                    [(T1, "place", {"day": "x"})])
    _m4_row(rows, base, [op("put_on_day", T1, (day(1), 2)), ("deliver", lateplace), ("pass",)],
            op("put_on_todo", T1), None)
    # Same day (7.1): the slot is emptied, not set; the same-day write of Move's kind
    # (set_start) and put_on_day to another part.
    _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))], op("put_on_day", T1, (day(2), 3)), None)
    _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))], op("set_start", T1, 1100), None)
    _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))], op("set_start", T1, 700), None)
    _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))], op("set_start", T1, -1), None)
    _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1)), op("put_on_day", T1, (day(2), 3))],
            op("undo", T1, "place"), None)
    # A dropped write leaves the slot as it is (7.1).
    _m4_row(rows, base, [op("set_length", T1, 15)], op("set_length", T1, 15), None)
    _m4_row(rows, base, [op("put_on_todo", T1)], op("put_on_todo", T1), None)
    _m4_row(rows, base, [op("delete", T1)], op("delete", T1), None)
    _m4_row(rows, base, [op("set_length", T1, 15)], op("set_length", T1, 9999), None)
    _m4_row(rows, base, [op("set_length", T1, 15)], op("set_length", T1, 15), "behind")
    # Creating a task (3.2) empties the place slot, whatever the day.
    for d, part in ((day(2), 2), (today, 1), (None, None)):
        _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))],
                op("recreate", T1, (d, part)), None)
        _m4_row(rows, base, [op("put_on_day", T1, (day(2), 1))],
                op("recreate", T1, (d, part)), "behind")
        _m4_row(rows, base, [op("set_length", T1, 15)], op("recreate", T1, (d, part)), None)
    _m4_row(rows, base, [], op("recreate", T4, (day(1), 1)), None)
    # A fault with no slot and with one: the slot is as it was.
    for kind, extra in (("put_on_day", (day(2), 2)), ("put_on_todo", None), ("delete", None),
                        ("set_length", 20), ("set_start", 700)):
        for pre in ([], [op("set_length", T1, 15), op("put_on_day", T1, (day(1), 3)),
                         op("delete", T2)]):
            faults(pre, op(kind, T1, extra), cases=("behind", "fail_append", "fail_flush",
                                                    "cache_fail", "refused"))
    # Slots of other tasks and fields are left as they are.
    _m4_row(rows, base, [op("set_length", T1, 15), op("set_length", T2, 20), op("delete", T3)],
            op("set_length", T1, 30), None)
    _m4_row(rows, base, [op("set_length", T1, 15), op("set_length", T2, 20), op("delete", T3)],
            op("undo", T2, "len"), None)


def _m4_random(rng, rows, count):
    kinds = ["put_on_day", "put_on_day", "put_on_todo", "set_length", "set_length", "delete",
             "set_start", "tick", "untick", "move", "move", "move", "undo", "undo", "recreate"]
    for _ in range(count):
        today = M4_TODAY
        writes = _m4_scene(rng, today)
        def pick(kind):
            return rng.choice(W3_TASKS)

        pre = []
        for _ in range(rng.randrange(0, 4)):
            kind = rng.choice(kinds)
            pre.append(_m4_op(rng, today, kind, pick(kind)))
        pre = [(o[0], o[1], o[2], o[3]) for o in pre]
        last = pre[-1] if pre else None
        main_kind = rng.choice(kinds + ["undo", "move", "move"])
        task = pick(main_kind)
        extra = None
        if main_kind == "undo" and last is not None and last[0] != "undo" and rng.random() < 0.8:
            task = "t" + last[3].hex() if last[0] == "create_task" else last[1][0]
            extra = {"create_task": "place", "put_on_day": "place", "put_on_todo": "place", "set_length": "len",
                     "delete": "deleted", "set_start": "place", "move": "place"}.get(last[0])
        if main_kind == "move" and rng.random() < 0.7:
            extra = rng.choice([today, _o_shift(today, 1)])
        main = _m4_op(rng, today, main_kind, task, extra)
        fault = rng.choice(M4_FAULTS)
        _m4_row(rows, writes, pre, main, fault)


# ---- fields (WO-3.09): 0.3, 0.7 ----------------------------------------------------------

F_KINDS = ("title", "length", "step_title", "budget", "create_task", "create_todo", "create_step",
           "minutes_spent")
F_GARBAGE_ITEM = "t%016x" % 0xbad
F_TEXTS = ["", "x", "Hello", "Hello ", " Hello", "a\tb", "a\u0000b", "  ", "480", "4800", "48000",
           "12345", "abc", "0042", "0", "٣٤", "1 2 3", "é", "café €",
           "😀", "a\ud83db", "\ude00", "x y", "line\nbreak", " ", "9", "00000",
           "7a8b9c", "Write the report", "y" * 250]


def _f_text(field):
    """A reference field as the tsv writes it: kind:item:index."""
    kind, which = field
    if kind == "create_task":
        if isinstance(which, str):                 # "todo0" ... "todo3"
            return "create_todo:-:%s" % which[4:]
        return "create_task:-:%d" % which
    if kind in ("title", "length", "create_step"):
        return "%s:%s:0" % (kind, "-" if which is None else which)
    if kind == "step_title":
        return "step_title:%s:0" % which
    if kind == "budget":
        return "budget:-:%d" % which
    if kind in ("add_title", "add_length", "add_step"):       # the add sheet (3.12)
        return "%s:-:0" % kind
    if kind == "typed_minutes":                                # 6.6
        return "typed_minutes:-:0"
    return "minutes_spent:-:0"


def _f_parse(text):
    kind, item, index = text.split(":")
    if kind == "create_todo":
        return ("create_task", "todo" + index)
    if kind == "create_task":
        return ("create_task", int(index))
    if kind == "budget":
        return ("budget", int(index))
    if kind == "step_title":
        return ("step_title", item)
    if kind in ("title", "length", "create_step"):
        return (kind, None if item == "-" else item)
    if kind == "typed_minutes":
        return ("typed_minutes", None)
    return ("minutes_spent", None)


def _f_garbage(field, rng):
    """The field as a caller may name it, with an item or index its kind does not use."""
    text = _f_text(field)
    kind, item, index = text.split(":")
    if kind in ("budget", "create_task", "create_todo", "minutes_spent"):
        item = rng.choice(["-", F_GARBAGE_ITEM])
    if kind in ("title", "length", "step_title", "create_step", "minutes_spent"):
        index = rng.choice(["0", "0", "3"])
    return "%s:%s:%s" % (kind, item, index)


def _f_dirty_text(dirty):
    out = sorted("%s:%s" % (_f_text(f), hx(c.encode("utf-8", "surrogatepass")))
                 for f, c in dirty.items())
    return ";".join(out) or "-"


def _f_bytes(text):
    return text.encode("utf-8", "surrogatepass")


def _f_universe(ui_task, tasks):
    out = []
    for kind in ("title", "length", "create_step"):
        out.append((kind, None))
        out += [(kind, t) for t in tasks]
    out += [("step_title", s) for s in W3_STEPS + [W3_MISSING_STEP]]
    out += [("budget", w) for w in range(7)]
    out += [("create_task", p) for p in range(4)] + [("create_task", "todo%d" % q)
                                                     for q in range(4)]
    out += [("minutes_spent", None)]
    return out


def _f_number(field):
    return field[0] in fields.NUMBER


def _f_random_dirty(rng, universe, inst):
    """At most one field that edits an existing value; any create inputs."""
    dirty = {}
    plain = [inst._plain(f) for f in universe]
    # A field named with another task is never shown, so never dirty.
    plain = [f for f in dict.fromkeys(plain)
             if not (f[0] in ("title", "length", "create_step") and f[1] is not None)]
    existing = [f for f in plain if f[0] in fields.EXISTING]
    other = [f for f in plain if f[0] not in fields.EXISTING]
    if rng.random() < 0.5:
        dirty[rng.choice(existing)] = None
    for f in other:
        if rng.random() < 0.12:
            dirty[f] = None
    for f in dirty:
        if _f_number(f):
            dirty[f] = rng.choice(["", "0", "5", "480", "1440", "99", "0042", "1234", "7"])
        else:
            dirty[f] = rng.choice([t for t in F_TEXTS if inst._entered(f, t) == t])
    return dirty


@generator("fields")
def gen_fields(rows):
    rng = random.Random(309)
    from harness.reference.install import Install
    # 0.3 and the number filter of 0.7: what a field holds when an ordinary text field would
    # hold the text.
    for kind in F_KINDS:
        f = _f_parse(kind + ":-:0")
        probe = Install(EFF_ID, FakeClock(), None)
        for t in F_TEXTS:
            rows.append(("entered", kind, hx(_f_bytes(t)), hx(_f_bytes(probe._entered(f, t)))))
    for number in range(260):
        writes = _w3_state_writes(rng)
        lines, inst = _w3_lines(writes)
        ui = inst.ui
        ui.view = rng.choice(["day", "todo", "settings"])
        ui.day = rng.choice(W3_DAYS)
        r = rng.random()
        ui.task = None if r < 0.25 else rng.choice(W3_TASKS + [W3_MISSING_TASK])
        tasks = W3_TASKS + [W3_MISSING_TASK]
        universe = _f_universe(ui.task, tasks)
        ui.dirty = _f_random_dirty(rng, universe, inst)
        prefix = (";".join(ln.hex() for ln in lines) or "-",
                  "%s,%s,%s" % (ui.view, ui.day, ui.task or "-"), _f_dirty_text(ui.dirty))
        rows.append(("state", *prefix))
        # The discards (0.7), on a copy of the dirty fields.
        saved = dict(ui.dirty)
        inst._discard()
        rows.append(("discard", "gone", _f_dirty_text(ui.dirty)))
        ui.dirty = dict(saved)
        for f in list(ui.dirty):
            if f[0] in fields.OF_THE_TASK_VIEW:
                del ui.dirty[f]
        rows.append(("discard", "task_view", _f_dirty_text(ui.dirty)))
        ui.dirty = dict(saved)
        rows.append(("discard", "all", "-"))
        # plain, shown, content, equal
        for f in rng.sample(universe, 10):
            rows.append(("plain", _f_garbage(f, rng), _f_text(inst._plain(f))))
        for f in rng.sample(universe, 14):
            p = inst._plain(f)
            rows.append(("shown", _f_text(p), "1" if inst.field_shown(p) else "0"))
            if p == f or f[1] is None:
                if p[0] in fields.OF_THE_TASK_VIEW and p[1] is not None:
                    continue
                try:
                    content = inst.field_content(p)
                except Exception:
                    continue
                if p[0] in ("title", "length") and ui.task is None:
                    continue
                rows.append(("content", _f_text(p), hx(_f_bytes(content))))
        for _ in range(4):
            a, b = rng.choice(universe), rng.choice(universe)
            if rng.random() < 0.4:
                b = a
            pa, pb = inst._plain(a), inst._plain(b)
            rows.append(("equal", _f_text(pa), _f_text(pb), "1" if pa == pb else "0"))
        # is_input and input
        for _ in range(12):
            f = rng.choice(universe)
            p = inst._plain(f)
            shown = inst.field_shown(p)
            was = inst.field_content(p) if shown else ""
            cands = list(F_TEXTS) + [was, was + "x", was + "7", was[:-1], was + " ", " " + was,
                                     was + "\u0001", ""]
            content = rng.choice(cands)
            r = rng.random()
            before = None if r < 0.5 else rng.choice(cands + [was])
            if before is not None and rng.random() < 0.4:
                content = before + rng.choice(["x", "q", " ", "7", "\u00e9"])
            rows.append(("is_input", _f_text(p), hx(_f_bytes(content)),
                         "~" if before is None else hx(_f_bytes(before)),
                         "1" if inst.is_input(p, content, before) else "0"))
            # `input`: a shown field, input by the test, no other field that edits an existing
            # value dirty, and a state the refresh leaves alone.
            if not shown or not inst.is_input(p, content, before):
                continue
            if any(g[0] in fields.EXISTING and g != p for g in ui.dirty):
                continue
            probe = inst.clone()
            probe.ui = ui.clone()
            probe.refresh()
            if probe.ui.dirty != ui.dirty or probe.ui.task != ui.task:
                continue
            probe.field_changed(f, content, before)
            rows.append(("input", _f_text(p), hx(_f_bytes(content)),
                         "~" if before is None else hx(_f_bytes(before)),
                         _f_dirty_text(probe.ui.dirty)))



# ---- Wave 4 of M3 (WO-3.10, WO-3.11) -------------------------------------------------------

CANNOT_USE_FOLDER = "Cannot use this folder"
BANNER_TEXT = "Folder unavailable"
CLOCK_WARNING_TEXT = "A device clock looks wrong"


def _cut(s):
    """0.1 and the M3 projection (H13b d): a text up to its first U+0000, as a C string reaches
    the shell."""
    return s.split("\u0000", 1)[0]


def _canon(v):
    """The canonical JSON of screen_json.h: keys sorted, no spaces, a string escaped only for
    '"', '\\' and the control characters (as \\u00xx), anything else as its UTF-8 bytes."""
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, str):
        out = ['"']
        for ch in _cut(v):
            if ch == '"':
                out.append('\\"')
            elif ch == "\\":
                out.append("\\\\")
            elif ord(ch) < 0x20:
                out.append("\\u%04x" % ord(ch))
            else:
                out.append(ch)
        out.append('"')
        return "".join(out)
    if isinstance(v, list):
        return "[" + ",".join(_canon(x) for x in v) + "]"
    if isinstance(v, dict):
        return "{" + ",".join(_canon(k) + ":" + _canon(v[k]) for k in sorted(v)) + "}"
    raise TypeError(v)


class _NotesOn:
    """The notes of 8.4-8.6 are on, also where the timer is off: the running card (10.3) that
    hides a note (10.4) and closes an opened one (8.5) is the real one, which the core reads
    from this install's run although it draws no timer."""

    def card_note(self, task):
        return None if task == super().running_card() else self.note(task)

    def _note_stays(self, task):
        note = self.note(task)
        return note is not None and note["tappable"] and task != super().running_card()


class _M3Off(_NotesOn):
    """H13b (b): what the M3 rows keep switched off, for any reference install: the offers of
    5.3 (no panel opens in them).  The notes of 8.4-8.6 and, from M5 on, the timer are on: the
    texts of the running card (10.4) and of a done card (10.5) and the question's time in
    next_change are in the M3 projection, which only drops the timer control, the display and
    the question."""

    def offers(self, day):
        return []


class _M3Install(_M3Off, Install):
    """The reference under the scope of M3 (docs/PLAN.md H13b): the features of later milestones
    switched off, and an install with the folder state of App (storage.py): the banner, the
    damaged lines, the clock warning and the folder shown, as plain attributes."""

    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        self.unavailable = False
        self.damaged = 0
        self.folder_path = "/private/logs"

    # App's own (storage.py)
    def banner(self):
        return BANNER_TEXT if self.unavailable else None

    def damaged_text(self):
        n = self.damaged
        if n == 0:
            return None
        return "1 damaged line skipped" if n == 1 else "%d damaged lines skipped" % n

    def clock_warning(self):
        return CLOCK_WARNING_TEXT if self.newest_lc()[0] - self.now() > 600000 else None


def _s_card(c):
    """H13b (c): a card without the timer and undo parts; with its steps (D-S-2)."""
    return {"task": c["task"], "icon": c["icon"], "title": c["title"], "ticked": c["ticked"],
            "priority": c["priority"], "texts": c["texts"], "fold": c["fold"],
            "steps": c["steps"], "repeat": c["repeat"]}


def _project(s):
    """H13b (c): the screen under the M3 projection, as plain data (the texts are cut at U+0000
    by _canon, H13b d)."""
    out = {"view": s["view"], "banner": s["banner"], "can_edit": s["can_edit"],
           "next_change": s["next_change"], "day": None, "todo": None, "settings": None,
           "task": None, "next_days": None}

    def day(d):
        return {"day": d["day"], "weekday": d["weekday"], "date": d["date"],
                "parts": [{"heading": p["heading"], "create": p["create"],
                           "cards": [_s_card(c) for c in p["cards"]]}
                          for p in d["parts"]]}
    if s["day"] is not None:
        out["day"] = day(s["day"])
        out["next_days"] = [day(d) for d in s["next_days"]]
    if s["todo"] is not None:
        t = s["todo"]
        out["todo"] = {"groups": [{"heading": g["heading"], "create": g["create"],
                                   "cards": [_s_card(c) for c in g["cards"]]}
                                  for g in t["groups"]]}
    if s["settings"] is not None:
        out["settings"] = s["settings"]
    if s["task"] is not None:
        t = s["task"]
        out["task"] = {"card": _s_card(t["card"]), "title": t["title"], "length": t["length"],
                       "start": t["start"], "has_start_control": t["has_start_control"],
                       "has_repeat_control": t["has_repeat_control"], "repeat": t["repeat"],
                       "steps": t["steps"], "create_step": t["create_step"]}
    return out


S_TASKS = ["t%016x" % n for n in (1, 2, 3, 4, 5, 6, 0xa1, 0xa2, 0xb0, 0xf1)]
S_STEPS = ["s%016x" % n for n in (1, 2, 3, 4, 5, 6, 7, 0xa1)]
S_DAYS = ["2026-12-07", "2026-12-08", "1970-01-01", "9999-12-31", "2028-02-29", "2026-09-03"]
S_TITLES = ["Write the report", "x", "é€\U0001f600", "a b", "Plan", "Q\"uo\\te", "Tabs",
            "café", "あい", "Call mum", "y" * 200, "cut\u0000here", "\u0000", "tab\there", "<&>'",
            "line\nbreak", "ctl\u0001x", "Ünïcode", "9", "same", "same"]
S_FOLDERS = ["/private/logs", "/new/folder", "/home/é/Waypoint \"x\"", "/a\\b", "/" + "d" * 150]


def _s_writes(rng):
    """A random snapshot with many tasks, ties, invisible tasks, steps, values that are not
    allowed (so a default is shown) and titles with a U+0000."""
    writes = []
    for t in S_TASKS:
        if rng.random() < 0.1:
            continue
        r = rng.random()
        writes.append((t, "title", "" if r < 0.06 else rng.choice(S_TITLES)))
        writes.append((t, "created", rng.choice([0, 1, 2, 2, 5, 7])))
        if rng.random() < 0.6:
            writes.append((t, "icon", rng.choice(items.ICONS + ("bogus", "Task", 3))))
        if rng.random() < 0.6:
            writes.append((t, "prio", rng.choice([0, 1, 2, 3, 3, 2, 4, -1])))
        if rng.random() < 0.7:
            writes.append((t, "len", rng.choice([0, 15, 60, 90, 480, 1440, 1441, -5])))
        if rng.random() < 0.3:
            writes.append((t, "done", rng.choice([W3_NOW, 5])))
        if rng.random() < 0.08:
            writes.append((t, "deleted", True))
        if rng.random() < 0.7:
            start = rng.choice([None, None, 0, 100, 570, 719, 720, 1079, 1080, 1300, 1439])
            part = rng.randrange(4) if start is None else items.part_of(start)
            writes.append((t, "place", {"day": rng.choice(S_DAYS + S_DAYS[:2]), "part": part,
                                        "start": start, "at": rng.choice([5, 6, 6, 7, W3_NOW])}))
    for s in S_STEPS:
        if rng.random() < 0.15:
            continue
        writes.append((s, "task", rng.choice(S_TASKS[:5] + S_TASKS[:3] + [W3_MISSING_TASK])))
        writes.append((s, "title", "" if rng.random() < 0.08 else rng.choice(["a", "b", "step c",
                                                                             "s\u0000t", "é"])))
        writes.append((s, "pos", rng.choice([0, 1, 2, 2, 3, 5])))
        if rng.random() < 0.4:
            writes.append((s, "done", rng.choice([True, False])))
        if rng.random() < 0.08:
            writes.append((s, "deleted", True))
    if rng.random() < 0.5:
        writes.append(("settings", "budget", [rng.choice([0, 60, 480, 1440]) for _ in range(7)]))
    return writes


def _s_install(writes, extra_lines=()):
    """The lines of `writes` (each its own line, a newer l each) and an _M3Install holding them
    and `extra_lines`."""
    import json as pyjson
    from harness.fakes.interfaces import FakeRandom
    inst = _M3Install(EFF_ID, FakeClock(), FakeRandom(1))
    lines = []
    for i, (item, field, value) in enumerate(writes):
        text = value if isinstance(value, bytes) else ref_line.value_text(value).encode("utf-8")
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
             % (i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(), text))
        ln = framed_line(j)
        assert inst.apply_line(ln), (item, field, value)
        lines.append(ln)
    for ln in extra_lines:
        assert inst.apply_line(ln)
        lines.append(ln)
    return lines, inst


def _s_row(rows, inst, lines, now, unavailable, folder_error, damaged, folder, rng, dirty_for=None):
    """One row: the state, set up as the C check sets it up, and the reference's screen() of it
    under the M3 projection.  The state is the one after the refresh of 0.7 and 10.7 (what the
    caller of wp_screen_build has done), so that the C side sets up what the reference shows."""
    inst.clock.now_ms = now
    inst.unavailable = unavailable
    inst.damaged = damaged
    inst.folder_path = folder
    inst.ui.folder_error = CANNOT_USE_FOLDER if folder_error else None
    inst.refresh()
    ui = inst.ui
    shown = _project(inst.screen())
    rows.append(("screen", ";".join(ln.hex() for ln in lines) or "-",
                 "%s,%s,%s" % (ui.view, ui.day, ui.task or "-"), _f_dirty_text(ui.dirty),
                 "1" if unavailable else "0", "1" if folder_error else "0", str(damaged),
                 str(now), hx(folder.encode("utf-8")), _canon(shown)))


@generator("screen")
def gen_screen(rows):
    rng = random.Random(310)
    nows = [W3_NOW, W3_NOW, W3_NOW, 5, 0, 2 ** 53 - 1, 2 ** 53, -1, 2 ** 62]
    for number in range(480):
        writes = _s_writes(rng)
        extra = []
        far = rng.random() < 0.3
        now = rng.choice(nows)
        if far:
            # 1.14: a line of another writer whose l is ahead of the clock by about 600000.
            base = now if 0 <= now < 2 ** 53 - 700000 else W3_NOW
            ahead = rng.choice([599999, 600000, 600001, 600001, 10 ** 9, 700000])
            extra.append(ref_line.write_line(base + ahead, 0, W3_OTHER,
                                             [(rng.choice(S_TASKS), "kept", 5)]))
        lines, inst = _s_install(writes, extra)
        ui = inst.ui
        ui.view = rng.choice(["day", "day", "todo", "todo", "settings", "settings"])
        busy = [inst.value(t, "place")["day"] for t in S_TASKS
                if inst.value(t, "place") is not None]
        ui.day = rng.choice(busy + S_DAYS) if busy else rng.choice(S_DAYS)
        ui.task = None if rng.random() < 0.4 else rng.choice(S_TASKS + [W3_MISSING_TASK])
        universe = _f_universe(ui.task, S_TASKS[:5] + [W3_MISSING_TASK])
        universe = [f for f in universe if f[0] != "step_title"] + \
                   [("step_title", s) for s in S_STEPS]
        ui.dirty = _f_random_dirty(rng, universe, inst)
        if far and rng.random() < 0.5:
            ui.view = "settings"
        _s_row(rows, inst, lines, now, rng.random() < 0.12, rng.random() < 0.25,
               rng.choice([0, 0, 0, 1, 2, 17, 123456]), rng.choice(S_FOLDERS), rng)
    # Fixed states: nothing at all in every view; the first and the last day; a task view of a
    # task with several steps (some not visible); 1.14 on both sides of its limit.
    for view in ("day", "todo", "settings"):
        for unavailable in (False, True):
            lines, inst = _s_install([])
            inst.ui.view = view
            _s_row(rows, inst, lines, W3_NOW, unavailable, unavailable, 1, S_FOLDERS[0], rng)
    for day in ("1970-01-01", "9999-12-31", "2028-02-29"):
        writes = [(S_TASKS[0], "title", "On the edge"),
                  (S_TASKS[0], "place", {"day": day, "part": 0, "start": None, "at": 1})]
        lines, inst = _s_install(writes)
        inst.ui.day = day
        _s_row(rows, inst, lines, W3_NOW, False, False, 0, S_FOLDERS[0], rng)
    t = S_TASKS[0]
    writes = [(t, "title", "With steps"), (t, "len", 90), (t, "prio", 3),
              (t, "place", {"day": "2026-12-08", "part": 1, "start": 570, "at": 5})]
    for k, s in enumerate(S_STEPS[:5]):
        writes += [(s, "task", t), (s, "title", "step %d" % k), (s, "pos", [3, 1, 4, 1, 5][k])]
    writes += [(S_STEPS[0], "done", True), (S_STEPS[1], "done", True), (S_STEPS[2], "deleted", True),
               (S_STEPS[3], "done", False)]
    for mode in range(4):
        lines, inst = _s_install(writes)
        inst.ui.view, inst.ui.day, inst.ui.task = "day", "2026-12-08", t
        if mode == 1:
            inst.ui.dirty = {("title", None): "New title", ("create_step", None): "next"}
        if mode == 2:
            inst.ui.dirty = {("length", None): "45", ("create_task", 1): "typed"}
        if mode == 3:
            inst.ui.dirty = {("step_title", S_STEPS[0]): "Renamed", ("create_task", 1): "typed"}
        _s_row(rows, inst, lines, W3_NOW, False, False, 0, S_FOLDERS[0], rng)
    for ahead in (-5, 0, 599999, 600000, 600001, 600002, 10 ** 12):
        far = ref_line.write_line(W3_NOW + ahead if ahead > -W3_NOW else 1, 0, W3_OTHER,
                                  [(t, "kept", 5)])
        for now in (W3_NOW, W3_NOW + ahead + 600000, 0):
            lines, inst = _s_install([(t, "title", "x")], [far])
            inst.ui.view = "settings"
            _s_row(rows, inst, lines, now, False, False, 0, S_FOLDERS[0], rng)
    _s4_rows(rows)      # M4 (WO-4.07): last, so the rows above stay as they were
    _s5_rows(rows)      # steps on cards (docs/PLAN.md D-S-5): after them (TEST-11)
    _s6_rows(rows)      # step icons (docs/PLAN.md "Step icons"): last (TEST-11)


# ---- ui (WO-3.11): 0.1, 0.7, 10.1 ---------------------------------------------------------

U_NOWS = [W3_NOW] * 8 + [W3_NOW + 1, W3_NOW + 60000, 5, 0, -1, 2 ** 53]
U_EDITS = [
    lambda r: (r.choice(W3_STEPS), "deleted", True),
    lambda r: (r.choice(W3_TASKS), "deleted", True),
    lambda r: (r.choice(W3_TASKS), "title", r.choice(W3_TITLES)),
    lambda r: (r.choice(W3_STEPS), "title", r.choice(["a", "b", "other"])),
    lambda r: (r.choice(W3_STEPS), "pos", r.choice([0, 1, 2, 9])),
    lambda r: (r.choice(W3_TASKS), "len", r.choice([0, 15, 480])),
    lambda r: (r.choice(W3_STEPS), "task", r.choice(W3_TASKS)),
    lambda r: ("settings", "budget", [r.choice([0, 60, 480]) for _ in range(7)]),
]


def _c_bytes(text):
    """A field's text as a C string reaches wp_field_changed: UTF-8, a surrogate in its three
    bytes (waypoint.h).  No U+0000: a C string has none (waypoint.h lets the shell pass C0 80,
    but wp_input_clean drops those two bytes, as the reference's utf-8 decoder does)."""
    b = text.encode("utf-8", "surrogatepass")
    assert b"\x00" not in b
    return b


def _u_content(rng, inst, p, shown):
    cur = inst.field_content(p) if shown else ""
    cands = [cur + "x", cur + "7", cur[:-1], "", "New title", "42", "480", "99999", " lead",
             "tab\there", cur, cur, "x" * 210, "a\u0001b", "é", "1 2", "0", "  ", "7a8", "1440",
             "ab\ud83d", "\U0001f600" * 3]
    return rng.choice(cands), cands + [cur]


class _UiSeq:
    """One sequence of events on the reference's App over the Python fakes, written as rows."""

    APP = App

    def __init__(self, rows, number, lines, own_pre, view, day, task):
        from harness.fakes.interfaces import FakeDisk, FakeFolder, FakePrivateStorage
        from harness.vectors import storage_scenarios as ss
        self.rows = rows
        self.own, self.other = W3_INSTALL + ".log", W3_OTHER + ".log"
        self.clock = FakeClock(now_ms=W3_NOW)
        self.rnd = ss._Recording(5)
        self.private = FakePrivateStorage()
        self.private.put("install id", W3_INSTALL.encode())
        disk = FakeDisk()
        self.folder = disk.folders[W3_ROOT] = FakeFolder()
        self.other_bytes = b"".join(lines)
        if lines:
            self.folder.deliver(self.other, self.other_bytes)
        if own_pre:
            self.folder.deliver(self.own, own_pre)
        self.app = self.APP(self.clock, self.rnd, self.private, disk)
        assert self.app.exit is None
        self.ui = self.app.ui
        self.ui.view, self.ui.day, self.ui.task = view, day, task
        self.k = 0
        rows.append(("seq", str(number), ";".join(ln.hex() for ln in lines) or "-", hx(own_pre or b""),
                     str(W3_NOW), "%s,%s,%s" % (view, day, task or "-")))

    def begin(self, now, force=None):
        self.before_log = bytes(self.folder.files.get(self.own, b""))
        self.rnd.draws = []
        self.rnd.forced.clear()
        # An event that gives no bytes draws the clock's (6.3: a read pass may write a segment,
        # whose id is drawn); the C tests do the same.
        self.rnd.force(force if force is not None else (now & (2 ** 64 - 1)).to_bytes(8, "big"))
        self.clock.jump_to(now)

    def outputs(self):
        app, ui = self.app, self.ui
        assert app.exit is None
        after = bytes(self.folder.files.get(self.own, b""))
        assert after.startswith(self.before_log)
        return (hx(after[len(self.before_log):]), str(len(self.rnd.draws)), _f_dirty_text(ui.dirty),
                "1" if ui.folder_error else "0", "1" if app.unavailable else "0", ui.task or "-")

    def chg(self, field, content, before, now, force, garbage=None):
        self.begin(now, force)
        self.app.field_changed(field, content, before)
        self.rows.append(("chg", garbage or _f_text(field), hx(_c_bytes(content)),
                          "~" if before is None else hx(_c_bytes(before)), str(now), hx(force),
                          *self.outputs()))

    def ent(self, field, now, force, garbage=None):
        self.begin(now, force)
        self.app.field_enter(field)
        self.rows.append(("ent", garbage or _f_text(field), str(now), hx(force), *self.outputs()))

    def pass_(self, now):
        self.begin(now)
        self.app.read_pass()
        self.rows.append(("pass", str(now), *self.outputs()))

    def thirty(self, now):
        self.begin(now)
        self.app.thirty_seconds_passed()
        self.rows.append(("thirty", str(now), *self.outputs()))

    def deliver(self, line):
        self.other_bytes += line
        self.folder.deliver(self.other, self.other_bytes)
        self.rows.append(("deliver", line.hex()))

    def put(self, name, data):
        """A file of any name in the folder (1.15: conflict copies, files that are no log)."""
        self.folder.deliver(name, data)
        self.rows.append(("file", hx(name.encode("utf-8")), hx(data)))

    def behind(self):
        self.k += 1
        ln = ref_line.write_line(1, self.k, W3_INSTALL, [(W3_TASKS[0], "kept", 70 + self.k)])
        self.folder.deliver(self.own, bytes(self.folder.files.get(self.own, b"")) + ln)
        self.rows.append(("behind", ln.hex()))

    def fault(self, kind, good=0):
        if kind == "failappend":
            self.folder.fail_append = 1
            self.rows.append(("failappend",))
        elif kind == "failflush":
            self.folder.fail_flush = 1
            self.rows.append(("failflush",))
        elif kind == "cachefail":
            self.private.fail_cache_after, self.private.fail_cache = good, 1
            self.rows.append(("cachefail", str(good), "1"))
        elif kind == "unavail":
            self.folder.available = not self.folder.available
            self.rows.append(("unavail", "1" if self.folder.available else "0"))
        elif kind == "ferr":
            self.ui.folder_error = CANNOT_USE_FOLDER
            self.rows.append(("ferr",))
        elif kind == "limit":
            self.deliver(ref_line.write_line(2 ** 53 - 1, 2 ** 53 - 1, W3_OTHER,
                                             [(W3_TASKS[0], "kept", 9)]))
        else:
            raise ValueError(kind)

    def end(self):
        self.rows.append(("end",))


@generator("ui")
def gen_ui(rows):
    rng = random.Random(311)
    for number in range(170):
        writes = _w3_state_writes(rng)
        lines, _ = _w3_lines(writes)
        own_pre = None
        if rng.random() < 0.2:
            own_pre = ref_line.write_line(1, 0, W3_INSTALL, [(W3_TASKS[1], "kept", 3)])
        task = None if rng.random() < 0.3 else rng.choice(W3_TASKS + [W3_MISSING_TASK])
        q = _UiSeq(rows, number, lines, own_pre, rng.choice(["day", "todo", "settings"]),
                   rng.choice(W3_DAYS), task)
        app, ui = q.app, q.ui
        kinds = ["chg"] * 40 + ["ent"] * 30 + ["pass"] * 8 + ["thirty"] * 3 + ["deliver"] * 8 + \
                ["behind"] * 3 + ["failappend"] * 1 + ["failflush"] * 1 + ["cachefail"] * 3 + \
                ["unavail"] * 1 + ["ferr"] * 4 + ["limit"] * 1

        def pick_field(dirty_share):
            universe = _f_universe(ui.task, W3_TASKS + [W3_MISSING_TASK])
            r = rng.random()
            if r < dirty_share and ui.dirty:
                return rng.choice(list(ui.dirty))
            shown = [f for f in universe if app.field_shown(app._plain(f))]
            if r < 0.85 and shown:
                return rng.choice(shown)
            return rng.choice(universe)

        for _ in range(rng.randrange(8, 22)):
            kind = rng.choice(kinds)
            now = rng.choice(U_NOWS)
            if kind == "chg":
                field = pick_field(0.2)
                p = app._plain(field)
                content, cands = _u_content(rng, app, p, app.field_shown(p))
                before = None if rng.random() < 0.6 else rng.choice(cands)
                if before is not None and rng.random() < 0.4:
                    content = before + rng.choice(["x", "q", " ", "7", "\u00e9"])
                q.chg(field, content, before, now, rng.randbytes(8), _f_garbage(field, rng))
            elif kind == "ent":
                field = pick_field(0.7)
                q.ent(field, now, rng.randbytes(8), _f_garbage(field, rng))
            elif kind == "pass":
                q.pass_(now)
            elif kind == "thirty":
                q.thirty(now)
            elif kind == "deliver":
                q.k += 1
                q.deliver(ref_line.write_line(W3_NOW + 10 * q.k, 0, W3_OTHER,
                                              [rng.choice(U_EDITS)(rng)]))
            elif kind == "behind":
                q.behind()
            else:
                q.fault(kind, rng.choice([0, 0, 1, 2]))
        q.end()
    # The commit of 0.7 under each fault of 1.12 (the commit stops at step 2 or 3, or the edit
    # fails or is rebuilt), for every kind of field that edits an existing value, then the other
    # action: Enter in the same field, input in another field, input in the same field, a read
    # pass, and Enter in a create input.  TEST-11: after the random phase.
    task, step = W3_TASKS[0], W3_STEPS[0]
    base = [(task, "title", "Task"), (task, "len", 30),
            (task, "place", {"day": "2026-12-08", "part": 1, "start": None, "at": 5}),
            (step, "task", task), (step, "title", "a"), (step, "pos", 1)]
    lines, _ = _w3_lines(base)
    mine = {"title": ("title", None), "length": ("length", None), "step_title": ("step_title", step),
            "budget": ("budget", 3)}
    typed = {"title": "New title", "length": "45", "step_title": "Renamed", "budget": "120"}
    others = [("create_step", None), ("create_task", 1), ("create_task", "todo3"), ("budget", 5),
              ("title", None), ("length", None)]
    faults = [None, "behind", "failappend", "failflush", "cachefail", "limit", "unavail"]
    number = 1000
    for name, field in mine.items():
        for fault in faults:
            for follow in ("enter", "other", "same", "pass", "create_enter"):
                number += 1
                view = "settings" if name == "budget" else "day"
                q = _UiSeq(rows, number, lines, None, view, "2026-12-08",
                           None if name == "budget" else task)
                q.chg(field, typed[name], None, W3_NOW, b"\x01" * 8)
                if fault == "behind":
                    q.behind()
                elif fault == "unavail":
                    q.fault("unavail")
                elif fault:
                    q.fault(fault)
                q.fault("ferr")
                if follow == "enter":
                    q.ent(field, W3_NOW + 1, b"\x02" * 8)
                elif follow == "other":
                    other = [o for o in others if o != field and q.app.field_shown(q.app._plain(o))]
                    q.chg(other[0], "x1", None, W3_NOW + 1, b"\x02" * 8)
                elif follow == "same":
                    q.chg(field, typed[name] + "9", None, W3_NOW + 1, b"\x02" * 8)
                elif follow == "pass":
                    q.pass_(W3_NOW + 1)
                else:
                    q.chg(("create_step", None) if name != "budget" else ("create_task", "todo0"),
                          "later", None, W3_NOW, b"\x03" * 8)
                    q.ent(("create_step", None) if name != "budget" else ("create_task", "todo0"),
                          W3_NOW + 2, b"\x04" * 8)
                if fault in ("unavail", "failappend", "failflush"):
                    if fault == "unavail":
                        q.fault("unavail")      # the folder is there again
                    q.thirty(W3_NOW + 3)        # the attempt of 1.10
                q.pass_(W3_NOW + 4)
                q.end()
    # 0.7, "discarded": a dirty step title goes when its step is no longer a visible step of the
    # open task's view (the other writer deletes it, moves it to another task, or the task goes),
    # whatever comes next; and a dirty field of a task view whose task is deleted goes with it.
    base = [(task, "title", "Task"), (W3_TASKS[1], "title", "Other"),
            (step, "task", task), (step, "title", "a"), (step, "pos", 1),
            (W3_STEPS[1], "task", task), (W3_STEPS[1], "title", "b"), (W3_STEPS[1], "pos", 2)]
    lines, _ = _w3_lines(base)
    gone = {"deleted": (step, "deleted", True), "moved": (step, "task", W3_TASKS[1]),
            "task deleted": (task, "deleted", True), "other step": (W3_STEPS[1], "deleted", True)}
    for what, edit in gone.items():
        for follow in ("pass", "other", "enter", "same", "thirty"):
            number += 1
            q = _UiSeq(rows, number, lines, None, "day", "2026-12-08", task)
            q.chg(("step_title", step), "Renamed", None, W3_NOW, b"\x01" * 8)
            q.deliver(ref_line.write_line(W3_NOW + 100, 0, W3_OTHER, [edit]))
            if follow == "pass":
                q.pass_(W3_NOW + 1)
            elif follow == "thirty":
                q.thirty(W3_NOW + 1)
            elif follow == "other":
                q.pass_(W3_NOW)         # (the read pass of the next event decides nothing here)
                q.chg(("create_step", None), "more", None, W3_NOW + 1, b"\x02" * 8)
            elif follow == "enter":
                q.ent(("step_title", step), W3_NOW + 1, b"\x02" * 8)
            else:
                q.chg(("step_title", step), "Renamed again", None, W3_NOW + 1, b"\x02" * 8)
            q.pass_(W3_NOW + 2)
            q.end()
            # the same, with the change read in by the read pass of an event that is not input
            number += 1
            q = _UiSeq(rows, number, lines, None, "day", "2026-12-08", task)
            q.chg(("step_title", step), "Renamed", None, W3_NOW, b"\x01" * 8)
            q.deliver(ref_line.write_line(W3_NOW + 100, 0, W3_OTHER, [edit]))
            q.chg(("step_title", step), "Renamed", None, W3_NOW + 1, b"\x02" * 8)   # not input
            q.ent(("create_step", None), W3_NOW + 1, b"\x02" * 8)
            q.end()
    # 10.1: every start opens the Day view on today (the device's local date, clamped to
    # 1970-01-01..9999-12-31); nothing is open.
    for now, offset in [(W3_NOW, 0), (W3_NOW, 840), (W3_NOW, -720), (0, 0), (0, -1), (-10 ** 12, 0),
                        (86399999, 0), (86399999, 1), (253402300799999, 0), (253402300799999, 1),
                        (253402300800000, 0), (2 ** 53, 0), (2 ** 53 - 1, 840),
                        (1709164800000, 0), (1709164799999, 60)]:
        inst = Install(EFF_ID, FakeClock(now_ms=now, utc_offset_min=offset), None)
        rows.append(("open", str(now), str(offset), inst.ui.day))


# ---- api_ui (WO-3.12): the controls, wp_time_passed and wp_screen_now (0.1, 3.2-3.9, 10.2, 10.7) --

class _M3App(_M3Off, App):
    """The reference App under the scope of M3 (docs/PLAN.md H13b): later features off.  No
    "Undo" control is shown (the core of M3 makes no slot, 7.1: M4)."""

    def _undo_control(self, task, field):
        return None


class _ApiSeq(_UiSeq):
    """A sequence of controls, read passes and screens on the reference's App of M3 scope."""

    APP = _M3App

    def press(self, name, args, tokens, now, force):
        self.begin(now, force)
        self.app.press(name, *args)
        self.rows.append(("press", name, ",".join(tokens) or "-", str(now), hx(force),
                          *self.outputs(), "%s,%s" % (self.ui.view, self.ui.day)))

    def screen(self, now):
        self.begin(now)
        shown = _project(self.app.screen())
        self.rows.append(("screen", str(now), *self.outputs(), _canon(shown)))

    def time(self, now):
        self.begin(now)
        self.app.refresh()
        self.rows.append(("time", str(now), *self.outputs()))


A_PARTS = [0, 1, 2, 3]
A_STARTS = [0, 100, 569, 570, 719, 720, 1079, 1080, 1439]
A_STAMPS = [(1, 2, "0123456789abcdef"), (W3_NOW, 0, W3_INSTALL)]
A_FOLDERS = [W3_ROOT, "/no/such/folder"]


def _a_tok(v):
    if v is None:
        return "~"
    if v is True:
        return "1"
    if v is False:
        return "0"
    return str(v)


def _a_args(name, rng, q):
    """A press of `name` with arguments no control cannot give: (python args, tokens)."""
    app, ui = q.app, q.app.ui
    shown = app.view_tasks()
    universe = W3_TASKS + [W3_MISSING_TASK]

    def task():
        r = rng.random()
        if ui.task is not None and r < 0.4:
            return ui.task
        if shown and r < 0.75:
            return rng.choice(shown)
        return rng.choice(universe)

    def step():
        mine = app.steps(ui.task) if ui.task is not None else []
        if mine and rng.random() < 0.7:
            return rng.choice(mine)
        return rng.choice(W3_STEPS + [W3_MISSING_STEP])

    def before(me):
        mine = app.steps(ui.task) if ui.task is not None else []
        r = rng.random()
        if r < 0.3:
            return None
        if mine and r < 0.8:
            return rng.choice(mine + [me])
        return rng.choice(W3_STEPS + [W3_MISSING_STEP])

    if name == "show_view":
        a = [rng.choice(views.VIEWS)]
    elif name in ("show_previous_day", "show_next_day", "show_today", "open_panel", "close_panel",
                  "change_folder_tapped", "still_working", "stop_now", "save_minutes_spent"):
        a = []
    elif name == "change_folder":
        a = [rng.choice(A_FOLDERS)]
    elif name in ("open_task", "close_task", "close_note", "tick", "untick", "delete_task",
                  "put_on_todo", "clear_start", "move_to_next_day", "start_timer", "stop_timer",
                  "keep_length"):
        a = [task()]
    elif name == "open_note":
        a = [task(), rng.random() < 0.5]
    elif name == "set_icon":
        a = [task(), rng.choice(items.ICONS)]
    elif name == "set_priority":
        a = [task(), rng.choice([0, 1, 2, 3])]
    elif name == "put_on_day":
        a = [task(), rng.choice(W3_DAYS + [ui.day, ui.day]), rng.choice(A_PARTS)]
    elif name == "set_start":
        a = [task(), rng.choice(A_STARTS)]
    elif name in ("tick_step", "untick_step", "delete_step"):
        a = [step()]
    elif name == "move_step":
        st = step()
        a = [st, before(st)]
    elif name == "undo":
        a = [task(), rng.choice(views.UNDO_FIELDS[:3]), rng.choice(A_STAMPS)]
    elif name == "use_usual":
        a = [task(), rng.choice([5, 7, 30, 480])]
    else:
        raise ValueError(name)
    tokens = [("%d:%d:%s" % x) if isinstance(x, tuple) else _a_tok(x) for x in a]
    return a, tokens


A_PRESSES = (
    ["show_view"] * 3 + ["show_previous_day"] * 2 + ["show_next_day"] * 2 + ["show_today"] * 2 +
    ["open_task"] * 5 + ["close_task"] * 3 + ["open_panel", "close_panel", "open_note",
                                              "close_note", "set_icon"] * 1 +
    ["set_icon"] * 2 + ["set_priority"] * 3 + ["tick"] * 4 + ["untick"] * 4 + ["delete_task"] * 2 +
    ["put_on_todo"] * 3 + ["put_on_day"] * 4 + ["set_start"] * 3 + ["clear_start"] * 3 +
    ["tick_step"] * 3 + ["untick_step"] * 3 + ["delete_step"] * 2 + ["move_step"] * 4 +
    ["change_folder_tapped"] * 2 + ["change_folder"] * 2 + ["move_to_next_day", "start_timer",
                                                            "stop_timer", "still_working",
                                                            "stop_now", "save_minutes_spent",
                                                            "undo", "use_usual", "keep_length"])


@generator("api_ui")
def gen_api_ui(rows):
    rng = random.Random(312)
    kinds = ["press"] * 70 + ["chg"] * 14 + ["ent"] * 6 + ["pass"] * 4 + ["thirty"] * 2 + \
            ["deliver"] * 5 + ["behind"] * 2 + ["failappend"] + ["failflush"] + ["cachefail"] * 2 + \
            ["unavail"] + ["ferr"] * 3 + ["time"] * 2 + ["screen"] * 18
    for number in range(260):
        writes = _w3_state_writes(rng)
        lines, _ = _w3_lines(writes)
        own_pre = None
        if rng.random() < 0.15:
            own_pre = ref_line.write_line(1, 0, W3_INSTALL, [(W3_TASKS[1], "kept", 3)])
        task = None if rng.random() < 0.4 else rng.choice(W3_TASKS + [W3_MISSING_TASK])
        q = _ApiSeq(rows, number, lines, own_pre, rng.choice(["day", "day", "todo", "settings"]),
                    rng.choice(W3_DAYS), task)
        app, ui = q.app, q.ui
        for _ in range(rng.randrange(10, 30)):
            kind = rng.choice(kinds)
            now = rng.choice(U_NOWS)
            if kind == "press":
                name = rng.choice(A_PRESSES)
                args, tokens = _a_args(name, rng, q)
                q.press(name, args, tokens, now, rng.randbytes(8))
            elif kind in ("chg", "ent"):
                universe = _f_universe(ui.task, W3_TASKS + [W3_MISSING_TASK])
                shown = [f for f in universe if app.field_shown(app._plain(f))]
                field = rng.choice(shown if shown and rng.random() < 0.85 else universe)
                if kind == "ent":
                    q.ent(field, now, rng.randbytes(8))
                else:
                    p = app._plain(field)
                    content, _ = _u_content(rng, app, p, app.field_shown(p))
                    q.chg(field, content, None, now, rng.randbytes(8))
            elif kind == "pass":
                q.pass_(now)
            elif kind == "thirty":
                q.thirty(now)
            elif kind == "deliver":
                q.k += 1
                q.deliver(ref_line.write_line(W3_NOW + 10 * q.k, 0, W3_OTHER,
                                              [rng.choice(U_EDITS)(rng)]))
            elif kind == "behind":
                q.behind()
            elif kind == "time":
                q.time(now)
            elif kind == "screen":
                q.screen(now)
            else:
                q.fault(kind, rng.choice([0, 0, 1, 2]))
        q.screen(W3_NOW)
        q.end()
    # Every control in every context: the view (and the task view) the control is used in, the
    # folder available or not, a dirty field or none.  The control is shown or not by 0.1 and
    # 10.2; the commit of 0.7 comes first in every case.  TEST-11: after the random phase.
    t0, t1, t2 = W3_TASKS[0], W3_TASKS[1], W3_TASKS[2]
    s0, s1, s2, s3 = W3_STEPS[:4]
    base = [(t0, "title", "Task zero"), (t0, "len", 30),
            (t0, "place", {"day": "2026-12-08", "part": 1, "start": 570, "at": 5}),
            (t1, "title", "Task one"),
            (t2, "title", "Task two"), (t2, "done", 5),
            (t2, "place", {"day": "2026-12-08", "part": 0, "start": None, "at": 5}),
            (s0, "task", t0), (s0, "title", "a"), (s0, "pos", 1),
            (s1, "task", t0), (s1, "title", "b"), (s1, "pos", 2), (s1, "done", True),
            (s2, "task", t0), (s2, "title", "c"), (s2, "pos", 3),
            (s3, "task", t1), (s3, "title", "d"), (s3, "pos", 1)]
    base_lines, _ = _w3_lines(base)
    icon = items.ICONS[1]
    each = [("show_view", [v]) for v in views.VIEWS] + \
           [(n, []) for n in ("show_previous_day", "show_next_day", "show_today",
                              "change_folder_tapped")] + \
           [("open_task", [t]) for t in (t0, t1, t2)] + [("close_task", [t]) for t in (t0, t1)] + \
           [("set_icon", [t0, icon]), ("set_icon", [t1, icon]), ("set_priority", [t0, 2]),
            ("set_priority", [t1, 3]), ("tick", [t0]), ("tick", [t2]), ("untick", [t0]),
            ("untick", [t2]), ("delete_task", [t0]), ("delete_task", [t1]),
            ("put_on_todo", [t0]), ("put_on_todo", [t1]), ("put_on_day", [t0, "2026-12-08", 1]),
            ("put_on_day", [t0, "2026-12-09", 2]), ("put_on_day", [t1, "2026-12-08", 1]),
            ("put_on_day", [t2, "1970-01-01", 3]), ("set_start", [t0, 600]),
            ("set_start", [t1, 600]), ("clear_start", [t0]), ("clear_start", [t1]),
            ("tick_step", [s0]), ("tick_step", [s1]), ("tick_step", [s3]),
            ("untick_step", [s0]), ("untick_step", [s1]), ("untick_step", [s3]),
            ("delete_step", [s0]), ("delete_step", [s3]), ("move_step", [s0, None]),
            ("move_step", [s0, s2]), ("move_step", [s0, s0]), ("move_step", [s0, s3]),
            ("move_step", [s3, s0]), ("move_step", [s3, None]),
            ("change_folder", [W3_ROOT]), ("change_folder", ["/no/such/folder"])]
    # The controls of later milestones: M3 shows none of them, so each does what the frame does
    # (the commit of 0.7, the end of "Cannot use this folder") and nothing more; one sequence.
    later = [("open_panel", []), ("close_panel", []), ("open_note", [t0, False]),
             ("open_note", [t0, True]), ("close_note", [t0]), ("still_working", []),
             ("stop_now", []), ("save_minutes_spent", []), ("move_to_next_day", [t0]),
             ("start_timer", [t0]), ("stop_timer", [t0]),
             ("undo", [t0, "place", (1, 2, "0123456789abcdef")]),
             ("undo", [t0, "len", (1, 2, "0123456789abcdef")]),
             ("undo", [t0, "deleted", (1, 2, "0123456789abcdef")]),
             ("use_usual", [t0, 7]), ("keep_length", [t0])]
    contexts = [(v, tk, ua, d) for v in views.VIEWS for tk in (None, t0, t1)
                for ua in (False, True) for d in (False, True)
                if not (ua and d) and not (tk == t1 and (ua or d))]
    number = 2000
    for view, open_task, unavailable, dirty in contexts:
        for name, args in each:
            number += 1
            q = _ApiSeq(rows, number, base_lines, None, view, "2026-12-08", open_task)
            if unavailable:
                q.fault("unavail")
                q.pass_(W3_NOW)         # the mode of 1.10 is entered by the pass that finds it
            if dirty:
                field = ("title", None) if open_task else ("budget", 2) if view == "settings" \
                    else ("create_task", 1) if view == "day" else ("create_task", "todo0")
                if field[0] == "title":
                    q.chg(field, "Dirty title", None, W3_NOW, b"\x01" * 8)
                else:
                    q.chg(field, "12" if field[0] == "budget" else "Typed", None, W3_NOW,
                          b"\x01" * 8)
            if rng.random() < 0.2:
                q.fault("ferr")
            tokens = [("%d:%d:%s" % x) if isinstance(x, tuple) else _a_tok(x) for x in args]
            q.press(name, args, tokens, W3_NOW + 1, b"\x02" * 8)
            q.screen(W3_NOW + 2)
            q.end()
        number += 1
        q = _ApiSeq(rows, number, base_lines, None, view, "2026-12-08", open_task)
        if unavailable:
            q.fault("unavail")
            q.pass_(W3_NOW)
        if dirty:
            field = ("title", None) if open_task else ("budget", 2) if view == "settings" \
                else ("create_task", 1) if view == "day" else ("create_task", "todo0")
            q.chg(field, "Dirty title" if field[0] == "title" else
                  "12" if field[0] == "budget" else "Typed", None, W3_NOW, b"\x01" * 8)
        q.fault("ferr")
        for k, (name, args) in enumerate(later):
            tokens = [("%d:%d:%s" % x) if isinstance(x, tuple) else _a_tok(x) for x in args]
            q.press(name, args, tokens, W3_NOW + 1 + k, b"\x02" * 8)
            if k % 5 == 4:
                q.screen(W3_NOW + 2 + k)
        q.screen(W3_NOW + 100)
        q.end()
    # 0.1: a press that waited names a control of an earlier screen; the control is tested after
    # the commit and the refresh.  A tick that has become an un-tick, a step another writer
    # deleted or moved, a task view of a task that is gone.
    changes = {"done": (t0, "done", 7), "deleted": (t0, "deleted", True),
               "step deleted": (s0, "deleted", True), "step moved": (s0, "task", t1),
               "placed away": (t0, "place", {"day": "2026-12-09", "part": 1, "start": None,
                                             "at": 9}),
               "unplaced": (t0, "place", None)}
    pressed = [("tick", [t0]), ("untick", [t0]), ("tick_step", [s0]), ("delete_step", [s0]),
               ("move_step", [s0, s1]), ("set_start", [t0, 600]), ("clear_start", [t0]),
               ("close_task", [t0]), ("set_priority", [t0, 1]), ("put_on_todo", [t0]),
               ("open_task", [t0])]
    for what, edit in changes.items():
        for name, args in pressed:
            number += 1
            q = _ApiSeq(rows, number, base_lines, None, "day", "2026-12-08", t0)
            q.deliver(ref_line.write_line(W3_NOW + 100, 0, W3_OTHER, [edit]))
            tokens = [_a_tok(x) for x in args]
            q.press(name, args, tokens, W3_NOW + 1, b"\x02" * 8)
            q.screen(W3_NOW + 2)
            q.end()
    # The arguments no control can give (waypoint.h WP_INVALID_ARGUMENT, MEM-4), by the reference's
    # own tests of a control's arguments (views.py _checked, items.py): an icon that is not one of
    # 10.6, a day that is not one of 1970-01-01..9999-12-31 (an 11-byte array without NUL too), a
    # part, start or priority outside the controls' ranges.  The values the controls can give
    # at their edges follow as "good" rows.
    bad_icons = [b"", b"bogus", b"Task", b"TASK", b"task ", b" task", b"tas", b"tasks", b"hom\xc3\xa9",
                 b"x" * 200, b"0", b"people\n"]
    for icon in bad_icons:
        assert icon.decode("utf-8") not in items.ICONS
        rows.append(("badicon", hx(icon) or "-"))
    for icon in items.ICONS:
        rows.append(("goodicon", icon))
    bad_days = ["2026-13-01", "2026-00-10", "2026-02-30", "2026-02-29", "1969-12-31", "0000-01-01",
                "10000-1-1", "2026-1-01", "2026-12-8", "26-12-08", "2026/12/08", "2026-12-0a",
                "2026-12-32", "9999-12-32", "+026-12-08", "", "          ", "2026-12-08x",
                "xxxxxxxxxxx", "2026-12-08\n"]
    for day in bad_days:
        raw = day.encode("ascii")
        assert len(raw) <= 11
        if len(raw) < 11:
            assert items.to_date(day) is None or day == "2026-12-08\n", day
        raw = raw.ljust(11, b"\0") if len(raw) < 11 else raw
        # an 11-byte array whose first NUL is missing is no day; one with a NUL is read up to it
        assert len(raw) == 11
        rows.append(("badday", hx(raw)))
    for day in ["1970-01-01", "9999-12-31", "2028-02-29", "2026-12-08", "2026-12-09"]:
        assert items.to_date(day) is not None
        rows.append(("goodday", day))
    for kind, low, high, bad in (("prio", 0, 4, [-1, 4, 5, 2 ** 31 - 1, -2 ** 31, 1000]),
                                 ("part", 0, 4, [-1, 4, 7, 2 ** 31 - 1, -2 ** 31]),
                                 ("start", 0, 1440, [-1, 1440, 1441, 2 ** 31 - 1, -2 ** 31, 86400])):
        for v in bad:
            assert not items.is_int(v, low, high)
            rows.append(("badint", kind, str(v)))
        for v in (low, high - 1):
            assert items.is_int(v, low, high)
            rows.append(("goodint", kind, str(v)))



# ---- Wave 1 of M4 (WO-4.02, WO-4.03, WO-4.04) --------------------------------------------

def _o_place_text(place):
    return "-" if place is None else "%s/%d/%d" % (
        place["day"], place["part"], -1 if place["start"] is None else place["start"])


def _o_tasks_text(inst):
    """The records offers_test.c builds: id:len:done:deleted:titled:place (place "-" or
    "day/part/start"); the reference's visible is asserted to be titled and not deleted."""
    out = []
    for t in inst.task_ids():
        val = inst.value
        titled = val(t, "title") != ""
        assert inst.visible(t) == (titled and not val(t, "deleted"))
        out.append(":".join((t, str(val(t, "len")), "0" if val(t, "done") is None else "1",
                             "1" if val(t, "deleted") else "0", "1" if titled else "0",
                             _o_place_text(val(t, "place")))))
    return ";".join(out) or "-"


def _o_budget_text(inst):
    return ",".join(str(n) for n in inst.value("settings", "budget"))


def _o_offers_text(offers):
    out = []
    for o in offers:
        for text in (o["first"], o["second"] or ""):
            assert not any(c in text for c in ";|:,\t")
        out.append("|".join((o["task"], o["first"], "1" if o["first_amber"] else "0",
                             o["second"] or "-", "1" if o["blue"] else "0")))
    return ";".join(out) or "-"


def _o_clock_for(today):
    """A clock whose local date is `today` (a day string)."""
    n = items.to_date(today).toordinal() - items.FIRST_DAY.toordinal()
    return FakeClock(n * 86_400_000 + 3_600_000)


def _o_install(writes, today):
    inst = Install(EFF_ID, _o_clock_for(today), None)
    for i, (item, field, value) in enumerate(writes):
        text = value if isinstance(value, bytes) else ref_line.value_text(value).encode("utf-8")
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[["%s","%s",%s]]}'
             % (i + 1, item.encode(), field.encode(), text))
        assert inst.apply_line(framed_line(j)), (item, field, value)
    assert inst.today() == today
    return inst


def _o_shift(day, k):
    n = items.to_date(day).toordinal() + k
    n = min(max(n, items.FIRST_DAY.toordinal()), items.LAST_DAY.toordinal())
    return items.to_day(datetime.date.fromordinal(n))


def _o_same_number(day):
    """Another day with the same day number (another month, or another year): the days of 5.1
    are compared whole."""
    date = items.to_date(day)
    for month, year in ((date.month % 12 + 1, date.year), (date.month, date.year + 1),
                        (date.month, date.year - 1)):
        try:
            other = datetime.date(year, month, date.day)
        except ValueError:
            continue
        if items.FIRST_DAY <= other <= items.LAST_DAY:
            return items.to_day(other)
    return _o_shift(day, -1)


OFFERS_IDS = ["t00000000000000a1", "t00000000000000a2", "t00000000000000a3", "t00000000000000b0",
              "t00000000000000b1", "t00000000000000c0", "t0123456789abcdef", "t0123456789abcdee",
              "tfedcba9876543210", "t0000000000000001", "t0000000000000010", "t00000000000000ff"]
OFFERS_DAYS = ["2026-12-06", "2026-12-07", "2026-12-08", "2026-12-09", "2026-12-10", "2026-12-11",
               "2026-12-12", "2026-12-13", "2028-02-29", "2028-02-28", "1970-01-01", "1970-01-02",
               "9999-12-30", "9999-12-31", "2026-12-31", "2027-01-01"]
OFFERS_LENS = [0, 1, 15, 30, 30, 30, 60, 60, 60, 60, 90, 120, 480, 1440]
OFFERS_NOT_TASK = ["", "x", "t", "t0123456789abcde", "t0123456789abcdefg", "tfedcba98765432100",
                   "T0123456789ABCDEF", "t0123456789abcdef\u0000", "s0123456789abcdef", "\u0000",
                   "settings", "t00000000000000A1"]


def _o_random_case(rng, day, ids, today_off):
    """(writes, today, run) of a random task set around `day`."""
    nxt = _o_shift(day, 1)
    budget = [rng.choice([0, 1, 60, 240, 480, 480, 1440, rng.randrange(0, 1441)]) for _ in range(7)]
    if rng.random() < 0.7:          # a tight day, the next one often loose: every form of 5.4
        budget[items.to_date(day).weekday()] = rng.choice([0, 1, 100, 200, 300, 480])
        budget[items.to_date(nxt).weekday()] = rng.choice([0, 100, 480, 1440, 1440])
    writes = [("settings", "budget", budget)]
    chosen = rng.sample(ids, rng.randrange(0, len(ids) + 1))
    for t in chosen:
        r = rng.random()
        if r < 0.6:
            where = day
        elif r < 0.78:
            where = nxt
        elif r < 0.88:
            where = _o_shift(day, -1)
        elif r < 0.94:
            where = _o_same_number(day)
        else:
            where = None
        if where is not None:
            start = rng.choice([None, None, None, 0, 600, 719, 720, 1079, 1080, 1439])
            part = rng.randrange(0, 4) if start is None else items.part_of(start)
            writes.append((t, "place", {"day": where, "part": part, "start": start,
                                        "at": rng.randrange(0, 5000)}))
        length = rng.choice(OFFERS_LENS)
        if length:
            writes.append((t, "len", length))
        if rng.random() < 0.17:
            writes.append((t, "done", rng.randrange(0, 2 ** 40)))
        if rng.random() < 0.12:
            writes.append((t, "deleted", True))
        if rng.random() < 0.88:
            writes.append((t, "title", rng.choice(["a", "Walk", "x y", "é"])))
    if rng.random() < 0.5:          # a day that is only a little over
        load = 0
        for t in chosen:
            mine = [w[2] for w in writes if w[0] == t]
            place = next((w[2] for w in writes if w[0] == t and w[1] == "place"), None)
            length = next((w[2] for w in writes if w[0] == t and w[1] == "len"), 0)
            titled = any(w[0] == t and w[1] == "title" for w in writes)
            gone = any(w[0] == t and w[1] == "deleted" for w in writes)
            if place is not None and place["day"] == day and titled and not gone:
                load += length
        budget[items.to_date(day).weekday()] = min(1440, max(0, load - rng.choice([0, 0, 1, 10, 30, 60, 100])))
    today = _o_shift(day, today_off)
    r = rng.random()
    run = None
    if r > 0.5:
        if r < 0.78 and chosen:
            run = rng.choice(chosen)
        elif r < 0.9:
            run = "t00000000000000ee"
        else:
            run = rng.choice(OFFERS_NOT_TASK)
        writes.append(("r" + EFF_ID, "run", {"task": run, "start": rng.randrange(0, 100)}))
    return writes, today, run


@generator("offers")
def gen_offers(rows):
    rng = random.Random(402)

    def emit(writes, day, today, run):
        if run is not None and not any(w[0] == "r" + EFF_ID for w in writes):
            writes = writes + [("r" + EFF_ID, "run", {"task": run, "start": 5})]
        inst = _o_install(writes, today)
        assert (inst.own_run() or {}).get("task") == run
        tasks, budget = _o_tasks_text(inst), _o_budget_text(inst)
        for d in sorted({day, _o_shift(day, 1)}):
            rows.append(("free", tasks, budget, d, str(inst.free(d))))
        run_text = "n" if run is None else "s:" + hx(run.encode("utf-8")).replace("-", "")
        rows.append(("offers", tasks, budget, day, today, run_text,
                     _o_offers_text(inst.offers(day))))
        return inst

    # Fixed cases first (TEST-11): every form of 5.4, ties, the run, today around the day.
    def task(t, length, day="2026-12-09", part=0, start=None, title="a", done=False,
             deleted=False):
        w = [(t, "len", length)] if length else []
        if day:
            w.append((t, "place", {"day": day, "part": part, "start": start, "at": 1}))
        if title:
            w.append((t, "title", title))
        if done:
            w.append((t, "done", 100))
        if deleted:
            w.append((t, "deleted", True))
        return w

    a1, a2, a3, b0, b1, c0 = OFFERS_IDS[:6]
    day = "2026-12-09"                                    # a Wednesday
    base = [("settings", "budget", [480, 480, 100, 480, 480, 480, 480])]
    ties = base + task(a1, 60) + task(a2, 60) + task(a3, 60) + task(b0, 30) + task(b1, 90)
    for off in (-3, -1, 0, 1, 7):
        emit(ties, day, _o_shift(day, off), None)
    emit(ties, day, day, a2)                              # the run's task
    emit(ties, day, day, "t00000000000000ee")             # a run on a task id with no task
    emit(ties, day, day, a2 + "\u0000")                   # not the task id
    emit(ties, day, day, a2[:16])
    emit(ties, day, day, "")
    # src > 0, = 0 and < 0; dst < 0 and >= 0 with a task on the next day
    for budget_nx in (480, 100, 0):
        for nxt_len in (0, 30, 120):
            w = ([("settings", "budget", [480, 480, 200, budget_nx, 480, 480, 480])] +
                 task(a1, 90) + task(a2, 60) + task(a3, 30) + task(b0, 120) +
                 (task(b1, nxt_len, day="2026-12-10") if nxt_len else []))
            emit(w, day, day, None)
    emit(base + task(a1, 100) + task(a2, 100), day, day, None)           # src exactly 0
    for budget_day in (119, 120, 121):                    # free -1, 0 and 1: only a negative one
        w = ([("settings", "budget", [480, 480, budget_day, 480, 480, 480, 480])] +
             task(a1, 60) + task(a2, 60))
        emit(w, day, day, None)
    emit([("settings", "budget", [480, 480, 119, 480, 480, 480, 480])] + task(a1, 60) +
         task(a2, 60) + task(a3, 60, day=_o_same_number(day)) +
         task(b0, 60, day=_o_shift(day, 28)) + task(b1, 60, day="2027-12-09"), day, day, None)
    emit(base + task(a1, 30, done=True) + task(a2, 400) + task(a3, 100, start=600, part=1), day,
         day, None)                                                      # done, start set
    emit(base + task(a1, 400, title="") + task(a2, 400, deleted=True) + task(a3, 500), day, day,
         None)                                                           # invisible
    emit(base + task(a1, 0) + task(a2, 600), day, day, None)             # len 0
    emit([("settings", "budget", [0] * 7)] + task(a1, 1), day, day, None)
    emit([("settings", "budget", [1440] * 7)] + task(a1, 1440) + task(a2, 1) + task(a3, 1440), day,
         day, None)
    emit([("settings", "budget", [0] * 7)] + task(a1, 1440) * 1 + task(a2, 1440)
         + task(a3, 1440) + task(b0, 1440) + task(b1, 1440) + task(c0, 1440), day, day, None)
    # 9999-12-31 has no next day; 9999-12-30 does; the first day.
    for d in ("9999-12-31", "9999-12-30", "1970-01-01"):
        w = [("settings", "budget", [0] * 7)] + task(a1, 60, day=d) + task(a2, 30, day=d)
        emit(w, d, d, None)
        emit(w, d, _o_shift(d, -1), None)
    # Done and deleted and untitled tasks: load without offers.
    emit([("settings", "budget", [60] * 7)] + task(a1, 100, done=True) + task(a2, 100, deleted=True)
         + task(a3, 100, title=""), day, day, None)
    emit([], day, day, None)
    emit([("settings", "budget", [0] * 7)], day, day, None)
    # Random sets.
    for k in range(700):
        d = rng.choice(OFFERS_DAYS)
        writes, today, run = _o_random_case(rng, d, OFFERS_IDS, rng.choice([-5, -1, 0, 0, 0, 1, 3]))
        emit(writes, d, today, run)
    # A larger set: many ties on one day.
    ids = ["t%016x" % (0xabc000 + i) for i in range(150)]
    for k in range(3):
        d = rng.choice(OFFERS_DAYS[:8])
        writes, today, run = _o_random_case(rng, d, ids, 0)
        emit(writes, d, today, run)
    # 5.1 "can be far below -1440": more than 2^31 minutes, built by the check (N records).
    rows.append(("freebulk", "1500000", "1440", "1440", str(1440 - 1500000 * 1440)))
    rows.append(("freebulk", "1500000", "1440", "0", str(0 - 1500000 * 1440)))
    rows.append(("freebulk", "10", "1440", "480", str(480 - 10 * 1440)))


# ---- ownrun (WO-4.03): 2.4, 1.6 ----------------------------------------------------------

OWNRUN_VALUES = [
    b'null', b'{"task":"t0123456789abcdef","start":0}', b'{"start":5,"task":"t0123456789abcdef"}',
    b'{"task":"t00000000000000a1","start":1700000000000}', b'{"task":"x","start":1}',
    b'{"task":"","start":2}', b'{"task":"a\\u0000b","start":3}', b'{"task":"\\u0000","start":4}',
    b'{"task":"t0123456789abcdef\\u0000","start":6}', b'{"task":"t0123456789abcde","start":7}',
    b'{"task":"\\u00e9 \\ud83d\\ude00","start":8}', b'{"task":"t\\u0030123456789abcdef","start":9}',
    b'{"task":"s0123456789abcdef","start":9007199254740991}',
    b'{"task":"x","start":9007199254740992}', b'{"task":"x","start":-1}',
    b'{"task":"x","start":1.5}', b'{"task":"x","start":1e1}', b'{"task":"x","start":1.0}',
    b'{"task":"x","start":"1"}', b'{"task":"x","start":null}', b'{"task":"x"}', b'{"start":1}',
    b'{"task":1,"start":1}', b'{"task":null,"start":1}', b'{"task":"x","start":1,"extra":1}',
    b'{"task":"x","task":"y","start":1}', b'{}', b'[]', b'0', b'"x"', b'true', b'false',
    b'{"task":"x","start":0}',
]
OWNRUN_OTHER = "r00000000000000ff"


def _ownrun_inst(ops):
    """ops: (item, raw value bytes), each in a line of its own with a newer stamp."""
    inst = Install(EFF_ID, FakeClock(), None)
    lines = []
    for i, (item, value) in enumerate(ops):
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[["%s","run",%s]]}'
             % (i + 1, item.encode(), value))
        line = framed_line(j)
        if not inst.apply_line(line):
            return None, None
        lines.append(line)
    return inst, lines


@generator("ownrun")
def gen_ownrun(rows):
    rng = random.Random(403)
    own = "r" + EFF_ID

    def row(ops):
        inst, lines = _ownrun_inst(ops)
        if inst is None:
            return
        run = inst.own_run()
        want = "null" if run is None else "run:%s:%d" % (hx(run["task"].encode("utf-8")).replace("-", ""),
                                                        run["start"])
        rows.append(("ownrun", ";".join(ln.hex() for ln in lines) or "-", want))

    row([])
    for v in OWNRUN_VALUES:
        row([(own, v)])
        row([(OWNRUN_OTHER, v)])
        row([(own, b'null'), (own, v)])
        row([(OWNRUN_OTHER, v), (own, b'null')])
        row([(own, b'{"task":"t0123456789abcdef","start":11}'), (own, v)])  # not allowed wins: null
    # Other installs' runs beside this one's; the later write of this one wins.
    row([(OWNRUN_OTHER, OWNRUN_VALUES[1]), (own, OWNRUN_VALUES[3])])
    row([(own, OWNRUN_VALUES[3]), (OWNRUN_OTHER, OWNRUN_VALUES[1])])
    row([("r" + EFF_ID[:15] + "e", OWNRUN_VALUES[1])])
    row([("r" + EFF_ID[:15] + "0", OWNRUN_VALUES[1])])
    row([("r" + EFF_ID, b'null'), ("t" + EFF_ID, b'1')])
    for _ in range(120):
        ops = [(rng.choice([own, own, OWNRUN_OTHER]), rng.choice(OWNRUN_VALUES))
               for _ in range(rng.randrange(1, 5))]
        row(ops)
    # A long task string.
    big = b'{"task":"' + b"x" * 5000 + b'","start":12}'
    row([(own, big)])


# ---- undo (WO-4.04): 7.1, 7.2, 7.4, 9.1 --------------------------------------------------

UNDO_FIELDS = ("place", "len", "deleted")


class _UInst(Install):
    """The reference with a trace of what the C side is told: for every operation the line the
    own log gained, the notes of 7.1 (written edits only, one per kept write of a slot field),
    and for Undo what it did."""

    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        self.event = None
        self._edit_seen = None
        self.last_stamp = None
        self.last_kept = []

    def edit(self, now, writes):
        n = len(self.log)
        result = super().edit(now, writes)
        self._edit_seen = (result, bytes(self.log[n:]))
        if result[0] == "written":
            self.last_stamp = result[1]
            self.last_kept = result[2]
        return result

    def _act(self, now, writes, creating=False):
        before = {(i, f): self.value(i, f) for i, f, _ in writes}
        self._edit_seen = None
        outcome = super()._act(now, writes, creating)
        if outcome == "written":
            (_, stamp, kept), line = self._edit_seen
            notes = []
            for item, field, value in kept:
                if items.kind_of(item) == "t" and field in UNDO_FIELDS:
                    notes.append((item, field, ref_line.value_text(before[item, field]),
                                  ref_line.value_text(value), stamp, creating))
            self.event = {"line": line, "notes": notes, "undo": None}
        return outcome

    def undo(self, task, field):
        offered = self.undo_offered(task, field)
        had = (task, field) in self._slots()
        self._edit_seen = None
        super().undo(task, field)
        line = None
        if self._edit_seen is not None and self._edit_seen[0][0] == "written":
            line = self._edit_seen[1]
        removed = had and (task, field) not in self._slots()
        self.event = {"line": line, "notes": [], "undo": (task, field, offered, removed)}


def _u_place_variant(rng, text):
    """The same place spelled differently (0.6: equal), or the text as it is."""
    v = ref_parse(text.encode())
    if not isinstance(v, dict) or rng.random() < 0.4:
        return text
    keys = list(v)
    rng.shuffle(keys)
    day = v["day"]
    if rng.random() < 0.5:
        day_text = '"\\u0032' + day[1:] + '"'
    else:
        day_text = '"' + day + '"'
    parts = []
    for k in keys:
        val = day_text if k == "day" else ref_line.value_text(v[k])
        parts.append('"%s":%s' % (k, val))
    sep = rng.choice([",", ", ", " ,"])
    out = "{" + rng.choice(["", " "]) + sep.join(parts) + rng.choice(["", " "]) + "}"
    assert ref_line.equal(ref_parse(out.encode()), v)
    return out


def _u_slots_text(inst, texts, tasks):
    slots = inst._slots()
    out = []
    for task in sorted(tasks):
        for f in UNDO_FIELDS:
            if (task, f) in slots:
                before, after, stamp = slots[task, f]
                b, a = texts.get((task, f), (None, None))
                if b is None:
                    b, a = ref_line.value_text(before), ref_line.value_text(after)
                out.append(",".join((task, f, hx(b.encode()), hx(a.encode()), str(stamp[0]),
                                     str(stamp[1]), stamp[2])))
    for k in list(texts):
        if k not in slots:
            del texts[k]
    return ";".join(out) or "-"


def _u_offered_text(inst, tasks):
    return ";".join("%s,%s" % (t, f) for t in sorted(tasks) for f in UNDO_FIELDS
                    if inst.undo_offered(t, f)) or "-"


def _u_foreign(rng, inst, tasks, kind):
    """A line another install (or the same stamp) writes to a slot field of a task."""
    t = rng.choice(tasks)
    f = rng.choice(UNDO_FIELDS)
    now = inst.now()
    if kind == "samelc":
        # Another install writes the value the last edit wrote, with its l and c: only d differs.
        kept = [w for w in inst.last_kept if items.kind_of(w[0]) == "t" and w[1] in UNDO_FIELDS]
        if inst.last_stamp is None or not kept:
            return None
        t, f, value = rng.choice(kept)
        l, c, _ = inst.last_stamp
        j = ('{"l":%d,"c":%d,"d":"%s","w":[["%s","%s",%s]]}'
             % (l, c, rng.choice(["fedcba9876543210", "0000000000000001"]), t, f,
                ref_line.value_text(value))).encode()
        line = framed_line(j)
        return {"line": line, "notes": [], "undo": None} if inst.apply_line(line) else None
    if f == "place":
        value = rng.choice([b'null', ('{"day":"%s","part":1,"start":null,"at":9}'
                                      % _o_shift(inst.today(), rng.randrange(-1, 3))).encode()])
    elif f == "len":
        value = rng.choice([b'0', b'15', b'30', b'60', b'1440'])
    else:
        value = rng.choice([b'true', b'false'])
    if kind == "garbage":
        value = rng.choice({"place": [b'5', b'"x"', b'{"day":"x"}', b'{"day":"2026-12-09"}'],
                            "len": [b'1441', b'"x"', b'-1', b'null'],
                            "deleted": [b'1', b'"true"', b'null']}[f])
    big_l, big_c = inst.newest_lc()
    if kind == "same" and inst.last_stamp is not None:
        l, c, d = inst.last_stamp
    elif kind == "later":
        l, c, d = big_l + rng.choice([0, 1, 5]), 0, "fedcba9876543210"
        if l == big_l:
            c = big_c + 1
    else:                                           # garbage, or same stamp not yet there
        l, c, d = big_l + 1, 0, "fedcba9876543210"
    j = ('{"l":%d,"c":%d,"d":"%s","w":[["%s","%s",%s]]}' % (l, c, d, t, f, value.decode())).encode()
    line = framed_line(j)
    if not inst.apply_line(line):
        return None
    return {"line": line, "notes": [], "undo": None}


def _undo_sequence(rows, seed, length, extra=None, day0="2026-12-09"):
    """One random sequence of operations on a _UInst, its rows ('seq' then one 'step' per
    operation); `extra(inst, tasks)` gives columns to append to each step."""
    r = random.Random(seed)
    today = _o_shift(day0, r.randrange(-3, 4))
    clock = _o_clock_for(today)
    inst = _UInstKeep(EFF_ID, clock, FakeRandom(seed))
    tasks, texts = [], {}
    rows.append(("seq", today, "TASKS"))
    head = len(rows) - 1
    steps = []

    def record(event, day=None):
        if event is None:
            event = {"line": None, "notes": [], "undo": None}
        notes = []
        for item, field, b, a, stamp, creating in event["notes"]:
            if field == "place":
                a = _u_place_variant(r, a)
                b = _u_place_variant(r, b)
            notes.append((item, field, b, a, stamp, creating))
        slots_before = dict(inst._slots())
        steps.append((event, notes))
        # The texts the slots will hold: what the notes passed.
        for item, field, b, a, stamp, creating in notes:
            texts[item, field] = (b, a)
        rows.append(("step",
                     event["line"].hex() if event["line"] else "-",
                     ";".join(",".join((i, f, hx(b.encode()), hx(a.encode()), str(s[0]),
                                        str(s[1]), s[2], "1" if cr else "0"))
                              for i, f, b, a, s, cr in notes) or "-",
                     ("%s,%s,%d,%d" % (event["undo"][0], event["undo"][1],
                                       event["undo"][2], event["undo"][3]))
                     if event["undo"] else "-",
                     inst.today(),
                     _u_slots_text(inst, texts, tasks),
                     _u_offered_text(inst, tasks),
                     *(extra(inst, tasks) if extra else ())))

    for step in range(length):
        inst.event = None
        op = r.choices(
            ["create", "put_on_day", "put_on_todo", "set_length", "delete", "undo", "tick",
             "set_start", "foreign", "same", "garbage", "date", "noop", "recreate", "advance",
             "samelc"],
            [8, 9, 4, 8, 4, 12, 2, 3, 5, 4, 3, 3, 3, 2, 3, 5])[0]
        if not tasks and op not in ("create", "date", "advance"):
            op = "create"
        t = r.choice(tasks) if tasks else None
        day_here = _o_shift(inst.today(), r.randrange(-1, 3))
        if op == "create":
            new = inst.create_task(r.choice(["a", "Walk", "x y"]),
                                   r.choice([None, day_here]) if r.random() < 0.7 else None,
                                   r.randrange(0, 4))
            if new is not None and new not in tasks:
                tasks.append(new)
        elif op == "recreate":
            tid = t
            inst.rng.force(bytes.fromhex(tid[1:]))
            inst.create_task("again", day_here, r.randrange(0, 4))
        elif op == "put_on_day":
            inst.put_on_day(t, day_here, r.randrange(0, 4))
        elif op == "put_on_todo":
            inst.put_on_todo(t)
        elif op == "set_length":
            inst.set_length(t, r.choice([0, 15, 30, 60, 60, 1440, 2000, -5]))
        elif op == "delete":
            inst.delete(t)
        elif op == "tick":
            inst.tick(t) if r.random() < 0.6 else inst.untick(t)
        elif op == "set_start":
            inst.set_start(t, r.choice([None, 0, 600, 800, 1100]))
        elif op == "undo":
            inst.undo(t, r.choice(UNDO_FIELDS))
        elif op == "noop":
            inst.set_length(t, inst.value(t, "len"))        # step 1 drops it (7.1: left as is)
        elif op in ("foreign", "same", "garbage", "samelc"):
            kind = {"foreign": "later"}.get(op, op)
            inst.event = _u_foreign(r, inst, tasks, kind)
        elif op == "date":
            clock.jump_to(clock.now_ms + r.choice([-3, -1, 1, 1, 2, 30]) * 86_400_000)
        elif op == "advance":
            clock.advance(r.choice([0, 1, 1000, 60_000]))
        ev = inst.event
        inst.event = None
        record(ev)
    rows[head] = ("seq", today, ",".join(sorted(tasks)) or "-")


@generator("undo")
def gen_undo(rows):
    for k in range(70):
        _undo_sequence(rows, 4000 + k, 16)
    for k in range(40):
        _undo_sequence(rows, 5000 + k, 40)
    _undo_sequence(rows, 6000, 120)


# ---- undo lines (WO-4.06): 7.5, 0.4 ------------------------------------------------------

def _ul_expect(inst, tasks, asks):
    """The lines of 7.5 the reference shows (len of each task, moved of each day in `asks` and
    of the To-do list, deleted), each with the stamp of its slot, as the rows write them."""
    slots = inst._slots()
    out = []

    def entry(kind, key, task, field, text):
        stamp = slots[task, field][2]
        out.append(",".join((kind, key, task, str(stamp[0]), str(stamp[1]), stamp[2],
                             hx(text.encode()))))

    for task in sorted(tasks):
        text = inst.len_undo_line(task)
        if text is not None:
            entry("len", "-", task, "len", text)
    for key, day in [("todo", None)] + [(d, d) for d in asks]:
        line = inst.moved_line(day)
        if line is not None:
            entry("moved", key, line["task"], "place", line["text"])
    line = inst.deleted_line()
    if line is not None:
        entry("deleted", "-", line["task"], "deleted", line["text"])
    return ";".join(out) or "-"


def _ul_extra(inst, tasks):
    today = inst.today()
    days = {_o_shift(today, k) for k in range(-1, 4)}
    for (task, field), (before, after, stamp) in inst._slots().items():
        for v in (before, after):
            if field == "place" and v is not None:
                days.add(v["day"])
    asks = sorted(days)
    return ",".join(asks), _ul_expect(inst, tasks, asks)


def _ul_hand_sequence(rows, kind):
    """A short sequence built by hand, for what the random operations do not reach: a title
    holding U+0000 (D-M4-10; only another install can write one), a `deleted` slot whose before
    is true (7.5: no line), a place slot whose task is not visible, three moves off one day."""
    today = "2026-12-09"
    clock = _o_clock_for(today)
    inst = _UInstKeep(EFF_ID, clock, FakeRandom(77))
    tasks, texts = [], {}
    rows.append(("seq", today, "TASKS"))
    head = len(rows) - 1

    def step(event, notes=None):
        event = event or {"line": None, "notes": [], "undo": None}
        notes = event["notes"] if notes is None else notes
        for item, field, b, a, stamp, creating in notes:
            texts[item, field] = (b, a)
        rows.append(("step", event["line"].hex() if event["line"] else "-",
                     ";".join(",".join((i, f, hx(b.encode()), hx(a.encode()), str(s[0]), str(s[1]),
                                        s[2], "1" if cr else "0"))
                              for i, f, b, a, s, cr in notes) or "-",
                     "-", inst.today(), _u_slots_text(inst, texts, tasks),
                     _u_offered_text(inst, tasks), *_ul_extra(inst, tasks)))

    def run(fn, *args):
        inst.event = None
        fn(*args)
        event, inst.event = inst.event, None
        step(event)

    def foreign(task, field, value):
        clock.advance(1)
        big_l, big_c = inst.newest_lc()
        j = ('{"l":%d,"c":0,"d":"fedcba9876543210","w":[["%s","%s",%s]]}'
             % (big_l + 1, task, field, ref_line.value_text(value))).encode()
        line = framed_line(j)
        assert inst.apply_line(line)
        step({"line": line, "notes": [], "undo": None})

    ids = []
    for title, day in (("A", today), ("Bb", today), ("C c", today), ("D", None)):
        inst.event = None
        t = inst.create_task(title, day, 1)
        tasks.append(t)
        ids.append(t)
        event, inst.event = inst.event, None
        step(event)
    a, b, c, d = ids
    tomorrow, later = _o_shift(today, 1), _o_shift(today, 3)
    if kind == "nul":
        foreign(a, "title", "ab\u0000cd")
        foreign(c, "title", "\u0000x")
        run(inst.put_on_day, a, tomorrow, 2)
        run(inst.put_on_todo, b)
        run(inst.set_length, a, 30)
        run(inst.delete, c)
        run(inst.delete, d)
        foreign(d, "title", "q\u0000")
        run(inst.put_on_day, d, later, 0)
    elif kind == "moves":
        # Three moves off one day, the greatest stamp is not the last one asked for or the
        # greatest id: c, a, b in that order; then b is changed by another install.
        run(inst.put_on_day, c, tomorrow, 0)
        run(inst.put_on_day, a, later, 3)
        run(inst.put_on_todo, b)
        run(inst.put_on_day, d, tomorrow, 1)          # off the To-do list
        foreign(b, "place", {"day": tomorrow, "part": 1, "start": None, "at": 9})
        run(inst.put_on_day, b, later, 2)
        run(inst.put_on_todo, a)
        run(inst.delete, c)                            # an invisible task: no moved line
        run(inst.put_on_day, a, tomorrow, 1)
    else:
        # A `deleted` slot with before true: no line; and with before false.
        run(inst.delete, a)
        clock.advance(1)
        outcome, stamp, kept = inst.edit(inst.now(), [(a, "deleted", False)])
        assert outcome == "written"
        # The note a slot of before true would come from: made by hand, as undo.tsv's
        # reference trace cannot make one (no user action writes `deleted` false).
        inst._slots()[a, "deleted"] = (True, False, stamp)
        step({"line": ref_line.write_line(stamp[0], stamp[1], stamp[2], [(a, "deleted", False)]),
              "notes": [(a, "deleted", "true", "false", stamp, False)], "undo": None})
        run(inst.delete, b)
        run(inst.set_length, c, 0)
        run(inst.set_length, c, 15)
        run(inst.set_length, c, 0)
    rows[head] = ("seq", today, ",".join(sorted(tasks)))


@generator("undoline")
def gen_undoline(rows):
    for k in range(70):
        _undo_sequence(rows, 7000 + k, 16, _ul_extra)
    for k in range(40):
        _undo_sequence(rows, 8000 + k, 40, _ul_extra)
    _undo_sequence(rows, 9000, 120, _ul_extra)
    for kind in ("nul", "moves", "deleted"):
        _ul_hand_sequence(rows, kind)


# ---- Wave 3 of M4 (WO-4.07, WO-4.08, WO-4.09): the screen, the test entry points, the controls --

class _M4Off(_NotesOn):
    """H13c, and from M5 on (docs/PLAN.md D-M5-10) with the timer: nothing is switched off;
    offers, the panel, the undo lines, the notes of 8.4-8.6, the timer and the question are
    on."""


class _UInstKeep(_UInst):
    """_UInst for the vectors of the undo module itself (wp_undo_note, wp_undo_expire and the
    undo lines): slots age only by the date there; the 10 seconds of 7.4 are wp_undo_expire_old,
    called by the core's refresh, which the screen vectors check."""

    def _expire_old_slots(self):
        pass


class _M4Install(_M4Off, _UInst):
    """An install of the reference with the M4 scope and the folder state of App."""

    def __init__(self, *a, **k):
        super().__init__(*a, **k)
        self.unavailable = False
        self.damaged = 0
        self.folder_path = "/private/logs"

    def banner(self):
        return BANNER_TEXT if self.unavailable else None

    def damaged_text(self):
        n = self.damaged
        if n == 0:
            return None
        return "1 damaged line skipped" if n == 1 else "%d damaged lines skipped" % n

    def clock_warning(self):
        return CLOCK_WARNING_TEXT if self.newest_lc()[0] - self.now() > 600000 else None

    def _question(self, run, now):
        # 1.10 as App has it (storage.py): not in "Folder unavailable" mode.
        return not self.unavailable and super()._question(run, now)


class _M4App(_M4Off, App):
    """The reference App under the scope of M4."""


def _s4_card(c):
    out = _s_card(c)
    out["len_undo"] = c["len_undo"]
    out["len_undo_stamp"] = c["len_undo_stamp"]
    out["timer"] = c["timer"]                   # 10.3 (D-M5-10)
    out["timer_display"] = c["timer_display"]   # 10.4
    u = c["typed_undo"]                         # 6.6, 7.5 (docs/PLAN.md D-L-6)
    out["typed_undo"] = None if u is None else {"stamp": u["stamp"], "task": u["item"],
                                                "text": u["text"]}
    return out


def _project4(s):
    """H13c: the screen under the M4 projection: the M3 projection plus day.line, day.moved,
    todo.moved, deleted, panel and the len_undo parts of a card (texts cut at U+0000 by _canon,
    D-M4-10)."""
    out = {"view": s["view"], "banner": s["banner"], "can_edit": s["can_edit"],
           "next_change": s["next_change"], "day": None, "todo": None, "settings": None,
           "task": None, "deleted": s["deleted"], "panel": s["panel"],
           "panel_day": s["panel_day"], "next_days": None, "note": s["note"],
           "question": s["question"]}

    def day(d):
        return {"day": d["day"], "weekday": d["weekday"], "date": d["date"],
                "line": d["line"], "moved": d["moved"], "next": d["next"],
                "parts": [{"heading": p["heading"], "create": p["create"],
                           "cards": [_s4_card(c) for c in p["cards"]]}
                          for p in d["parts"]]}
    g = s["glance"]                             # 10.8, 10.10: in every view
    out["glance"] = {
        "days": [{"day": d["day"], "weekday": d["weekday"], "date": d["date"], "line": d["line"],
                  "cards": [dict(c, card=_s4_card(c["card"])) for c in d["cards"]]}
                 for d in g["days"]],
        "running": None if g["running"] is None else _s4_card(g["running"]),
        "run_start": g["run_start"], "next": g["next"]}
    if s["day"] is not None:
        out["day"] = day(s["day"])
        out["next_days"] = [day(d) for d in s["next_days"]]
    if s["todo"] is not None:
        t = s["todo"]
        out["todo"] = {"moved": t["moved"],
                       "groups": [{"heading": g["heading"], "create": g["create"],
                                   "cards": [_s4_card(c) for c in g["cards"]]}
                                  for g in t["groups"]]}
    if s["settings"] is not None:
        out["settings"] = s["settings"]
    if s["task"] is not None:
        t = s["task"]
        out["task"] = {"card": _s4_card(t["card"]), "title": t["title"], "length": t["length"],
                       "start": t["start"], "has_start_control": t["has_start_control"],
                       "has_repeat_control": t["has_repeat_control"], "repeat": t["repeat"],
                       "steps": t["steps"], "create_step": t["create_step"],
                       "typed": t["typed"]}           # 6.6
    return out


M4_TITLES = ["a", "Walk", "x y", "é", "Plan the trip", "Q\"uo\\te", "cut\u0000here", "\u0000z", "Call"]
M4_LENS = [0, 15, 30, 30, 45, 60, 60, 90, 120, 240, 480, 1440]
M4_FOLDERS = ["/private/logs", "/new/folder", "/home/é/Waypoint \"x\""]


def _m4_state_writes(rng, today, ids, run_own=True, over=0.7):
    """Writes of a snapshot around `today`: tasks on days from the one before to two after (and
    some on the To-do list), lengths, titles, done, deleted; a budget that makes a day over."""
    days = [_o_shift(today, k) for k in (-1, 0, 0, 0, 1, 1, 2)]
    budget = [rng.choice([0, 30, 60, 100, 240, 480, 480, 1440]) for _ in range(7)]
    writes = []
    for t in ids:
        if rng.random() < 0.06:
            continue
        writes.append((t, "title", "" if rng.random() < 0.05 else rng.choice(M4_TITLES)))
        length = rng.choice(M4_LENS)
        if length:
            writes.append((t, "len", length))
        if rng.random() < 0.88:
            start = rng.choice([None, None, None, 0, 600, 719, 720, 1080])
            part = rng.randrange(0, 4) if start is None else items.part_of(start)
            writes.append((t, "place", {"day": rng.choice(days), "part": part, "start": start,
                                        "at": rng.randrange(0, 5000)}))
        if rng.random() < 0.12:
            writes.append((t, "done", rng.randrange(1, 2 ** 40)))
        if rng.random() < 0.07:
            writes.append((t, "deleted", True))
    if run_own and rng.random() < 0.3:
        writes.append(("r" + EFF_ID, "run", {"task": rng.choice(ids), "start": rng.randrange(0, 100)}))
    if rng.random() < over:
        # a day made over: the budget of today's weekday below its load by a little or a lot
        load = 0
        for t in ids:
            mine = {f: v for i, f, v in writes if i == t}
            place = mine.get("place")
            if (place is not None and place["day"] == today and mine.get("title", "") != ""
                    and not mine.get("deleted")):
                load += mine.get("len", 0)
        budget[items.to_date(today).weekday()] = min(1440, max(0, load - rng.choice([0, 0, 1, 10, 30, 90, 200])))
    writes.insert(0, ("settings", "budget", budget))
    return writes


def _m4_lines(writes, lines=None):
    """`writes` as lines, each its own line with a newer l (after those of `lines`)."""
    import json as pyjson
    lines = [] if lines is None else lines
    out = []
    for i, (item, field, value) in enumerate(writes):
        text = value if isinstance(value, bytes) else ref_line.value_text(value).encode("utf-8")
        j = (b'{"l":%d,"c":1,"d":"0123456789abcdef","w":[[%s,%s,%s]]}'
             % (len(lines) + i + 1, pyjson.dumps(item).encode(), pyjson.dumps(field).encode(),
                text))
        out.append(framed_line(j))
    return out


def _m4_install(rng, seed, today, ids, over=0.7):
    inst = _M4Install(EFF_ID, _o_clock_for(today), FakeRandom(seed))
    lines = []
    for ln in _m4_lines(_m4_state_writes(rng, today, ids, over=over)):
        assert inst.apply_line(ln)
        lines.append(ln)
    return inst, lines


def _m4_ops(rng, inst, tasks, lines, clock, count, after=None):
    """`count` random operations (the mix of the undo sequences, with Move): the lines they make
    (own edits, other installs') are appended to `lines`."""
    for _ in range(count):
        inst.event = None
        op = rng.choices(
            ["create", "put_on_day", "put_on_todo", "set_length", "delete", "undo", "tick",
             "set_start", "foreign", "garbage", "date", "move", "move", "recreate", "samelc"],
            [6, 9, 4, 9, 4, 8, 2, 2, 4, 2, 2, 12, 6, 1, 3])[0]
        if not tasks and op not in ("create", "date"):
            op = "create"
        t = rng.choice(tasks) if tasks else None
        day_here = _o_shift(inst.today(), rng.randrange(-1, 3))
        if op == "create":
            new = inst.create_task(rng.choice(["a", "Walk", "x y"]),
                                   rng.choice([None, day_here]) if rng.random() < 0.8 else None,
                                   rng.randrange(0, 4))
            if new is not None and new not in tasks:
                tasks.append(new)
        elif op == "recreate":
            inst.rng.force(bytes.fromhex(t[1:]))
            inst.create_task("again", day_here, rng.randrange(0, 4))
        elif op == "put_on_day":
            inst.put_on_day(t, day_here, rng.randrange(0, 4))
        elif op == "put_on_todo":
            inst.put_on_todo(t)
        elif op == "set_length":
            inst.set_length(t, rng.choice([0, 15, 30, 60, 60, 120, 480, 1440, 2000, -5]))
        elif op == "delete":
            inst.delete(t)
        elif op == "tick":
            inst.tick(t) if rng.random() < 0.6 else inst.untick(t)
        elif op == "set_start":
            inst.set_start(t, rng.choice([None, 0, 600, 800, 1100]))
        elif op == "undo":
            inst.undo(t, rng.choice(UNDO_FIELDS))
        elif op == "move":
            inst.move(t, rng.choice([inst.today(), inst.today(), _o_shift(inst.today(), 1), day_here]))
        elif op in ("foreign", "garbage", "samelc"):
            inst.event = _u_foreign(rng, inst, tasks, {"foreign": "later"}.get(op, op))
        elif op == "date":
            clock.jump_to(clock.now_ms + rng.choice([-3, -1, 1, 1, 2, 30]) * 86_400_000)
        ev, inst.event = inst.event, None
        if ev and ev["line"]:
            lines.append(ev["line"])
        if after:
            after()


def _s4_slots_text(inst):
    out = []
    for (task, field), (before, after, stamp) in sorted(inst._slots().items()):
        out.append(",".join((task, field, hx(ref_line.value_text(before).encode()),
                             hx(ref_line.value_text(after).encode()), str(stamp[0]),
                             str(stamp[1]), stamp[2], "0")))
    return ";".join(out) or "-"


S4_SEEN = {"flags": set()}


def _s4_note(shown):
    """What a shown screen covers (the self-test of gen_screen)."""
    flags = S4_SEEN["flags"]
    d, t = shown["day"], shown["todo"]
    if d is not None:
        line = d["line"]
        text = line["text"]
        form = "free" if text.endswith(" free") else "exact" if text == "Fits exactly" else "over"
        flags.add(("line", form, line["colour"], line["tappable"]))
        if d["moved"]:
            flags.add("moved day")
    if t is not None and t["moved"]:
        flags.add("moved todo")
    if shown["deleted"]:
        flags.add(("deleted", shown["view"]))
    cards = []
    for part in (d["parts"] if d else []):
        cards += part["cards"]
    for group in (t["groups"] if t else []):
        cards += group["cards"]
    if shown["task"]:
        cards.append(shown["task"]["card"])
        if shown["task"]["card"]["len_undo"]:
            flags.add("len undo in the task view")
    if any(c["len_undo"] for c in cards):
        flags.add("len undo")
    for o in shown["panel"] or []:
        flags.add(("offer", o["primary"], len(o["lines"]), o["lines"][0]["colour"]))


def _s4_row(rows, inst, lines, unavailable, ferr, damaged, folder):
    """One row of screen.tsv for the M4 projection: the state as the C check sets it up (the
    cache of `lines`, the slots, today), the state of 0.7 and 10.7 after the refresh."""
    inst.unavailable = unavailable
    inst.damaged = damaged
    inst.folder_path = folder
    inst.ui.folder_error = CANNOT_USE_FOLDER if ferr else None
    inst.refresh()
    ui = inst.ui
    shown = _project4(inst.screen())
    _s4_note(shown)
    rows.append(("screen4", ";".join(ln.hex() for ln in lines) or "-",
                 _s4_ui_text(ui), "-",
                 "1" if unavailable else "0", "1" if ferr else "0", str(damaged),
                 str(inst.clock.now_ms), hx(folder.encode("utf-8")), inst.today(),
                 _s4_slots_text(inst), _canon(shown)))


def _s4_ui_text(ui):
    """UI of a screen4 row: "view,day,task,panel[,days[,unfolded]]", the panel "0", "1" (of the
    first day) or its day; the number of days only when it is not 1 or cards are unfolded; the
    unfolded cards (10.7) as task ids joined by "+", only when there are any (screen_test.c
    set_ui)."""
    panel = "0" if ui.panel is None else "1" if ui.panel == ui.day else ui.panel
    text = "%s,%s,%s,%s" % (ui.view, ui.day, ui.task or "-", panel)
    if ui.unfolded:
        return text + ",%d,%s" % (ui.days, "+".join(sorted(ui.unfolded)))
    return text if ui.days == 1 else text + ",%d" % ui.days


def _s4_pick_ui(rng, inst, tasks):
    ui = inst.ui
    ui.view = rng.choice(["day"] * 5 + ["todo"] * 2 + ["settings"])
    base = [inst.today(), inst.today(), _o_shift(inst.today(), 1), _o_shift(inst.today(), -1),
            _o_shift(inst.today(), 2)]
    for t in tasks:
        place = inst.value(t, "place")
        if place is not None and rng.random() < 0.3:
            base.append(place["day"])
    ui.day = rng.choice(base)
    ui.task = rng.choice(tasks) if tasks and rng.random() < 0.25 else None
    ui.panel = ui.day if (ui.view == "day" and rng.random() < 0.6) else None


def _s4_rows(rows):
    """The M4 rows of screen.tsv: random sequences (reference states after M4 operations), then
    fixed states."""
    S4_SEEN["flags"] = set()
    todays = ["2026-12-09", "2027-01-15", "2026-12-09", "1970-01-01", "9999-12-30", "9999-12-31",
              "2028-02-29", "2027-01-15"]
    for number in range(150):
        rng = random.Random(7000 + number)
        today = todays[number % len(todays)]
        ids = ["t%016x" % n for n in (1, 2, 3, 4, 5, 6, 0xa1, 0xa2)][:rng.randrange(3, 9)]
        inst, lines = _m4_install(rng, number, today, ids)
        tasks = list(ids)
        for stage in range(rng.randrange(2, 5)):
            _m4_ops(rng, inst, tasks, lines, inst.clock, rng.randrange(1, 9))
            for _ in range(rng.randrange(1, 3)):
                _s4_pick_ui(rng, inst, tasks)
                _s4_row(rows, inst, lines, rng.random() < 0.08, rng.random() < 0.15,
                        rng.choice([0, 0, 0, 1, 17]), rng.choice(M4_FOLDERS))
    # Fixed states (TEST-11: after the random phase).
    day = "2026-12-09"                                    # a Wednesday
    a1, a2, a3, b0, b1 = ["t%016x" % n for n in (0xa1, 0xa2, 0xa3, 0xb0, 0xb1)]

    def task(t, length, d=day, part=0, start=None, title="a", done=False, deleted=False):
        w = [(t, "len", length)] if length else []
        if d:
            w.append((t, "place", {"day": d, "part": part, "start": start, "at": 1}))
        if title:
            w.append((t, "title", title))
        if done:
            w.append((t, "done", 100))
        if deleted:
            w.append((t, "deleted", True))
        return w

    def fixed(writes, ui_day=day, view="day", panel=False, today=day, ops=None, task_open=None,
              unavailable=False, days=1):
        inst = _M4Install(EFF_ID, _o_clock_for(today), FakeRandom(5))
        lines = []
        for ln in _m4_lines(writes):
            assert inst.apply_line(ln)
            lines.append(ln)
        if ops:
            ops(inst, lines)
        inst.ui.view, inst.ui.day, inst.ui.task = view, ui_day, task_open
        inst.ui.panel = (ui_day if panel is True else panel) or None
        inst.ui.days = days
        _s4_row(rows, inst, lines, unavailable, False, 0, M4_FOLDERS[0])
        return inst

    def log_ops(*calls):
        def run(inst, lines):
            for fn, *args in calls:
                inst.event = None
                getattr(inst, fn)(*args)
                ev, inst.event = inst.event, None
                if ev and ev["line"]:
                    lines.append(ev["line"])
        return run

    # 5.2: free > 0, = 0, < 0; the day line in the past and tomorrow; the first and last day.
    for budget_wed, today in ((480, day), (160, day), (159, day), (100, day), (0, day),
                              (100, _o_shift(day, 1)), (100, _o_shift(day, -3))):
        w = [("settings", "budget", [480, 480, budget_wed, 480, 480, 480, 480])] + \
            task(a1, 60) + task(a2, 100)
        fixed(w, today=today)
        fixed(w, today=today, panel=True)
    for d, today in (("9999-12-31", "9999-12-31"), ("9999-12-30", "9999-12-30"),
                     ("1970-01-01", "1970-01-01"), ("2028-02-29", "2028-02-28")):
        w = [("settings", "budget", [0] * 7)] + task(a1, 60, d=d) + task(a2, 30, d=d)
        fixed(w, ui_day=d, today=today, panel=True)
    # 5.4, 5.5: blue and outlined, src > 0, = 0, < 0, a second line, ties.
    for budget_nx in (480, 100, 0):
        for nxt_len in (0, 30, 120):
            w = ([("settings", "budget", [480, 480, 200, budget_nx, 480, 480, 480])] +
                 task(a1, 90) + task(a2, 60) + task(a3, 30) + task(b0, 120) +
                 (task(b1, nxt_len, d="2026-12-10") if nxt_len else []))
            fixed(w, panel=True)
    # 5.5: a blue offer is listed before a longer one that is not (the order is not by length).
    order = [("settings", "budget", [480, 480, 130, 100, 480, 480, 480])] + task(a1, 120) + \
        task(a2, 80)
    fixed(order, panel=True)
    ties = [("settings", "budget", [480, 480, 100, 480, 480, 480, 480])] + task(a1, 60) + \
        task(a2, 60) + task(a3, 60) + task(b0, 30) + task(b1, 90)
    fixed(ties, panel=True)
    fixed(ties, panel=True, ops=log_ops(("put_on_day", a3, "2026-12-10", 0)))
    fixed(ties, panel=True, unavailable=True)
    fixed(ties, view="todo", panel=True)                  # the panel is closed by the refresh
    fixed(ties, view="settings", panel=True)
    fixed(ties, panel=True, task_open=a1)
    # 7.5 in every view: len on a card, in the task view too; moved at the top of a day and of
    # the To-do list; deleted at the bottom of every view, Settings included.
    base = [("settings", "budget", [480] * 7)] + task(a1, 30) + task(a2, 30, d=None) + task(a3, 45)
    ops = log_ops(("set_length", a1, 60), ("put_on_todo", a3), ("put_on_day", a2, day, 1),
                  ("delete", b0), ("set_length", a3, 0))
    for view in ("day", "todo", "settings"):
        fixed(base + task(b0, 20), view=view, ops=ops)
        fixed(base + task(b0, 20), view=view, ops=ops, task_open=a1)
        fixed(base + task(b0, 20), view=view, ops=ops, ui_day=_o_shift(day, 1))
    fixed(base, view="day", ops=log_ops(("put_on_day", a1, _o_shift(day, 2), 0),
                                        ("put_on_day", a3, _o_shift(day, 2), 0)))
    # Design views (docs/PLAN.md D-V-1 to D-V-4): three days, the To-do list beside them, the
    # moved line of each day, the panel of a day other than the first; up to 9999-12-31.
    for ui_day in (_o_shift(day, -1), day, "9999-12-30", "9999-12-31"):
        fixed(base + task(b0, 20), ops=ops, ui_day=ui_day, today=min(day, ui_day), days=3)
    fixed(ties, ui_day=_o_shift(day, -1), panel=day, days=3)
    fixed(ties, ui_day=_o_shift(day, -2), panel=day, days=3)
    fixed(ties, ui_day=_o_shift(day, -2), panel=day, days=3, task_open=a1)
    fixed(ties, ui_day=_o_shift(day, -3), panel=day, days=3)   # not shown: the refresh closes it
    fixed(base, view="day", ops=log_ops(("put_on_day", a1, _o_shift(day, 2), 0),
                                        ("put_on_todo", a3)), days=3)
    fixed(base, view="todo", days=3, ops=ops)
    flags = S4_SEEN["flags"]
    for want in [("line", "free", "plain", False), ("line", "exact", "plain", False), ("line", "over", "amber", False),
                 ("line", "over", "amber", True), ("offer", True, 1, "plain"),
                 ("offer", False, 2, "amber"), ("offer", False, 1, "amber"),
                 ("offer", False, 2, "plain"), ("offer", False, 2, "amber"), "moved day", "moved todo", "len undo",
                 "len undo in the task view", ("deleted", "day"), ("deleted", "todo"),
                 ("deleted", "settings")]:
        assert want in flags, ("screen4 corpus lacks", want)


def _s5_rows(rows):
    """Steps on cards (10.7, docs/PLAN.md D-S-2): screen4 rows with unfolded cards, in the Day
    view (one and three days, the To-do list beside them), the To-do view, Settings, with a task
    view open, a task with no visible step, steps not visible, and "Folder unavailable"."""
    day = "2026-12-09"
    a1, a2, a3, b0 = ["t%016x" % n for n in (0xa1, 0xa2, 0xa3, 0xb0)]
    steps = ["s%016x" % n for n in range(0xc0, 0xc8)]

    def task(t, title, d=day, part=1):
        w = [(t, "title", title)]
        if d:
            w.append((t, "place", {"day": d, "part": part, "start": None, "at": 1}))
        return w

    def step(s, t, title, pos, done=False, deleted=False):
        w = [(s, "task", t), (s, "title", title), (s, "pos", pos)]
        if done:
            w.append((s, "done", True))
        if deleted:
            w.append((s, "deleted", True))
        return w

    writes = [("settings", "budget", [480] * 7)] + task(a1, "Frames") + task(a2, "Run", part=2) \
        + task(a3, "Plan", d=None) + task(b0, "Later", d=_o_shift(day, 2), part=0) \
        + step(steps[0], a1, "outline", 3) + step(steps[1], a1, "draft", 1, done=True) \
        + step(steps[2], a1, "gone", 2, deleted=True) + step(steps[3], a1, "tie", 1) \
        + step(steps[4], a3, "on the list", 1) + step(steps[5], a3, "", 2) \
        + step(steps[6], a2, "only hidden", 1, deleted=True) \
        + step(steps[7], b0, "later\u0000cut", 0, done=True) \
        + [("s%016x" % 0xcf, "task", "t%016x" % 0xee), ("s%016x" % 0xcf, "title", "no task")]
    lines = _m4_lines(writes)

    def fixed(unfolded, view="day", task_open=None, days=1, unavailable=False, ui_day=day):
        inst = _M4Install(EFF_ID, _o_clock_for(day), FakeRandom(5))
        for ln in lines:
            assert inst.apply_line(ln)
        inst.ui.view, inst.ui.day, inst.ui.task, inst.ui.days = view, ui_day, task_open, days
        inst.ui.unfolded = set(unfolded)
        _s4_row(rows, inst, list(lines), unavailable, False, 0, M4_FOLDERS[0])

    every = (a1, a2, a3, b0)
    for unfolded in ((), (a1,), (a3,), (a1, a3), every, (a2,), ("t%016x" % 0xee,)):
        fixed(unfolded)
        fixed(unfolded, days=3)
        fixed(unfolded, view="todo")
    fixed(every, view="settings")
    fixed(every, task_open=a1)
    fixed(every, task_open=a3, days=3)
    fixed(every, unavailable=True, days=3)
    fixed(every, ui_day=_o_shift(day, 1), days=3)


def _s6_rows(rows):
    """Step icons (2.2, 10.6, 10.7, docs/PLAN.md D-I-1, D-I-3): screen4 rows whose steps have
    icons, allowed, not allowed (shown as `task`) or none, on unfolded cards and in the task
    view, with a task icon that differs from its steps'."""
    day = "2026-12-09"
    a1, a2 = "t%016x" % 0xa1, "t%016x" % 0xa2
    steps = ["s%016x" % n for n in range(0xe0, 0xe8)]
    icons = ["home", "health", None, "bogus", "Task", 7, "people", "task"]
    writes = [("settings", "budget", [480] * 7), (a1, "title", "Morning routine"),
              (a1, "icon", "run"),
              (a1, "place", {"day": day, "part": 1, "start": None, "at": 1}),
              (a2, "title", "List"), (a2, "icon", "mail")]
    for k, (s, icon) in enumerate(zip(steps, icons)):
        writes += [(s, "task", a1 if k < 6 else a2), (s, "title", "step %d" % k), (s, "pos", k)]
        if icon is not None:
            writes.append((s, "icon", icon))
    writes.append((steps[1], "done", True))
    lines = _m4_lines(writes)

    def fixed(unfolded, view="day", task_open=None, days=1, unavailable=False):
        inst = _M4Install(EFF_ID, _o_clock_for(day), FakeRandom(5))
        for ln in lines:
            assert inst.apply_line(ln)
        inst.ui.view, inst.ui.day, inst.ui.task, inst.ui.days = view, day, task_open, days
        inst.ui.unfolded = set(unfolded)
        _s4_row(rows, inst, list(lines), unavailable, False, 0, M4_FOLDERS[0])

    for unfolded in ((), (a1,), (a2,), (a1, a2)):
        fixed(unfolded)
        fixed(unfolded, view="todo")
        fixed(unfolded, task_open=a1)
        fixed(unfolded, task_open=a2, days=3)
    fixed((a1, a2), unavailable=True, task_open=a1)


# ---- api_ui4 (WO-4.09): the controls of M4 and the panel in the refresh ---------------------

M4_IDS = ["t%016x" % n for n in (1, 2, 3, 4, 5, 6)]


class _Api4Seq(_UiSeq):
    """A sequence of controls, read passes and screens on the reference's App of M4 scope."""

    APP = _M4App

    def view_text(self):
        """VIEW,DAY,PANEL, then ",TASK:N" while a note (8.5) is open."""
        text = "%s,%s,%d" % (self.ui.view, self.ui.day, 1 if self.ui.panel else 0)
        return text + (",%s:%d" % self.ui.note if self.ui.note else "")

    def press(self, name, args, tokens, now, force):
        """`tokens` are given by the callers for the look of the call only: the row's are made
        from `args` (an Undo stamp "l:c:d")."""
        self.begin(now, force)
        self.app.press(name, *args)
        self.rows.append(("press", name, ",".join(_a4_tok(a) for a in args) or "-", str(now),
                          hx(force), *self.outputs(), self.view_text()))

    def screen(self, now):
        self.begin(now)
        shown = _project4(self.app.screen())
        _s4_note(shown)
        self.rows.append(("screen", str(now), *self.outputs(), _canon(shown)))
        for line in ((shown["day"] or {}).get("moved"), (shown["todo"] or {}).get("moved"),
                     shown["deleted"]):
            if line:
                self.stamps.append((line["task"], line["stamp"]))
        for card in _cards_of(shown):
            if card["len_undo"]:
                self.stamps.append((card["task"], card["len_undo_stamp"]))

    def time(self, now):
        self.begin(now)
        self.app.refresh()
        self.rows.append(("time", str(now), *self.outputs()))


def _cards_of(shown):
    cards = []
    for part in (shown["day"] or {}).get("parts", []):
        cards += part["cards"]
    for group in (shown["todo"] or {}).get("groups", []):
        cards += group["cards"]
    if shown["task"]:
        cards.append(shown["task"]["card"])
    return cards


def _a4_tok(x):
    return ("%d:%d:%s" % tuple(x)) if isinstance(x, (tuple, list)) else _a_tok(x)


def _a4_press_args(rng, q, name):
    """Arguments of one of the M4 presses, chosen from the state: what is offered, what Undo is
    on offer, and now and then what is not."""
    app, ui = q.app, q.app.ui
    offered = [o["task"] for o in app.day_offers(app.ui.day)]
    slots = app._slots()
    ids = M4_IDS + [W3_MISSING_TASK]
    if name == "move_to_next_day":
        task = rng.choice(offered) if offered and rng.random() < 0.85 else rng.choice(ids)
        return [task]
    if name == "undo":
        keys = sorted(slots)
        if keys and rng.random() < 0.8:
            task, field = rng.choice(keys)
            r = rng.random()
            if r < 0.7:
                stamp = tuple(slots[task, field][2])
            elif r < 0.85 and q.stamps:
                stamp = tuple(rng.choice(q.stamps)[1])      # an older screen's stamp
            else:
                stamp = rng.choice(A_STAMPS)
            return [task, field, stamp]
        return [rng.choice(ids), rng.choice(views.UNDO_FIELDS[:3]), rng.choice(A_STAMPS)]
    if name == "put_on_day":
        return [rng.choice(ids), rng.choice([ui.day, ui.day, _o_shift(app.today(), 1),
                                              _o_shift(app.today(), 2), app.today()]),
                rng.choice(A_PARTS)]
    if name in ("open_task", "close_task", "put_on_todo", "tick", "untick", "delete_task",
                "start_timer", "stop_timer"):
        pool = app.view_tasks() + ids if app.view_tasks() else ids
        run = app.own_run()
        if run is not None and name != "start_timer" and rng.random() < 0.6:
            return [run["task"]]        # the timer rule of section 3; Stop on the running card
        return [rng.choice(pool)]
    if name == "set_start":
        return [rng.choice(ids), rng.choice(A_STARTS)]
    if name == "show_view":
        return [rng.choice(views.VIEWS)]
    return []


A4_PRESSES = (["open_panel"] * 10 + ["close_panel"] * 2 + ["move_to_next_day"] * 16 +
              ["undo"] * 12 + ["show_view"] * 3 + ["show_previous_day", "show_next_day",
                                                   "show_today"] * 2 + ["put_on_day"] * 6 +
              ["put_on_todo"] * 3 + ["open_task"] * 3 + ["close_task"] * 2 + ["tick"] * 2 +
              ["untick"] * 2 + ["delete_task"] * 2 + ["set_start"] * 2 +
              ["start_timer"] * 9 + ["stop_timer"] * 4 + ["still_working", "stop_now",
                                                          "save_minutes_spent"])
A4_QUESTION = ["still_working", "still_working", "stop_now", "save_minutes_spent"]
A4_MINUTES = [1, 1, 29, 31, 45, 119, 120, 121, 500]


def _a4_new(rows, number, rng, now, today, own_run=False, over=0.8, day=None):
    ids = list(M4_IDS)
    writes = _m4_state_writes(rng, today, ids, run_own=False, over=over)
    lines = _m4_lines(writes)
    own_pre = None
    if own_run:
        own_pre = ref_line.write_line(1, 0, W3_INSTALL, [("r" + W3_INSTALL, "run",
                                      {"task": rng.choice(ids), "start": 7})])
    q = _Api4Seq(rows, number, lines, own_pre, "day", day or today, None)
    q.stamps = []
    return q


def _a4_one(rows, number, rng):
    now0 = W3_NOW
    today = _o_shift(items.to_day(datetime.date(2027, 1, 15)), rng.choice([-1, 0, 0, 0, 0, 1]))
    day = rng.choice([today, today, today, _o_shift(today, 1), _o_shift(today, -1)])
    q = _a4_new(rows, number, rng, now0, today, own_run=rng.random() < 0.25, day=day)
    app, ui = q.app, q.ui
    clock_ms = now0
    for _ in range(rng.randrange(10, 30)):
        kind = rng.choices(["press", "chg", "ent", "pass", "deliver", "time", "screen", "date",
                            "fault", "minutes"], [58, 9, 5, 4, 5, 2, 12, 3, 2, 7])[0]
        now = clock_ms
        if kind == "date":
            clock_ms += rng.choice([1, 1, 2, -1]) * 86_400_000
            q.time(clock_ms)
        elif kind == "minutes":
            # 6.5: the question comes with time alone; now and then the clock goes back.
            clock_ms += 60000 * rng.choice(A4_MINUTES) * (-1 if rng.random() < 0.06 else 1) + \
                rng.choice([0, 1, 59999])
            if rng.random() < 0.5:
                q.time(clock_ms)
        elif kind == "press":
            name = rng.choice(A4_PRESSES)
            offers = app.day_offers(app.ui.day)
            r = rng.random()
            if app.question() and r < 0.5:
                name = rng.choice(A4_QUESTION)
            elif offers and not ui.panel and r < 0.45:
                name = "open_panel"
            elif ui.panel and r < 0.6:
                name = "move_to_next_day"
            elif app._slots() and r < 0.3:
                name = "undo"
            args = _a4_press_args(rng, q, name)
            q.press(name, args, [_a4_tok(a) for a in args], now, rng.randbytes(8))
        elif kind in ("chg", "ent"):
            asked = app.question() and rng.random() < 0.7
            if ui.task is None and not asked:
                continue
            field = ("minutes_spent", None) if asked else ("length", None)
            if kind == "ent":
                q.ent(field, now, rng.randbytes(8))
            else:
                q.chg(field, rng.choice(["15", "30", "60", "480", "0", "1440", "7"] +
                                        (["", "x", "99999"] if asked else [])), None, now,
                      rng.randbytes(8))
        elif kind == "pass":
            q.pass_(now)
        elif kind == "deliver":
            q.k += 1
            edits = [lambda: (rng.choice(M4_IDS), "len", rng.choice([0, 15, 600])),
                     lambda: (rng.choice(M4_IDS), "place",
                              {"day": _o_shift(app.today(), rng.randrange(-1, 3)), "part": 1,
                               "start": None, "at": 9}),
                     lambda: ("settings", "budget", [rng.choice([0, 480, 1440]) for _ in range(7)]),
                     lambda: (rng.choice(M4_IDS), "done", 9),
                     lambda: (rng.choice(M4_IDS), "done", clock_ms - 90000),
                     lambda: (rng.choice(M4_IDS), "deleted", True),
                     # 6.3 rule 3: another install's timer.
                     lambda: ("r" + W3_OTHER, "run",
                              {"task": rng.choice(M4_IDS),
                               "start": clock_ms - 60000 * rng.choice([0, 1, 50])}),
                     lambda: ("r" + W3_OTHER, "run",
                              {"task": rng.choice(M4_IDS),
                               "start": clock_ms - 60000 * rng.choice([0, 1, 50])})]
            q.deliver(ref_line.write_line(clock_ms + 10 * q.k, 0, W3_OTHER,
                                          [rng.choice(edits)()]))
        elif kind == "time":
            q.time(now)
        elif kind == "screen":
            q.screen(now)
        else:
            q.fault(rng.choice(["unavail", "ferr", "cachefail", "failappend", "failflush"]),
                    rng.choice([0, 0, 1, 2]))
    q.screen(clock_ms)
    q.end()


def _a4_scripts(rows, number):
    """Scripted sequences for what the random ones may not reach (TEST-11: last), each checked
    on the reference as it is made."""
    today = "2027-01-15"                                  # a Friday: W3_NOW
    tomorrow = _o_shift(today, 1)
    a1, a2, a3, b1 = M4_IDS[:4]
    fri = items.to_date(today).weekday()
    over = ([("settings", "budget", [480, 480, 480, 480, 100 if fri == 4 else 480, 480, 480]),
             (a1, "title", "One"), (a1, "len", 60), (a2, "title", "Two"), (a2, "len", 60),
             (a3, "title", "Three"), (a3, "len", 30), (b1, "title", "Next"), (b1, "len", 30)] +
            [(t, "place", {"day": today, "part": p, "start": None, "at": 1})
             for t, p in ((a1, 0), (a2, 1), (a3, 2), (b1, 0))])
    lines = _m4_lines(over)

    def seq(view="day", day=today):
        nonlocal number
        number += 1
        q = _Api4Seq(rows, number, lines, None, view, day, None)
        q.stamps = []
        return q

    t0 = W3_NOW
    # 5.3, 5.6: Move to the end of the last offer closes the panel; the panel is recomputed.
    q = seq()
    q.screen(t0)
    q.press("open_panel", [], [], t0, b"\x01" * 8)
    assert q.ui.panel
    q.screen(t0)
    first = q.app.day_offers(q.app.ui.day)[0]["task"]
    q.press("move_to_next_day", [first], [first], t0 + 1, b"\x02" * 8)
    q.screen(t0 + 1)
    while q.ui.panel:
        offered = q.app.day_offers(q.app.ui.day)[0]["task"]
        q.press("move_to_next_day", [offered], [offered], t0 + 2, b"\x03" * 8)
        q.screen(t0 + 2)
    q.press("move_to_next_day", [first], [first], t0 + 3, b"\x04" * 8)   # no panel: nothing
    q.screen(t0 + 3)
    q.end()
    # Undo of each field on offer, with the stamp shown; again (the slot is empty); stale stamp.
    q = seq()
    q.press("open_task", [a1], [a1], t0, b"\x01" * 8)
    q.chg(("length", None), "45", None, t0 + 1, b"\x02" * 8)
    q.ent(("length", None), t0 + 1, b"\x02" * 8)
    q.screen(t0 + 2)
    stamp1 = tuple(q.app._slots()[a1, "len"][2])
    q.press("undo", [a1, "len", (1, 2, "0123456789abcdef")], [_a4_tok((1, 2, "0123456789abcdef"))],
            t0 + 3, b"\x03" * 8)                                     # stale: nothing
    assert q.app._slots()[a1, "len"][2] == stamp1
    q.chg(("length", None), "50", None, t0 + 4, b"\x04" * 8)
    q.ent(("length", None), t0 + 4, b"\x04" * 8)
    q.press("undo", [a1, "len", stamp1], [_a4_tok(stamp1)], t0 + 5, b"\x05" * 8)   # an old stamp
    q.screen(t0 + 5)
    newer = tuple(q.app._slots()[a1, "len"][2])
    q.press("undo", [a1, "len", newer], [_a4_tok(newer)], t0 + 6, b"\x06" * 8)
    assert (a1, "len") not in q.app._slots()
    q.press("undo", [a1, "len", newer], [_a4_tok(newer)], t0 + 7, b"\x07" * 8)     # emptied
    q.screen(t0 + 7)
    q.end()
    # place: undo from the day's top line; the line is not shown in another view or another day.
    q = seq()
    q.press("put_on_day", [a2, tomorrow, 1], [a2, tomorrow, "1"], t0, b"\x01" * 8)
    stamp = tuple(q.app._slots()[a2, "place"][2])
    q.press("show_view", ["todo"], ["todo"], t0 + 1, b"\x02" * 8)
    q.press("undo", [a2, "place", stamp], [_a4_tok(stamp)], t0 + 2, b"\x03" * 8)   # not shown here
    assert (a2, "place") in q.app._slots()
    q.press("show_view", ["settings"], ["settings"], t0 + 3, b"\x04" * 8)
    q.press("undo", [a2, "place", stamp], [_a4_tok(stamp)], t0 + 4, b"\x05" * 8)
    q.press("show_view", ["day"], ["day"], t0 + 5, b"\x06" * 8)
    q.press("show_next_day", [], [], t0 + 6, b"\x07" * 8)
    q.press("undo", [a2, "place", stamp], [_a4_tok(stamp)], t0 + 7, b"\x08" * 8)   # another day
    q.press("show_today", [], [], t0 + 8, b"\x09" * 8)
    q.screen(t0 + 8)
    q.press("undo", [a2, "place", stamp], [_a4_tok(stamp)], t0 + 9, b"\x0a" * 8)   # on offer
    assert (a2, "place") not in q.app._slots()
    q.screen(t0 + 9)
    q.end()
    # deleted: its line at the bottom of every view; undone from Settings.
    q = seq("settings")
    q.press("show_view", ["day"], ["day"], t0, b"\x01" * 8)
    q.press("delete_task", [a3], [a3], t0 + 1, b"\x02" * 8)          # not in a task view: nothing
    q.press("open_task", [a3], [a3], t0 + 2, b"\x03" * 8)
    q.press("delete_task", [a3], [a3], t0 + 3, b"\x04" * 8)
    stamp = tuple(q.app._slots()[a3, "deleted"][2])
    q.press("show_view", ["settings"], ["settings"], t0 + 4, b"\x05" * 8)
    q.screen(t0 + 4)
    q.press("undo", [a3, "deleted", stamp], [_a4_tok(stamp)], t0 + 5, b"\x07" * 8)
    assert (a3, "deleted") not in q.app._slots()
    q.screen(t0 + 5)
    q.end()
    # 0.1: the Folder unavailable mode: open_panel works (not an editing control); Move and Undo
    # do not.
    q = seq()
    q.fault("unavail")
    q.pass_(t0)
    q.press("open_panel", [], [], t0 + 1, b"\x01" * 8)
    assert q.ui.panel
    first = q.app.day_offers(q.app.ui.day)[0]["task"]
    q.press("move_to_next_day", [first], [first], t0 + 2, b"\x02" * 8)
    assert q.ui.panel and q.app.value(first, "place")["day"] == today
    q.screen(t0 + 3)
    q.fault("unavail")
    q.pass_(t0 + 4)
    q.press("move_to_next_day", [first], [first], t0 + 5, b"\x03" * 8)
    q.screen(t0 + 6)
    q.end()
    # open_panel on a day without offers does nothing; with the task view open it closes it.
    q = seq("day", tomorrow)
    q.press("open_panel", [], [], t0, b"\x01" * 8)
    assert not q.ui.panel
    q.press("show_today", [], [], t0 + 1, b"\x02" * 8)
    q.press("open_task", [a1], [a1], t0 + 2, b"\x03" * 8)
    q.press("open_panel", [], [], t0 + 3, b"\x04" * 8)
    assert q.ui.panel and q.ui.task is None
    q.press("open_panel", [], [], t0 + 4, b"\x05" * 8)               # open already
    q.screen(t0 + 4)
    q.end()
    # 5.3: an edit of another install read in a pass ends the last offers: the panel closes in
    # the refresh of the pass (and of the next control).
    for how in ("len", "budget", "place", "done", "deleted"):
        q = seq()
        q.press("open_panel", [], [], t0, b"\x01" * 8)
        assert q.ui.panel
        fix = {"budget": [("settings", "budget", [1440] * 7)],
               "len": [(t, "len", 0) for t in (a1, a2, a3, b1)],
               "place": [(t, "place", {"day": tomorrow, "part": 0, "start": None, "at": 9})
                         for t in (a1, a2, a3, b1)],
               "done": [(t, "done", 9) for t in (a1, a2, a3, b1)],
               "deleted": [(t, "deleted", True) for t in (a1, a2, a3, b1)]}[how]
        q.k += 1
        q.deliver(ref_line.write_line(t0 + 100 * q.k, 0, W3_OTHER, fix))
        q.pass_(t0 + 2)
        assert not q.ui.panel, how
        q.screen(t0 + 3)
        q.end()
    # 9.1: after midnight the day is in the past: the panel closes, the slots are gone, nothing
    # is written, the view stays.
    for view_day in (today, tomorrow):
        q = seq("day", view_day)
        q.press("put_on_day", [a1, tomorrow, 1], [a1, tomorrow, "1"], t0, b"\x01" * 8)
        q.press("open_panel", [], [], t0 + 1, b"\x02" * 8)
        opened = q.ui.panel
        q.screen(t0 + 2)
        q.time(t0 + 86_400_000)
        assert not q.ui.panel or view_day == tomorrow
        q.screen(t0 + 86_400_000)
        q.press("open_panel", [], [], t0 + 86_400_001, b"\x03" * 8)
        q.screen(t0 + 86_400_002)
        q.end()
    # The panel and Move across midnight: the pressed Move names a day now in the past.
    q = seq()
    q.press("open_panel", [], [], t0, b"\x01" * 8)
    first = q.app.day_offers(q.app.ui.day)[0]["task"]
    q.press("move_to_next_day", [first], [first], t0 + 86_400_000, b"\x02" * 8)
    assert not q.ui.panel
    q.screen(t0 + 86_400_001)
    q.end()
    # A task of this install's run is not offered; the offers go on with the others.
    number += 1
    q = _Api4Seq(rows, number, lines, ref_line.write_line(1, 0, W3_INSTALL, [
        ("r" + W3_INSTALL, "run", {"task": a1, "start": 7})]), "day", today, None)
    q.stamps = []
    q.press("open_panel", [], [], t0, b"\x01" * 8)
    assert a1 not in [o["task"] for o in q.app.day_offers(q.app.ui.day)]
    q.press("move_to_next_day", [a1], [a1], t0 + 1, b"\x02" * 8)
    assert q.app.value(a1, "place")["day"] == today
    q.screen(t0 + 2)
    q.end()
    # Design views (docs/PLAN.md D-V-1 to D-V-4): three days from yesterday, today second.  Its
    # day total opens its panel (0.1: the day named); Move goes to the day after it; the moved
    # line is at the top of the day left; a create input of the second day creates on it; the
    # number of days closes the panel and is a control of the Day view only.
    yesterday = _o_shift(today, -1)
    q = seq("day", yesterday)
    q.press("open_panel", [today], [today], t0, b"\x01" * 8)       # one day shown: nothing
    assert not q.ui.panel
    q.press("set_day_count", [3], ["3"], t0 + 1, b"\x02" * 8)
    q.screen(t0 + 1)
    q.press("open_panel", [yesterday], [yesterday], t0 + 2, b"\x03" * 8)   # no offer: nothing
    q.press("open_panel", [today], [today], t0 + 3, b"\x04" * 8)
    assert q.ui.panel == today
    q.screen(t0 + 3)
    first = q.app.day_offers(today)[0]["task"]
    q.press("move_to_next_day", [first], [first], t0 + 4, b"\x05" * 8)
    assert q.app.value(first, "place")["day"] == tomorrow
    q.screen(t0 + 4)
    stamp = tuple(q.app._slots()[first, "place"][2])
    q.chg(("create_task", 6), "Made on Friday", None, t0 + 5, b"\x06" * 8)
    q.ent(("create_task", 6), t0 + 5, b"\x06" * 8)
    q.chg(("create_task", "todo2"), "On the list", None, t0 + 6, b"\x07" * 8)
    q.ent(("create_task", "todo2"), t0 + 6, b"\x07" * 8)
    q.screen(t0 + 6)
    q.press("undo", [first, "place", stamp], [_a4_tok(stamp)], t0 + 7, b"\x08" * 8)
    assert q.app.value(first, "place")["day"] == today
    q.press("open_panel", [today], [today], t0 + 8, b"\x09" * 8)
    q.press("open_task", [a2], [a2], t0 + 9, b"\x0a" * 8)
    q.press("set_day_count", [3], ["3"], t0 + 10, b"\x0b" * 8)     # the number set: nothing
    assert q.ui.task == a2
    q.press("set_day_count", [1], ["1"], t0 + 11, b"\x0c" * 8)
    assert q.ui.task is None and q.ui.days == 1
    q.press("show_view", ["todo"], ["todo"], t0 + 12, b"\x0d" * 8)
    q.press("set_day_count", [3], ["3"], t0 + 13, b"\x0e" * 8)     # not in the To-do view
    assert q.ui.days == 1
    q.screen(t0 + 13)
    q.end()
    _a4_timer_scripts(seq, t0, (a1, a2, a3, b1))
    return number


def _a4_timer_scripts(seq, t0, tasks):
    """M5 (docs/PLAN.md D-M5-10): the timer through the API, each step checked on the reference.
    The lengths are a1 60, a2 60, a3 30, b1 30, so T of 6.5 is 120, 120, 60, 60."""
    a1, a2, a3, b1 = tasks
    mi = 60000

    def f(n):
        return bytes([n]) * 8

    spent = ("minutes_spent", None)
    # 6.1, 6.2, 10.3, 10.4: start, the display, start again, switch, Stop, "took".
    q = seq()
    app = q.app
    q.press("start_timer", [a1], [a1], t0, f(1))
    assert app.own_run() == {"task": a1, "start": t0}
    q.screen(t0)
    q.screen(t0 + 61000)
    q.press("start_timer", [a1], [a1], t0 + 2 * mi, f(2))             # running: nothing
    q.press("start_timer", [a3], [a3], t0 + 5 * mi, f(3))             # the switch, one edit
    assert app.own_run() == {"task": a3, "start": t0 + 5 * mi}
    assert app.measured_minutes(a1) == 5
    q.screen(t0 + 5 * mi)
    q.press("stop_timer", [a1], [a1], t0 + 6 * mi, f(4))              # not the running card
    q.press("stop_timer", [a3], [a3], t0 + 12 * mi + 59999, f(5))
    assert app.own_run() is None and app.measured_minutes(a3) == 7
    q.screen(t0 + 13 * mi)
    q.press("stop_timer", [a3], [a3], t0 + 13 * mi, f(6))             # none running
    q.press("tick", [a1], [a1], t0 + 14 * mi, f(7))                   # 10.5 "took 5 min"
    q.press("start_timer", [a1], [a1], t0 + 14 * mi, f(8))            # done: no control
    assert app.own_run() is None
    q.screen(t0 + 14 * mi)
    # 6.1: the clock went back; the new timer starts at E.
    q.press("start_timer", [a2], [a2], t0 + mi, f(9))
    assert app.own_run() == {"task": a2, "start": t0 + 12 * mi + 59999}
    q.screen(t0 + mi)
    q.press("stop_timer", [a2], [a2], t0 + 2 * mi, f(10))             # e = start: no segment
    assert app.own_run() is None and app.measured_minutes(a2) == 0
    q.screen(t0 + 2 * mi)
    q.end()
    # Section 3: the timer rule of a tick and of a delete, in the same edit.
    q = seq()
    app = q.app
    q.press("start_timer", [b1], [b1], t0, f(1))
    q.press("tick", [b1], [b1], t0 + 3 * mi, f(2))
    assert app.own_run() is None and app.measured_minutes(b1) == 3
    q.screen(t0 + 3 * mi)
    q.press("start_timer", [a2], [a2], t0 + 4 * mi, f(3))
    q.press("tick", [a1], [a1], t0 + 5 * mi, f(4))                    # another task: it runs on
    assert app.own_run() is not None
    q.press("open_task", [a2], [a2], t0 + 5 * mi, f(5))
    q.screen(t0 + 5 * mi)                                             # the running card's view
    q.press("delete_task", [a2], [a2], t0 + 6 * mi, f(5))
    assert app.own_run() is None and app.measured_minutes(a2) == 2
    q.screen(t0 + 6 * mi)
    q.end()
    # 6.5: the question with time alone, and its three controls.
    q = seq()
    app = q.app
    q.press("still_working", [], [], t0, f(1))                        # no timer: nothing
    q.press("start_timer", [a3], [a3], t0, f(2))
    q.screen(t0 + 59 * mi + 59999)
    assert not app.question() and app.next_change() == t0 + 60 * mi
    q.press("stop_now", [], [], t0 + 59 * mi + 59999, f(3))           # not shown: nothing
    q.press("save_minutes_spent", [], [], t0 + 59 * mi + 59999, f(3))
    assert app.own_run() is not None
    q.time(t0 + 60 * mi)
    q.screen(t0 + 60 * mi)
    assert app.question()
    q.press("still_working", [], [], t0 + 61 * mi, f(4))              # asks again at 61 + 60
    assert not app.question() and app.own_run() is not None
    q.screen(t0 + 120 * mi)
    assert app.next_change() == t0 + 121 * mi
    q.screen(t0 + 121 * mi)
    assert app.question()
    q.chg(spent, "200", None, t0 + 121 * mi, f(5))                    # more than elapsed
    q.press("save_minutes_spent", [], [], t0 + 121 * mi, f(5))
    assert app.own_run() is not None
    q.screen(t0 + 121 * mi)
    q.chg(spent, "x", None, t0 + 121 * mi, f(6))
    q.ent(spent, t0 + 121 * mi, f(6))
    assert app.own_run() is not None
    q.chg(spent, "20", None, t0 + 122 * mi, f(7))
    q.screen(t0 + 122 * mi)
    q.press("save_minutes_spent", [], [], t0 + 122 * mi, f(8))
    assert app.own_run() is None and app.measured_minutes(a3) == 20
    q.screen(t0 + 122 * mi)
    # "Stop now"; the snooze of the timer before does not count for this one.
    q.press("start_timer", [a1], [a1], t0 + 130 * mi, f(9))
    q.screen(t0 + 250 * mi)
    assert app.question()
    q.press("stop_now", [], [], t0 + 251 * mi, f(10))
    assert app.own_run() is None and app.measured_minutes(a1) == 121
    q.screen(t0 + 251 * mi)
    # 0.7: Enter in the field does nothing; Save with 0 minutes leaves no segment.
    q.press("start_timer", [a2], [a2], t0 + 260 * mi, f(11))
    q.screen(t0 + 400 * mi)
    q.chg(spent, "0", None, t0 + 400 * mi, f(12))
    q.ent(spent, t0 + 400 * mi, f(12))
    assert app.own_run() is not None
    q.press("save_minutes_spent", [], [], t0 + 400 * mi, f(13))
    assert app.own_run() is None and app.measured_minutes(a2) == 0
    q.screen(t0 + 400 * mi)
    q.end()
    # 6.3: after a read pass, the three rules in turn.
    q = seq()
    app = q.app

    def other(l, write):
        q.k += 1
        q.deliver(ref_line.write_line(l, q.k, W3_OTHER, [write]))

    q.press("start_timer", [a1], [a1], t0, f(1))
    other(t0 + 3 * mi, (a1, "done", t0 + 2 * mi))                     # rule 1: x = done
    q.pass_(t0 + 5 * mi)
    assert app.own_run() is None and app.measured_minutes(a1) == 2
    q.screen(t0 + 5 * mi)
    q.press("start_timer", [a2], [a2], t0 + 6 * mi, f(2))
    other(t0 + 8 * mi, ("r" + W3_OTHER, "run", {"task": a3, "start": t0 + 7 * mi}))
    q.pass_(t0 + 9 * mi)                                              # rule 3: x = its start
    assert app.own_run() is None and app.measured_minutes(a2) == 1
    q.screen(t0 + 9 * mi)
    q.press("start_timer", [a3], [a3], t0 + 10 * mi, f(3))            # newer than the other's
    other(t0 + 9 * mi, ("r" + W3_OTHER, "run", {"task": a2, "start": t0 + 9 * mi}))
    q.pass_(t0 + 11 * mi)                                             # an older stamp: runs on
    assert app.own_run() is not None
    other(t0 + 12 * mi, (a3, "deleted", True))                        # rule 2: x = now
    q.pass_(t0 + 14 * mi)
    assert app.own_run() is None and app.measured_minutes(a3) == 4
    q.screen(t0 + 14 * mi)
    q.end()


def _a4_note_writes(budget, today):
    """Three done tasks like "Report" with segments of 30, 31 and 29 minutes (ticked in this
    order), and on `today` with this budget: a1 "Report" (1 h), a2 "report" (2 h), a3 "Other"
    (20 min, a guess); b1 "REPORT" (1 h 30) on the To-do list."""
    a1, a2, a3, b1 = M4_IDS[:4]
    fri = items.to_date(today).weekday()
    w = [("settings", "budget", [budget if d == fri else 480 for d in range(7)])]
    start = W3_NOW - 10 * 3_600_000
    for n, minutes in enumerate((30, 31, 29)):
        s, g = "t%016x" % (0xc1 + n), "g%016x" % (0xd1 + n)
        end = start + minutes * 60_000
        w += [(s, "title", "Report"), (s, "done", end),
              (g, "seg", {"task": s, "by": "00000000000000bb", "start": start, "end": end})]
        start = end + 60_000
    for t, title, length, day in ((a1, "Report", 60, today), (a2, "report", 120, today),
                                  (a3, "Other", 20, today), (b1, "REPORT", 90, None)):
        w += [(t, "title", title), (t, "len", length)]
        if day is not None:
            w.append((t, "place", {"day": day, "part": 1, "start": None, "at": 1}))
    return w


def _a4_note_scripts(rows, number):
    """8.4-8.6 on the real controls (TEST-11: after the other scripts): the card notes, opening
    a note on a card and in the task view, its lines on a day (free, exact, over) and on the
    To-do list, "Use N" and "Keep" and what does nothing."""
    today = "2027-01-15"                                  # a Friday: W3_NOW
    a1, a2, a3, b1 = M4_IDS[:4]
    t0 = W3_NOW
    for budget in (480, 170, 100):                        # a1: r = budget - 170: free, exact, over
        number += 1
        q = _Api4Seq(rows, number, _m4_lines(_a4_note_writes(budget, today)), None, "day",
                     today, None)
        q.stamps = []
        q.screen(t0)
        assert q.app.card_note(a1)["tappable"] and not q.app.card_note(a3)["tappable"]
        q.press("open_note", [a3, False], [a3, "0"], t0 + 1, b"\x01" * 8)   # a guess: nothing
        q.press("open_note", [a1, False], [a1, "0"], t0 + 2, b"\x02" * 8)
        assert q.ui.note == (a1, 30)
        q.screen(t0 + 2)
        q.press("use_usual", [a1, 45], [a1, "45"], t0 + 3, b"\x03" * 8)    # another N: nothing
        q.press("use_usual", [a1, 30], [a1, "30"], t0 + 4, b"\x04" * 8)
        assert q.ui.note is None and q.app.value(a1, "len") == 30
        q.screen(t0 + 4)
        q.press("open_task", [a2], [a2], t0 + 5, b"\x05" * 8)
        q.press("open_note", [a2, True], [a2, "1"], t0 + 6, b"\x06" * 8)
        assert q.ui.note == (a2, 30) and q.ui.task == a2
        q.screen(t0 + 6)
        q.press("keep_length", [a2], [a2], t0 + 7, b"\x07" * 8)
        assert q.ui.note is None and q.app.value(a2, "kept") == 30
        q.screen(t0 + 7)
        q.press("open_note", [b1, False], [b1, "0"], t0 + 8, b"\x08" * 8)
        assert q.ui.note == (b1, 30) and q.ui.task is None
        q.screen(t0 + 8)
        q.press("close_note", [b1], [b1], t0 + 9, b"\x09" * 8)
        q.press("keep_length", [b1], [b1], t0 + 10, b"\x0a" * 8)          # closed: nothing
        q.press("open_note", [b1, False], [b1, "0"], t0 + 11, b"\x0b" * 8)
        q.chg(("length", None), "1", None, t0 + 12, b"\x0c" * 8)
        q.press("open_task", [b1], [b1], t0 + 13, b"\x0d" * 8)
        q.chg(("length", None), "35", None, t0 + 14, b"\x0e" * 8)
        q.ent(("length", None), t0 + 14, b"\x0e" * 8)                    # near U: the note goes
        q.screen(t0 + 14)
        q.end()
    return number


@generator("api_ui4")
def gen_api_ui4(rows):
    S4_SEEN["flags"] = set()
    for number in range(165):
        _a4_one(rows, number, random.Random(4000 + number))
    assert _a4_note_scripts(rows, _a4_scripts(rows, 1000)) < 2000
    _a5_scripts(rows, 2000)     # steps on cards (docs/PLAN.md D-S-5): after them (TEST-11)
    _a6_scripts(rows, 2100)     # step icons (docs/PLAN.md "Step icons")
    _a7_scripts(rows, 2200)     # glance, next task, usual length (edge batch)
    _a8_scripts(rows, 2300)     # time entered after the fact, later starts (edge batch 2)
    _a9_scripts(rows, 2400)     # devices in Settings, the device's name (docs/PLAN.md D-D)
    _a10_scripts(rows, 2500)    # repeating tasks (docs/PLAN.md D-R-14): last (TEST-11)


def _a9_scripts(rows, number):
    """The device's name (1.15: cleaned, written when it differs, no user action, not in "Folder
    unavailable" mode), the other devices in Settings with their names (2.5a, 1.6) and last
    change counted from the start of today, and the conflict copies of the last pass that listed
    the folder; docs/PLAN.md "Devices in Settings (sync health)"."""
    today = "2027-01-15"
    a1, a2 = M4_IDS[:2]
    t0 = W3_NOW                                            # 08:00 on today
    start = t0 - 8 * 3_600_000                             # the start of today
    day = 86_400_000
    q = _Api4Seq(rows, number + 1, _m4_lines([(a1, "title", "Walk"), (a2, "title", "Read")]),
                 None, "settings", today, None)
    q.stamps = []
    k = [0]

    def at():
        return t0 + k[0]

    def name(text):
        k[0] += 1
        force = bytes([k[0]]) * 8
        q.begin(at(), force)
        q.app.press("set_device_name", text)
        q.rows.append(("press", "set_device_name", hx(_c_bytes(text)), str(at()), hx(force),
                       *q.outputs(), q.view_text()))

    def remote(by, l, writes, c=0):
        q.deliver(ref_line.write_line(l, c, by, writes))

    q.screen(t0)                                           # this device by its id; one other
    for text in (" Office\tPC\u3000", "Office PC", "", "   ", "e" * 230, "lone\ud800 name",
                 "\U0001f600 phone"):
        name(text)
        q.screen(at())
    # Other devices: names allowed or not, last changes around the start of today.
    others = ["%016x" % (n << 56) for n in (0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6)]
    remote(others[0], start - 1, [("d" + others[0], "name", "Laptop")])
    remote(others[1], start, [(a1, "prio", 1)])
    remote(others[2], start - day, [("d" + others[2], "name", " padded ")])
    remote(others[3], start - day - 1, [("d" + others[3], "name", 5)])
    remote(others[4], start + 3 * day, [(a2, "prio", 2)])               # in the future
    remote(others[5], start - 40 * day, [("d" + others[5], "name", "f" * 201)])
    remote(others[5], start - 2 * day, [(a2, "len", 30)], c=3)
    remote(others[0], start - 1, [("d" + others[1], "name", "Tablet")], c=1)
    q.pass_(at())
    q.screen(at())
    q.screen(at() + day)                                   # the next day: yesterday, 2 days ago
    q.time(at() + day)
    q.screen(at() + day)
    # Conflict copies and files that are no log.
    q.put(W3_INSTALL + ".sync-conflict-20270115-1.log", b"")
    q.put(W3_OTHER + ".from-5-0.log", b"")
    q.put("notes.txt", b"x")
    q.put("x.log", b"")
    q.put(W3_OTHER.upper() + ".log", b"")
    q.screen(at())                                         # no pass yet: none
    q.pass_(at())
    q.screen(at())                                         # 2 conflict copies
    q.fault("unavail")
    q.pass_(at())                                          # cannot list: the count stays
    q.screen(at())
    name("Unavailable PC")                                 # 1.10: nothing is written
    q.screen(at())
    q.fault("unavail")
    q.thirty(at())
    q.screen(at())
    # No user action: a dirty field stays dirty, "Cannot use this folder" stays.
    q.press("show_view", ["todo"], ["todo"], at() + 1, b"\x40" * 8)
    q.press("open_task", [a1], [a1], at() + 1, b"\x41" * 8)
    q.chg(("title", None), "Walk far", None, at() + 2, b"\x42" * 8)
    q.fault("ferr")
    name("Desk")
    q.screen(at() + 3)
    # 1.12 step 5 fails: the mode (1.10).
    q.fault("failappend")
    name("Desk two")
    q.screen(at() + 4)
    q.end()


def _a8_scripts(rows, number):
    """Time entered after the fact (6.6: "how long?", the field, its Save, 0.1, 0.7, 1.10), its
    Undo (7.1, 7.3, 7.5), two samples (8.3, 8.6) and the next task by the clock (10.10);
    docs/PLAN.md "Learning beyond the timer (edge batch 2)"."""
    today, yesterday = "2027-01-15", "2027-01-14"
    a1, a2, a3, a4, a5, a6 = M4_IDS[:6]
    g4, g5, g6 = "g%016x" % 0xe4, "g%016x" % 0xe5, "g%016x" % 0xe6
    t0 = W3_NOW                                            # 08:00 on today
    mi = 60_000

    def place(day, part, start=None):
        return {"day": day, "part": part, "start": start, "at": 1}

    def seg(task, start, end, by=W3_OTHER, **extra):
        return dict({"task": task, "by": by, "start": start, "end": end}, **extra)
    writes = [(a1, "title", "Walk"), (a1, "place", place(today, 1, 420)), (a1, "len", 30),
              (a1, "done", t0 - 10 * mi),                  # untimed today
              (a2, "title", "Walk"), (a2, "place", place(yesterday, 1)), (a2, "done", t0 - 1440 * mi),
              (a3, "title", "Read"), (a3, "place", place(today, 2, 900)), (a3, "len", 45),
              (a4, "title", "Walk"), (a4, "place", place(today, 1, 300)), (a4, "done", t0 - 60 * mi),
              (g4, "seg", seg(a4, t0 - 100 * mi, t0 - 60 * mi)),           # timed: no "how long?"
              (a5, "title", "Walk"), (a5, "done", t0 - 5 * 1440 * mi),
              (g5, "seg", seg(a5, t0 - 5 * 1440 * mi - 20 * mi, t0 - 5 * 1440 * mi, typed=True)),
              (a6, "title", "Late"), (a6, "place", place(today, 1, 600))]
    q = _Api4Seq(rows, number + 1, _m4_lines(writes), None, "day", today, None)
    q.stamps = []
    k = [0]

    def press(name, *args):
        k[0] += 1
        q.press(name, list(args), list(args), t0 + k[0], bytes([k[0]]) * 8)

    q.screen(t0)                                           # "how long?" on a1 only; next a6
    assert q.app.untimed_today(a1) and not q.app.untimed_today(a4)
    assert not q.app.untimed_today(a2) and not q.app.untimed_today(a5)
    done1 = t0 - 10 * mi
    press("save_typed_minutes", a1, done1)                 # no task view: nothing
    press("open_task", a1)
    q.screen(t0 + k[0])
    q.ent(("typed_minutes", None), t0 + k[0], b"\x20" * 8)   # Enter: nothing (6.6)
    q.chg(("typed_minutes", None), "25", None, t0 + k[0], b"\x21" * 8)
    q.ent(("typed_minutes", None), t0 + k[0], b"\x22" * 8)
    press("save_typed_minutes", a1, done1 - 1)             # another done: nothing (0.1)
    press("save_typed_minutes", a4, done1)                 # not the open task: nothing
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("save_typed_minutes", a1, done1)                 # 1.10: nothing
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.thirty(t0 + k[0])                                    # 1.10: the attempt that ends it
    assert not q.app.unavailable
    q.chg(("typed_minutes", None), "25", None, t0 + k[0], b"\x27" * 8)
    press("save_typed_minutes", a1, done1)                 # the segment of 25 min
    assert not q.app.untimed_today(a1)
    q.screen(t0 + k[0])
    line = q.app.typed_undo_line(a1)
    item = line["item"]
    stamp = tuple(q.app._slots()[item, "seg"][2])
    press("undo", g4, "seg", stamp)                        # another segment: no slot of it
    press("undo", item, "seg", (1, 2, "0123456789abcdef"))   # stale: nothing
    press("close_task", a1)
    q.screen(t0 + k[0])                                    # "Saved 25 min · Undo" on the card
    press("undo", item, "seg", stamp)                      # the seg null: untimed again
    assert q.app.untimed_today(a1)
    press("undo", item, "seg", stamp)                      # emptied: nothing
    q.screen(t0 + k[0])
    # Clipping (6.6): more minutes than since the start of time; 1440; out of range.
    press("open_task", a1)
    q.chg(("typed_minutes", None), "0", None, t0 + k[0], b"\x23" * 8)
    press("save_typed_minutes", a1, done1)                 # 0: not allowed, nothing
    q.chg(("typed_minutes", None), "1441", None, t0 + k[0], b"\x24" * 8)
    press("save_typed_minutes", a1, done1)
    q.chg(("typed_minutes", None), "1440", None, t0 + k[0], b"\x25" * 8)
    press("save_typed_minutes", a1, done1)
    q.screen(t0 + k[0])                                    # gone: the task is timed
    # 0.7: the field is dropped when it stops being shown (untick).
    press("untick", a1)
    press("tick", a1)
    q.screen(t0 + k[0])
    q.chg(("typed_minutes", None), "7", None, t0 + k[0], b"\x26" * 8)
    press("untick", a1)
    q.screen(t0 + k[0])
    # 10.10: the next task by the clock: a6 (10:00) and a3 (15:00) later; at 10:00, a6.
    press("close_task", a1)
    q.screen(t0 + 2 * 60 * mi)
    q.screen(t0 + 2 * 60 * mi - 1)
    q.screen(t0 + 7 * 60 * mi + 30 * mi)
    q.end()

    # 8.3, 8.6: two samples give a "usually" (the greater) and "Last two times".
    writes = [(a1, "title", "Walk"), (a1, "done", t0 - 2 * 1440 * mi),
              (g4, "seg", seg(a1, t0 - 2 * 1440 * mi - 20 * mi, t0 - 2 * 1440 * mi)),
              (a2, "title", "walk"), (a2, "done", t0 - 1440 * mi),
              (g5, "seg", seg(a2, t0 - 1440 * mi - 50 * mi, t0 - 1440 * mi, typed=True)),
              (a3, "title", "Walk"), (a3, "len", 20), (a3, "place", place(today, 1))]
    q = _Api4Seq(rows, number + 2, _m4_lines(writes), None, "day", today, None)
    q.stamps = []
    k[0] = 0
    q.screen(t0)
    assert q.app.usually(a3) == 50
    press("open_note", a3, False)
    q.screen(t0 + k[0])
    q.chg(("create_task", 1), "WALK", None, t0 + k[0], b"\x31" * 8)
    q.ent(("create_task", 1), t0 + k[0], b"\x32" * 8)   # 3.2: len = U of two samples
    q.screen(t0 + k[0])
    q.end()


def _a7_scripts(rows, number):
    """The glance and the next task (10.8, 10.10, 0.1, 1.10), the usual length of a new task
    (3.2, 7.1) and the note of a task with no length (8.4, 8.5); docs/PLAN.md "Glance, next
    task, usual length (edge batch)"."""
    today, tomorrow, far = "2027-01-15", "2027-01-16", "2027-01-18"
    a1, a2, a3, a4, a5 = M4_IDS[:5]
    s1, s2, s3, s4 = ["s%016x" % n for n in (0xf1, 0xf2, 0xf3, 0xf4)]

    def place(day, part, start=None):
        return {"day": day, "part": part, "start": start, "at": 1}
    writes = [(a1, "title", "Frames"), (a1, "place", place(today, 1)), (a1, "len", 30),
              (a2, "title", "Run"), (a2, "place", place(tomorrow, 2)),
              (a3, "title", "Far"), (a3, "place", place(far, 1)),
              (a4, "title", "Listed"),
              (a5, "title", "Early"), (a5, "place", place(today, 0, 480)), (a5, "done", 5)]
    for st, t, title in ((s1, a1, "outline"), (s2, a1, "draft"), (s3, a2, "shoes"),
                         (s4, a3, "far step")):
        writes += [(st, "task", t), (st, "title", title)]
    q = _Api4Seq(rows, number + 1, _m4_lines(writes), None, "settings", today, None)
    q.stamps = []
    t0 = W3_NOW
    k = [0]

    def press(name, *args):
        k[0] += 1
        q.press(name, list(args), list(args), t0 + k[0], bytes([k[0]]) * 8)

    q.screen(t0)
    press("tick", a2)                       # on the glance, in Settings
    press("tick", a2)                       # an un-tick control now: nothing
    press("untick", a2)
    press("tick", a3)                       # not on the glance
    press("tick_step", s3)                  # a step of a folded card of the glance
    press("untick_step", s3)
    press("tick_step", s4)                  # not on the glance
    press("delete_task", a2)                # no other control of a card
    press("put_on_todo", a2)
    press("unfold_steps", a1)
    q.screen(t0 + k[0])
    press("start_timer", a1)                # the next task's Start
    q.screen(t0 + k[0])
    press("stop_timer", a1)
    press("start_timer", a3)                # not on the glance
    press("open_task", a2)
    q.screen(t0 + k[0])
    press("close_task", a2)
    press("open_task", a3)                  # not on the glance
    press("open_task", a4)                  # nor on a list in Settings
    press("show_view", "todo")
    press("tick", a1)
    press("untick", a1)
    q.screen(t0 + k[0])
    press("show_view", "day")
    press("set_day_count", 3)
    q.screen(t0 + k[0])                     # the next line on today only
    for _ in range(3):
        press("show_next_day")
    press("start_timer", a3)                # on the day shown
    press("show_view", "settings")
    q.screen(t0 + k[0])                     # the running card, wherever its task is
    press("tick_step", s4)
    press("open_task", a3)
    press("close_task", a3)
    press("stop_timer", a3)
    press("start_timer", a3)                # its card is no longer shown
    q.screen(t0 + k[0])
    # 1.10: what edits is disabled, the task view opens.
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("tick", a2)
    press("start_timer", a1)
    press("open_task", a2)
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("close_task", a2)
    # 0.1: a press that waited while its card left the glance.
    q.deliver(ref_line.write_line(t0 + k[0], 0, W3_OTHER, [(a2, "place", place(far, 0))]))
    q.pass_(t0 + k[0])
    press("tick", a2)
    press("tick_step", s3)
    press("open_task", a2)
    q.deliver(ref_line.write_line(t0 + k[0], 1, W3_OTHER, [(a1, "done", t0)]))
    q.pass_(t0 + k[0])
    press("start_timer", a1)                # the next task was done meanwhile
    q.screen(t0 + k[0])
    # The last day of the calendar: today alone.
    end = (items.to_date("9999-12-31") - items.FIRST_DAY).days * 86_400_000 + 36_000_000
    q.screen(end)
    q.end()

    # 3.2, 7.1, 8.4, 8.5: three timed "Report"s, then new tasks with their key.
    q = _Api4Seq(rows, number + 2, _m4_lines(_a4_note_writes(480, today)), None, "day", today,
                 None)
    q.stamps = []
    k[0] = 0
    q.chg(("create_task", 2), "  report ", None, t0 + 1, b"\x31" * 8)
    q.ent(("create_task", 2), t0 + 2, b"\x32" * 8)
    q.chg(("create_task", "todo2"), "Report", None, t0 + 3, b"\x33" * 8)
    q.ent(("create_task", "todo2"), t0 + 4, b"\x34" * 8)
    q.chg(("create_task", 0), "Reports", None, t0 + 5, b"\x35" * 8)
    q.ent(("create_task", 0), t0 + 6, b"\x36" * 8)
    k[0] = 10
    q.screen(t0 + k[0])
    press("open_task", a1)
    q.chg(("length", None), "0", None, t0 + k[0], b"\x41" * 8)
    q.ent(("length", None), t0 + k[0], b"\x41" * 8)
    press("close_task", a1)
    press("open_note", a1, False)           # "Keep no length"
    q.screen(t0 + k[0])
    press("keep_length", a1)
    q.screen(t0 + k[0])
    press("open_note", a1, False)
    press("use_usual", a1, 30)
    q.screen(t0 + k[0])
    q.end()



def _a10_scripts(rows, number):
    """Repeating tasks (2.7, 3.13, 0.1, 1.10; docs/PLAN.md D-R-1 to D-R-12): a task made to
    repeat from its task view, its occurrences on the days shown, what each keeps of its own
    (tick, a step's tick, delete, a move, Move to next day) and what goes to the series (icon,
    title, length and its Undo, start time and part), the To-do list refused, Never, a rule
    changed, an occurrence written elsewhere, and "Folder unavailable" mode."""
    today = "2027-01-15"                         # a Friday
    days = [_o_shift(today, n) for n in range(16)]
    a1, a2, a3 = M4_IDS[:3]
    s1, s2, s3 = ["s%016x" % n for n in (0xf1, 0xf2, 0xf3)]
    writes = [(a1, "title", "Routine"), (a2, "title", "Big"), (a3, "title", "Other"),
              (a1, "len", 120), (a1, "pos", 2),
              (a1, "place", {"day": today, "part": 1, "start": None, "at": 1}),
              (a2, "place", {"day": days[1], "part": 0, "start": None, "at": 1}),
              (a3, "place", {"day": today, "part": 1, "start": None, "at": 2}),
              (a2, "len", 400)]
    for st, title, pos in ((s1, "wake", 1), (s2, "dress", 2)):
        writes += [(st, "task", a1), (st, "title", title), (st, "pos", pos)]
    writes += [(s2, "done", True), (s3, "task", a3), (s3, "title", "own"), (s3, "pos", 1)]
    lines = _m4_lines(writes)
    q = _Api4Seq(rows, number + 1, lines, None, "day", today, None)
    q.stamps = []
    t0 = W3_NOW
    k = [0]

    def press(name, *args):
        k[0] += 1
        q.press(name, list(args), list(args), t0 + k[0], bytes([k[0]]) * 8)

    def x(day):
        return items.occ_id(a1, day)

    def stamp_of(task):
        found = [st for t, st in q.stamps if t == task]
        return tuple(found[-1]) if found else A_STAMPS[0]

    q.screen(t0)
    press("set_repeat", a1, "day")              # no task view: no repeat control
    press("unfold_steps", a1)
    press("open_task", a1)
    press("set_repeat", a1, None)               # Never on a task that does not repeat
    press("set_repeat", a1, "day")              # 3.13: a series; its view is its first occurrence's
    q.screen(t0 + k[0])
    press("set_repeat", a1, "week")             # the series is no task of the view
    press("close_task", x(today))
    press("set_day_count", 3)
    q.screen(t0 + k[0])
    press("unfold_steps", x(days[1]))
    press("tick_step_of", x(days[1]), s1)       # the tick of one occurrence
    press("tick_step_of", x(days[2]), s1)       # folded: not shown (0.1)
    press("tick_step", s1)                      # the series' own card: none
    press("untick_step_of", x(today), s2)
    press("tick_step_of", a3, s3)               # a task that does not repeat
    press("tick", x(days[2]))
    q.screen(t0 + k[0])
    press("open_task", x(days[1]))
    press("tick_step", s2)                      # the task view's: this occurrence's
    press("set_icon", x(days[1]), "health")     # the series'
    press("set_priority", x(days[1]), 2)
    press("set_start", x(days[1]), 450)
    press("put_on_day", x(days[1]), days[1], 3)  # the part: the series'
    press("put_on_todo", x(days[1]))            # no To-do control
    q.chg(("length", None), "45", None, t0 + k[0], b"\x41" * 8)
    q.ent(("length", None), t0 + k[0], b"\x42" * 8)
    q.chg(("title", None), "Morning routine", None, t0 + k[0], b"\x43" * 8)
    q.ent(("title", None), t0 + k[0], b"\x44" * 8)
    q.chg(("create_step", None), "water", None, t0 + k[0], b"\x45" * 8)
    q.ent(("create_step", None), t0 + k[0], b"\x46" * 8)
    q.screen(t0 + k[0])
    press("undo", x(days[2]), "len", stamp_of(x(days[2])))  # from another card: the series'
    q.screen(t0 + k[0])
    press("put_on_day", x(days[1]), days[2], 2)  # another day: this one only
    press("set_start", x(days[1]), 1100)
    q.screen(t0 + k[0])
    press("close_task", x(days[1]))
    press("drop_on_todo", x(today), None)
    press("drop_on_day", x(days[2]), today, 1, a3)
    q.screen(t0 + k[0])
    press("open_task", x(today))
    press("delete_task", x(today))
    q.screen(t0 + k[0])
    press("undo", x(today), "deleted", stamp_of(x(today)))
    q.screen(t0 + k[0])
    press("open_task", x(days[1]))
    press("set_repeat", x(days[1]), None)       # stops after this one
    q.screen(t0 + k[0])
    press("set_repeat", x(days[1]), "weekday")
    press("set_day_count", 14)
    q.screen(t0 + k[0])
    press("open_task", x(days[3]))
    press("set_repeat", x(days[3]), "week")     # Monday is no rule day any more: the view closes
    q.screen(t0 + k[0])
    press("show_next_day")
    press("open_task", x(days[7]))
    press("set_repeat", x(days[7]), "month")
    press("set_repeat", x(days[7]), "day")
    q.screen(t0 + k[0])
    # Over: Move to next day of an occurrence.
    press("close_task", x(days[7]))
    press("show_today")
    press("set_day_count", 3)
    press("open_task", x(today))
    press("set_repeat", x(today), "day")
    q.chg(("length", None), "300", None, t0 + k[0], b"\x47" * 8)
    press("close_task", x(today))
    press("open_panel", today)
    q.screen(t0 + k[0])
    press("move_to_next_day", x(today))
    q.screen(t0 + k[0])
    # Written elsewhere: a tick and a step's tick of the occurrence of the day after.
    for line in _m4_lines([(x(days[2]), "occ", {"task": a1, "day": days[2]}),
                           (x(days[2]), s1, True), (x(days[2]), "done", 5),
                           (x(days[3]), s2, "yes")], list(lines)):
        q.deliver(line)
    q.pass_(t0 + k[0])
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("open_task", x(days[2]))
    press("set_repeat", x(days[2]), "week")     # an edit: disabled (1.10)
    press("tick_step_of", x(days[2]), s2)
    q.screen(t0 + k[0])
    q.end()

    # D-R-15: a rule and no day (written by two installs at once) is a task of the To-do list
    # that keeps its rule; put on a day it is a series from that day; back when its place is
    # null again.
    lines = _m4_lines(writes + [(a1, "place", None),
                                (a1, "repeat", {"every": "day", "until": None}),
                                (x(today), "occ", {"task": a1, "day": today}),
                                (x(today), "done", 7)])
    q = _Api4Seq(rows, number + 2, lines, None, "todo", today, None)
    q.stamps = []
    k[0] = 0
    q.screen(t0)
    press("unfold_steps", a1)
    press("open_task", a1)
    press("set_repeat", a1, "week")             # no repeat control on the To-do list
    press("tick_step", s1)                      # its own steps
    q.screen(t0 + k[0])
    press("put_on_day", a1, days[1], 2)         # a series from tomorrow; its view closes
    q.screen(t0 + k[0])
    press("show_view", "day")
    press("set_day_count", 3)
    q.screen(t0 + k[0])
    press("unfold_steps", x(days[1]))
    press("open_task", x(days[2]))
    press("set_repeat", x(days[2]), None)
    q.screen(t0 + k[0])
    # Written elsewhere: an occurrence whose own place is null.
    for line in _m4_lines([(x(days[1]), "occ", {"task": a1, "day": days[1]}),
                           (x(days[1]), "place", None)], range(t0 + 50)):
        q.deliver(line)
    q.pass_(t0 + k[0])
    q.screen(t0 + k[0])
    press("show_view", "todo")
    q.screen(t0 + k[0])
    press("open_task", x(days[1]))
    press("put_on_day", x(days[1]), days[2], 0)
    press("show_view", "day")
    q.screen(t0 + k[0])
    for line in _m4_lines([(a1, "place", None)], range(t0 + 100)):     # newer than the edits here
        q.deliver(line)
    q.pass_(t0 + k[0])
    q.screen(t0 + k[0])
    press("show_view", "todo")
    q.screen(t0 + k[0])
    q.end()


def _a6_scripts(rows, number):
    """Step icons (3.8, 0.1, 0.7, 1.10; docs/PLAN.md D-I-2, D-I-3): the icon control of a step,
    pressed in the task view and where it is not shown (an unfolded card, another task's view, a
    step that is gone), after a dirty field, and in "Folder unavailable" mode."""
    today = "2027-01-15"
    a1, a2 = M4_IDS[:2]
    s1, s2, s3 = ["s%016x" % n for n in (0xe1, 0xe2, 0xe3)]
    writes = [(a1, "title", "Frames"), (a2, "title", "Run"), (a1, "icon", "code"),
              (a1, "place", {"day": today, "part": 0, "start": None, "at": 1}),
              (a2, "place", {"day": today, "part": 2, "start": None, "at": 1})]
    for st, t, title, pos in ((s1, a1, "outline", 2), (s2, a1, "draft", 1), (s3, a2, "list", 1)):
        writes += [(st, "task", t), (st, "title", title), (st, "pos", pos)]
    writes += [(s1, "icon", "book")]
    lines = _m4_lines(writes)
    q = _Api4Seq(rows, number + 1, lines, None, "day", today, None)
    q.stamps = []
    t0 = W3_NOW
    k = [0]

    def press(name, *args):
        k[0] += 1
        q.press(name, list(args), list(args), t0 + k[0], bytes([k[0]]) * 8)

    q.screen(t0)
    press("set_step_icon", s1, "mail")           # no task view: no icon control
    press("unfold_steps", a1)
    press("set_step_icon", s2, "mail")           # an unfolded card has none either
    q.screen(t0 + k[0])
    press("open_task", a1)
    press("set_step_icon", s2, "health")         # 3.8
    press("set_step_icon", s2, "health")         # the same icon: 1.12 step 1
    press("set_step_icon", s1, "task")           # back to `task`
    press("set_step_icon", s3, "shop")           # a step of another task
    q.screen(t0 + k[0])
    for icon in items.ICONS:
        press("set_step_icon", s2, icon)
    q.screen(t0 + k[0])
    q.chg(("step_title", s1), "outline 2", None, t0 + k[0], b"\x31" * 8)
    press("set_step_icon", s1, "people")         # commits the dirty step title first (0.7)
    q.screen(t0 + k[0])
    press("delete_step", s1)
    press("set_step_icon", s1, "ask")            # a step that is gone (0.1)
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.pass_(t0 + k[0])
    assert q.app.unavailable
    press("set_step_icon", s2, "phone")          # an edit: disabled (1.10)
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("set_step_icon", s2, "phone")
    q.screen(t0 + k[0])
    q.end()


def _a5_scripts(rows, number):
    """Steps on cards (10.7, 3.8, 0.1, 1.10): the fold controls and a step's tick control on a
    card, pressed where they are shown and where they are not."""
    today = "2027-01-15"
    a1, a2, a3 = M4_IDS[:3]
    s1, s2, s3, s4 = ["s%016x" % n for n in (0xd1, 0xd2, 0xd3, 0xd4)]
    writes = [(a1, "title", "Frames"), (a2, "title", "Run"), (a3, "title", "Plan"),
              (a1, "place", {"day": today, "part": 0, "start": None, "at": 1}),
              (a2, "place", {"day": today, "part": 2, "start": None, "at": 1})]
    for st, t, title, pos in ((s1, a1, "outline", 2), (s2, a1, "draft", 1), (s3, a3, "list", 1),
                              (s4, a2, "hidden", 1)):
        writes += [(st, "task", t), (st, "title", title), (st, "pos", pos)]
    writes += [(s1, "done", True), (s4, "deleted", True)]
    lines = _m4_lines(writes)
    q = _Api4Seq(rows, number + 1, lines, None, "day", today, None)
    q.stamps = []
    t0 = W3_NOW
    k = [0]

    def press(name, *args):
        k[0] += 1
        q.press(name, list(args), list(args), t0 + k[0], bytes([k[0]]) * 8)

    q.screen(t0)
    press("tick_step", s2)                       # folded: no tick control on the card
    press("fold_steps", a1)                      # folded: no fold control
    press("unfold_steps", a1)
    q.screen(t0 + k[0])
    assert a1 in q.ui.unfolded
    press("unfold_steps", a1)                    # an unfold control that became a fold control
    press("tick_step", s2)                       # 3.8 from the card
    press("untick_step", s1)
    press("tick_step", s1)
    press("untick_step", s1)
    press("tick_step", s3)                       # the card of a3 is folded
    press("unfold_steps", a2)                    # no visible step: no control
    press("unfold_steps", a3)                    # beside the days (10.2)
    press("tick_step", s3)
    q.screen(t0 + k[0])
    press("show_view", "todo")
    press("fold_steps", a1)                      # not in this view
    press("untick_step", s2)
    q.screen(t0 + k[0])
    press("show_view", "settings")
    press("untick_step", s3)
    press("show_view", "day")
    press("set_day_count", 3)
    q.screen(t0 + k[0])
    press("open_task", a1)
    press("fold_steps", a1)                      # the card behind the task view
    press("untick_step", s1)                     # still in the task view
    q.screen(t0 + k[0])
    press("unfold_steps", a1)
    q.chg(("length", None), "45", None, t0 + k[0], b"\x30" * 8)
    press("fold_steps", a3)                      # commits the dirty length first (0.7)
    q.screen(t0 + k[0])
    press("close_task", a1)
    q.fault("unavail")
    q.pass_(t0 + k[0])
    assert q.app.unavailable
    press("fold_steps", a1)                      # no edit: works in the mode (1.10)
    press("unfold_steps", a1)
    press("tick_step", s2)                       # an edit: disabled
    q.screen(t0 + k[0])
    q.fault("unavail")
    q.pass_(t0 + k[0])
    press("show_next_day")
    press("fold_steps", a1)                      # not shown on that day
    press("show_previous_day")
    q.screen(t0 + k[0])
    q.end()


# ---- ui4 (WO-4.09): the refresh closes the panel (5.3, 9.1) ------------------------------------

@generator("ui4")
def gen_ui4(rows):
    """panel LINES NOW0 VIEW DAY NOW BEFORE AFTER: an App started at NOW0 over the logs of
    another writer, put in VIEW and DAY with the panel open (BEFORE 1) or not, the clock moved to
    NOW, and the panel after the refresh of any entry point."""
    for number in range(400):
        rng = random.Random(8000 + number)
        today = _o_shift("2027-01-15", rng.choice([-1, 0, 0, 1]))
        writes = _m4_state_writes(rng, today, list(M4_IDS), run_own=False)
        lines = _m4_lines(writes)
        view = rng.choice(["day"] * 4 + ["todo", "settings"])
        day = rng.choice([today, today, _o_shift(today, 1), _o_shift(today, -1)])
        now = W3_NOW + rng.choice([0, 0, 1000, 86_400_000, 2 * 86_400_000, -86_400_000])
        panel = rng.random() < 0.8
        q = _Api4Seq([], number, lines, None, view, day, None)
        q.app.ui.panel = day if panel else None
        q.clock.jump_to(now)
        q.app.refresh()
        rows.append(("panel", ";".join(ln.hex() for ln in lines) or "-", str(W3_NOW), view, day,
                     str(now), "1" if panel else "0", "1" if q.app.ui.panel else "0"))
    # Design views (D-V-1, D-V-3; TEST-11: after the rows above): three days shown, the panel of
    # one of them or of a day no longer shown; BEFORE is "PANEL_DAY,3".
    for number in range(400, 600):
        rng = random.Random(8000 + number)
        today = _o_shift("2027-01-15", rng.choice([-1, 0, 0, 1]))
        writes = _m4_state_writes(rng, today, list(M4_IDS), run_own=False)
        lines = _m4_lines(writes)
        view = rng.choice(["day"] * 5 + ["todo"])
        day = rng.choice([today, _o_shift(today, -1), _o_shift(today, -2), _o_shift(today, 1)])
        now = W3_NOW + rng.choice([0, 0, 1000, 86_400_000, -86_400_000])
        panel = _o_shift(day, rng.choice([0, 1, 2, 2, 3]))
        q = _Api4Seq([], number, lines, None, view, day, None)
        q.app.ui.days, q.app.ui.panel = 3, panel
        q.clock.jump_to(now)
        q.app.refresh()
        rows.append(("panel", ";".join(ln.hex() for ln in lines) or "-", str(W3_NOW), view, day,
                     str(now), panel + ",3", "1" if q.app.ui.panel else "0"))


# ---- test_entries4 (WO-4.08): wp_test_day, wp_test_offers, wp_test_undo_offered, wp_test_user_action

def _e4_args_json(args):
    import json as pyjson
    return pyjson.dumps(list(args), ensure_ascii=True, separators=(",", ":"))


class _E4Seq(_Api4Seq):
    def act(self, name, args, now, force):
        import json as pyjson
        self.begin(now, force)
        result = getattr(self.app, name)(*args)
        self.rows.append(("act", name, hx(_e4_args_json(args).encode()), str(now), hx(force),
                          *self.outputs()[:2], hx(pyjson.dumps(result).encode())))
        return result

    def day(self, day, now):
        self.begin(now)
        line, amber = self.app.day_line(day)
        self.rows.append(("day", day, str(now), str(self.app.free(day)), hx(line.encode()),
                          "1" if amber else "0"))

    def offers(self, day, now):
        self.begin(now)
        self.rows.append(("offers", day, str(now),
                          ";".join("%s:%d" % (o["task"], o["blue"]) for o in self.app.offers(day))
                          or "-"))

    def offered(self, task, field, now):
        self.begin(now)
        self.rows.append(("undo_offered", task, field, str(now),
                          "1" if self.app.undo_offered(task, field) else "0"))


E4_TEXTS = ["a", "Walk", "x y", "  padded  ", "é", "\u0000", "a\u0000b", "", "   ", "Q\"uo\\te",
            "line\nbreak", "y" * 200]


def _e4_one(rows, number, rng):
    today = "2027-01-15"
    ids = list(M4_IDS)
    lines = _m4_lines(_m4_state_writes(rng, today, ids, run_own=False))
    q = _E4Seq(rows, number, lines, None, "day", today, None)
    q.stamps = []
    app = q.app
    now = W3_NOW
    tasks, steps = list(ids), []
    for _ in range(rng.randrange(12, 40)):
        r = rng.random()
        if r < 0.22:
            day = rng.choice([today, _o_shift(today, 1), _o_shift(today, -1), "9999-12-31",
                              "1970-01-01"])
            rng.choice([lambda: q.day(day, now), lambda: q.offers(day, now)])()
            continue
        if r < 0.3:
            q.offered(rng.choice(tasks), rng.choice(UNDO_FIELDS), now)
            continue
        if r < 0.34:
            now += rng.choice([1, 60_000, 86_400_000, 86_400_000 * 2])
            q.day(today, now)
            continue
        name = rng.choice(["create_task"] * 4 + ["set_title", "set_icon", "set_priority",
                          "set_length", "set_length", "tick", "untick", "delete", "put_on_todo",
                          "put_on_day", "put_on_day", "set_start", "change_budget",
                          "create_step", "rename_step", "tick_step", "untick_step",
                          "delete_step", "move_step", "move", "move", "undo", "undo"])
        t = rng.choice(tasks)
        d = rng.choice([today, _o_shift(today, 1), _o_shift(today, 2), _o_shift(today, -1)])
        if name == "create_task":
            day = rng.choice([None, d])
            args = [rng.choice(E4_TEXTS), day, None if day is None else rng.randrange(0, 4)]
        elif name == "set_title":
            args = [t, rng.choice(E4_TEXTS)]
        elif name == "set_icon":
            args = [t, rng.choice(items.ICONS)]
        elif name == "set_priority":
            args = [t, rng.choice([0, 1, 2, 3])]
        elif name == "set_length":
            args = [t, rng.choice([0, 15, 30, 60, 120, 1440, 2000, -5, 2 ** 53 - 1, -2 ** 53 + 1])]
        elif name in ("tick", "untick", "delete", "put_on_todo"):
            args = [t]
        elif name == "put_on_day":
            args = [t, d, rng.randrange(0, 4)]
        elif name == "set_start":
            args = [t, rng.choice([None, 0, 600, 719, 720, 1439])]
        elif name == "change_budget":
            args = [rng.randrange(0, 7), rng.choice([0, 30, 100, 480, 1440, 5000, -3])]
        elif name == "create_step":
            args = [t, rng.choice(E4_TEXTS)]
        elif name in ("rename_step", "tick_step", "untick_step", "delete_step", "move_step"):
            if not steps:
                continue
            s = rng.choice(steps)
            args = {"rename_step": [s, rng.choice(E4_TEXTS)], "tick_step": [s],
                    "untick_step": [s], "delete_step": [s],
                    "move_step": [s, rng.choice([None] + steps)]}[name]
        elif name == "move":
            offered = [o["task"] for o in app.offers(d)]
            args = [rng.choice(offered) if offered and rng.random() < 0.8 else t, d]
        else:
            keys = sorted(app._slots())
            if keys and rng.random() < 0.8:
                args = list(rng.choice(keys))
            else:
                args = [t, rng.choice(UNDO_FIELDS)]
        force = bytes([rng.randrange(256) for _ in range(8)])
        if name == "create_task" and rng.random() < 0.15 and tasks:
            force = bytes.fromhex(rng.choice(tasks)[1:])        # one id twice
        result = q.act(name, args, now, force)
        if name == "create_task" and result is not None:
            tasks.append(result)
            assert result == "t" + force.hex()
        if name == "create_step" and result is not None:
            steps.append(result)
    q.day(today, now)
    q.offers(today, now)
    q.end()


@generator("entries4")
def gen_entries4(rows):
    for number in range(120):
        _e4_one(rows, number, random.Random(9000 + number))


# ---- api_ui_sug (4.5, 3.11): the suggested tasks on the real core ---------------------------

SUG_IDS = ["t%016x" % n for n in range(0x100, 0x130)]
SUG_STEPS = ["s%016x" % n for n in range(0x200, 0x220)]
SUG_TITLES = ["Long run", "long  RUN", "Plan tomorrow", "Anki reviews", "Stretch", "\u00e9t\u00e9",
              "e\u0301te\u0301", "Call mum", "Run the frame tests", "x"]
SUG_STEP_TITLES = ["outline", "draft", "Run the frame tests", "Long run", "send", "\u00c9T\u00c9"]


class _SugSeq(_Api4Seq):
    """As _Api4Seq; a screen row holds the M4 projection and the suggested tasks (4.5).  The
    title and reason of a press of add_suggestion or take_back_suggestion are hex (UTF-8)."""

    def press(self, name, args, tokens, now, force):
        self.begin(now, force)
        self.app.press(name, *args)
        if name in ("add_suggestion", "take_back_suggestion"):
            text = ",".join(hx(a.encode("utf-8")) for a in args)
        else:
            text = ",".join(_a4_tok(a) for a in args) or "-"
        self.rows.append(("press", name, text, str(now), hx(force), *self.outputs(),
                          self.view_text()))

    def screen(self, now):
        self.begin(now)
        full = self.app.screen()
        shown = _project4(full)
        _s4_note(shown)
        if shown["todo"] is not None:
            shown["todo"]["suggested"] = full["todo"]["suggested"]
        self.rows.append(("screen", str(now), *self.outputs(), _canon(shown)))


def _sug_writes(rng, today, timed=False, repeats=False):
    """A history around `today` (4.5): tasks done on recent days, some on the same weekdays or
    parts, tasks with steps half done, tasks on the To-do list or ahead that take a key.  With
    `repeats` (docs/PLAN.md D-R-17) some of them repeat, with or without an end, and have
    occurrences of recent days that were ticked, deleted or moved."""
    writes = [("settings", "budget", [1440] * 7)]
    ids = list(SUG_IDS)
    rng.shuffle(ids)
    steps = list(SUG_STEPS)
    weekday_titles = rng.sample(SUG_TITLES, 3)
    others = [t for t in SUG_TITLES if t not in weekday_titles]
    for t in ids:
        history = rng.random() < 0.55
        mine = weekday_titles if history == (rng.random() < 0.85) else others
        title = "" if rng.random() < 0.03 else rng.choice(mine)
        writes.append((t, "title", title))
        writes.append((t, "created", rng.randrange(1, 5000)))
        if rng.random() < 0.5:
            writes.append((t, "icon", rng.choice(items.ICONS)))
        if rng.random() < 0.5:
            writes.append((t, "len", rng.choice(M4_LENS)))
        r = rng.random()
        if history:             # history: a recent day, often a Friday or a Saturday
            back = rng.choice([7, 14, 21, 28] * 3 + [6, 13, 20, 27] * 2 + [1, 2, 3, 29, 35, 0])
            part = rng.choice([0, 1, 2, 3, 3, 3])
            writes.append((t, "place", {"day": _o_shift(today, -back), "part": part,
                                        "start": None, "at": 1}))
            if rng.random() < 0.85:
                writes.append((t, "done", rng.randrange(1, 2 ** 40)))
                if timed and rng.random() < 0.9:    # 3.11: a U for the key (8.2)
                    start = 1000 + 100_000_000 * len(writes)
                    writes.append(("g" + t[1:], "seg", {
                        "task": t, "by": "00000000000000bb", "start": start,
                        "end": start + rng.choice([60_000, 1_200_000, 1_800_000, 3_000_000])}))
        elif r < 0.45:          # the To-do list, ticked or not
            if rng.random() < 0.3:
                writes.append((t, "done", rng.choice([W3_NOW - 1000, W3_NOW - 200_000_000])))
        else:                   # today or ahead
            writes.append((t, "place", {"day": _o_shift(today, rng.choice([0, 0, 1, 3])),
                                        "part": rng.randrange(0, 4), "start": None, "at": 1}))
        if rng.random() < 0.05:
            writes.append((t, "deleted", True))
        if steps and rng.random() < 0.3:
            for k in range(rng.randrange(1, 4)):
                if not steps:
                    break
                st = steps.pop()
                writes += [(st, "task", t), (st, "title", rng.choice(SUG_STEP_TITLES)),
                           (st, "pos", rng.randrange(0, 4))]
                if rng.random() < 0.5:
                    writes.append((st, "done", True))
    if repeats:
        for t in ids:
            if rng.random() >= 0.4:
                continue
            until = rng.choice([None, None, None, -29, -8, -1, 0, 1, 5])
            writes.append((t, "repeat", {
                "every": rng.choice(items.REPEATS),
                "until": None if until is None else _o_shift(today, until)}))
            series = [w[2]["task"] for w in writes if w[1] == "occ"] + [t]
            for _ in range(rng.randrange(0, 7)):
                s = rng.choice(series)
                day = _o_shift(today, -rng.choice([7, 14, 21, 28] * 3 + [6, 13, 20, 27, 1, 2, 0]))
                o = items.occ_id(s, day)
                writes.append((o, "occ", {"task": s, "day": day}))
                r = rng.random()
                if r < 0.6:
                    writes.append((o, "done", rng.randrange(1, 2 ** 40)))
                elif r < 0.7:
                    writes.append((o, "deleted", True))
                for st in [w[0] for w in writes if w[1] == "task" and w[2] == s]:
                    if rng.random() < 0.5:      # its own tick of a step of the series (4.3)
                        writes.append((o, st, True))
                if rng.random() < 0.15:
                    writes.append((o, "place", {"day": _o_shift(today, rng.choice([-3, 0, 2])),
                                                "part": rng.randrange(0, 4), "start": None,
                                                "at": 1}))
    return writes


def _sug_args(rng, q, name):
    app = q.app
    shown = app.shown_suggestions() if app.ui.view in ("day", "todo") else []
    want = name == "take_back_suggestion"
    pool = [s for s in shown if s["added"] == want]
    if pool and rng.random() < 0.8:
        s = rng.choice(pool)
        title, reason = s["title"], s["reason"]
        r = rng.random()
        if r < 0.15:
            title = title.upper()                       # the same key (8.1)
        elif r < 0.2:
            reason = reason + "x"                       # another reason: not shown
        return [title, reason]
    if shown and rng.random() < 0.5:
        s = rng.choice(shown)
        return [s["title"], s["reason"]]                # added or not as the other control
    return [rng.choice(SUG_TITLES), rng.choice(["Usual on Fridays", "Usual in the evening",
                                                "Next step of x"])]


SUG_PRESSES = (["add_suggestion"] * 14 + ["take_back_suggestion"] * 8 +
               ["show_other_suggestions"] * 6 + ["show_view"] * 2 + ["tick_step"] * 2 +
               ["untick_step"] * 2 + ["tick"] * 2 + ["untick"] * 2 + ["delete_task"] +
               ["put_on_todo"] * 2 + ["undo"] * 3 + ["open_task"] * 2)


SUG_REPEAT_PRESSES = SUG_PRESSES + ["set_repeat"] * 8 + ["open_task"] * 6 + ["set_day_count"] * 2


def _sug_one(rows, number, rng, timed=False, repeats=False):
    today = "2027-01-15"                # W3_NOW, a Friday
    lines = _m4_lines(_sug_writes(rng, today, timed, repeats))
    q = _SugSeq(rows, number, lines, None, rng.choice(["todo", "day", "day", "todo", "settings"]),
                today, None)
    q.stamps = []
    app, ui = q.app, q.ui
    clock_ms = W3_NOW
    q.screen(clock_ms)
    for _ in range(rng.randrange(8, 24)):
        kind = rng.choices(["press", "screen", "date", "pass", "fault"], [60, 25, 4, 4, 3])[0]
        if kind == "date":
            clock_ms += rng.choice([1, 1, -1, 7]) * 86_400_000
            q.time(clock_ms)
        elif kind == "screen":
            q.screen(clock_ms)
        elif kind == "pass":
            q.pass_(clock_ms)
        elif kind == "fault":
            q.fault(rng.choice(["unavail", "failappend"]), rng.choice([0, 0, 1]))
        else:
            name = rng.choice(SUG_REPEAT_PRESSES if repeats else SUG_PRESSES)
            if name in ("add_suggestion", "take_back_suggestion"):
                args = _sug_args(rng, q, name)
            elif name == "set_repeat":
                args = [ui.task if ui.task is not None else rng.choice(SUG_IDS),
                        rng.choice((None,) + items.REPEATS)]
            elif name == "set_day_count":
                args = [rng.choice([1, 3, 14])]
            elif name == "show_view":
                args = [rng.choice(["todo", "day", "settings"])]
            elif name in ("tick_step", "untick_step"):
                mine = app.steps(ui.task) if ui.task is not None else []
                args = [rng.choice(mine or SUG_STEPS)]
            elif name == "undo":
                keys = sorted(app._slots())
                if not keys:
                    continue
                task, field = rng.choice(keys)
                args = [task, field, tuple(app._slots()[task, field][2])]
            elif name == "open_task":
                tasks = app.view_tasks()
                args = [rng.choice(tasks or SUG_IDS)]
            elif name == "show_other_suggestions":
                args = []
            else:
                args = [rng.choice(app.view_tasks() or SUG_IDS)]
            q.press(name, args, [], clock_ms, rng.randbytes(8))
            clock_ms += rng.choice([0, 1, 1000])
    q.screen(clock_ms)
    q.end()


def _sug_series_script(rows, number):
    """docs/PLAN.md D-R-17: a stopped series whose only written occurrence is deleted counts,
    for the occurrences nothing was written to, in the test of the next steps; one that is not
    stopped takes its key; with no title or deleted it does neither."""
    today = "2027-01-15"
    deck, older, series, gone = SUG_IDS[:4]
    s1, s2, s3, s4 = SUG_STEPS[:4]
    first = _o_shift(today, -5)

    def place(day):
        return {"day": day, "part": 1, "start": None, "at": 1}
    writes = [("settings", "budget", [1440] * 7)]
    for t, title, created in ((deck, "Deck", 100), (older, "Later deck", 300)):
        writes += [(t, "title", title), (t, "created", created), (t, "place", place(today))]
    for st, t, title, done in ((s1, deck, "slides", True), (s2, deck, "Pack  BAG", False),
                               (s3, older, "notes", True), (s4, older, "send", False)):
        writes += [(st, "task", t), (st, "title", title), (st, "pos", 1)]
        if done:
            writes.append((st, "done", True))
    writes += [(series, "title", "Pack bag"), (series, "created", 200),
               (series, "place", place(first)),
               (series, "repeat", {"every": "day", "until": _o_shift(today, -3)}),
               (items.occ_id(series, first), "occ", {"task": series, "day": first}),
               (items.occ_id(series, first), "deleted", True)]
    lines = _m4_lines(writes)
    q = _SugSeq(rows, number, lines, None, "todo", today, None)
    q.stamps = []
    now = [W3_NOW]

    def write(item, field, value):
        now[0] += 1
        q.deliver(ref_line.write_line(now[0], 0, W3_OTHER, [(item, field, value)]))
        q.pass_(now[0])
        q.screen(now[0])
    q.screen(now[0])                    # not the step of the task made before the series
    write(series, "repeat", {"every": "day", "until": _o_shift(today, -1)})
    write(series, "repeat", {"every": "day", "until": today})           # taken
    write(series, "repeat", {"every": "week", "until": None})
    write(series, "repeat", {"every": "day", "until": _o_shift(today, -3)})
    write(series, "deleted", True)      # no series: both steps
    write(series, "deleted", False)
    write(series, "title", "")
    write(series, "title", "PACK bag")
    write(series, "place", place(_o_shift(today, 2)))   # its first day is ahead of its end
    write(series, "place", None)        # a task of the To-do list with a rule (D-R-15)
    write(series, "repeat", None)
    q.end()


@generator("api_ui_sug")
def gen_api_ui_sug(rows):
    for number in range(160):
        _sug_one(rows, number, random.Random(11000 + number))
    for number in range(160, 220):      # 3.11: suggestions whose key has a U (8.2)
        _sug_one(rows, number, random.Random(11000 + number), timed=True)
    # Tasks that repeat (docs/PLAN.md D-R-17): last (TEST-11).
    for number in range(220, 340):
        _sug_one(rows, number, random.Random(11000 + number), repeats=True)
    _sug_series_script(rows, 340)


# ---- api_ui_ma (10.9, 3.12): the Month view and the add sheet on the real core -------------

MA_TITLES = ["Walk", "  write  report ", "", "   ", "\u00e9t\u00e9", "Plan the trip", "x",
             "lone\ud800s", "a" * 205]
MA_LENGTHS = ["30", "", "45", "0", "1441", "99999", "12a", " 20 ", "1440", "5"]
MA_STEPS = ["outline", "", "  draft ", "send", "\u00c9T\u00c9"]
MA_STARTS = [570, 0, 719, 720, 1079, 1080, 1439]
# First days: around today (W3_NOW is 2027-01-15), a leap February, the two ends of 0.1.
MA_DAYS = ["2027-01-15", "2027-01-15", "2027-01-01", "2027-01-31", "2028-02-29", "1970-01-01",
           "1970-01-20", "9999-12-31", "9999-12-05"]


class _MaSeq(_SugSeq):
    """As _SugSeq; a press row ends with "view,day,P,MONTH,A" (MONTH "-" outside the Month
    view, A the add sheet open or not) and a screen row also holds "month" and "add"."""

    def begin(self, now, force=None):
        """A Save draws an id for the task and one for each draft step (3.12): the forced
        bytes are eight for each draw.  With none, the clock's, as every sequence (_UiSeq)."""
        super().begin(now, force[:8] if force else None)
        for k in range(8, len(force or b""), 8):
            self.rnd.force(force[k:k + 8])

    def view_text(self):
        ui = self.ui
        return "%s,%s,%d,%s,%d" % (ui.view, ui.day, 1 if ui.panel else 0,
                                   ui.month[:7] if ui.month else "-", 0 if ui.add is None else 1)

    def press(self, name, args, tokens, now, force):
        self.begin(now, force)
        self.app.press(name, *args)
        self.rows.append(("press", name, ",".join(_a4_tok(a) for a in args) or "-", str(now),
                          hx(force), *self.outputs(), self.view_text()))

    def screen(self, now):
        self.begin(now)
        full = self.app.screen()
        shown = _project4(full)
        if shown["todo"] is not None:
            shown["todo"]["suggested"] = full["todo"]["suggested"]
        shown["month"], shown["add"] = full["month"], full["add"]
        MA_SEEN.add(("view", shown["view"]))
        if full["add"] is not None:
            MA_SEEN.add(("add", full["add"]["day"] is None, full["add"]["start"] is not None,
                         bool(full["add"]["steps"]), full["add"]["can_save"]))
        if full["month"] is not None:
            MA_SEEN.add(("month", len(full["month"]["days"]),
                         any(d["day"] is None for d in full["month"]["days"]),
                         any(d["chips"] for d in full["month"]["days"])))
        self.rows.append(("screen", str(now), *self.outputs(), _canon(shown)))


MA_SEEN = set()
MA_PRESSES = (["show_view"] * 8 + ["show_previous_month"] * 4 + ["show_next_month"] * 4 +
              ["show_this_month"] * 2 + ["show_day"] * 5 + ["open_add"] * 10 +
              ["add_set_icon"] * 3 + ["add_set_priority"] * 3 + ["add_put_on_todo"] * 3 +
              ["add_put_on_day"] * 4 + ["add_set_start"] * 4 + ["add_clear_start"] * 2 +
              ["add_delete_step"] * 4 + ["add_save"] * 3 + ["add_cancel"] * 3 +
              ["open_task"] * 4 + ["close_task"] + ["put_on_todo"] * 2 + ["put_on_day"] * 3 +
              ["set_day_count"] * 2 + ["show_today"] + ["show_next_day"] + ["open_panel"] +
              ["tick"] + ["undo"])
MA_FIELDS = [("add_title", None)] * 8 + [("add_length", None)] * 3 + [("add_step", None)] * 4 \
    + [("title", None), ("create_task", 0), ("create_task", "todo1")]


def _ma_args(rng, q, name):
    """Arguments of a press, mostly what a control could give now, now and then not."""
    app, ui = q.app, q.app.ui
    grid = app.month_shown_days() if ui.view == "month" else []
    chips = [t for d in (app.month_days() if ui.view == "month" else []) for t in d["tasks"]]
    shown = app.view_tasks() + chips
    some_day = rng.choice(grid) if grid and rng.random() < 0.8 else rng.choice(
        MA_DAYS + [_o_shift(ui.day, rng.choice([-40, -1, 1, 3, 31]))])
    if name == "show_view":
        return [rng.choice(["month", "month", "day", "todo", "settings"])]
    if name == "show_day":
        return [some_day]
    if name == "open_add":
        r = rng.random()
        if r < 0.3:
            return [None, 0]
        if r < 0.55:
            return [ui.day, 3 if ui.view == "month" else rng.randrange(4)]
        return [some_day, rng.randrange(4)]
    if name == "add_set_icon":
        return [rng.choice(items.ICONS)]
    if name == "add_set_priority":
        return [rng.randrange(4)]
    if name == "add_put_on_day":
        return [some_day, rng.randrange(4)]
    if name == "add_set_start":
        return [rng.choice(MA_STARTS)]
    if name == "add_delete_step":
        keys = [k for k, _ in ui.add["steps"]] if ui.add is not None else []
        return [rng.choice(keys) if keys and rng.random() < 0.8 else rng.choice([1, 2, 7, 101])]
    if name in ("open_task", "tick", "put_on_todo"):
        return [rng.choice(shown) if shown and rng.random() < 0.85 else rng.choice(M4_IDS)]
    if name == "close_task":
        return [ui.task or rng.choice(M4_IDS)]
    if name == "put_on_day":
        return [rng.choice(shown) if shown and rng.random() < 0.85 else rng.choice(M4_IDS),
                some_day, rng.randrange(4)]
    if name == "set_day_count":
        return [rng.choice([1, 3, 14])]
    if name == "open_panel":
        return [ui.day]
    if name == "undo":
        keys = sorted(app._slots())
        if not keys:
            return None
        task, field = rng.choice(keys)
        return [task, field, tuple(app._slots()[task, field][2])]
    return []


def _ma_one(rows, number, rng):
    today = "2027-01-15"                # W3_NOW
    first = rng.choice(MA_DAYS)
    writes = _m4_state_writes(rng, first if rng.random() < 0.3 else today, M4_IDS, run_own=False)
    q = _MaSeq(rows, number, _m4_lines(writes), None, rng.choice(["day", "todo"]), first, None)
    q.stamps = []
    app, ui = q.app, q.ui
    clock_ms = W3_NOW
    q.screen(clock_ms)
    for _ in range(rng.randrange(10, 36)):
        kind = rng.choices(["press", "chg", "ent", "screen", "date", "pass", "fault"],
                           [55, 18, 8, 20, 3, 2, 3])[0]
        # Eight bytes for each id a Save could draw (3.12): the task's and its steps'.
        force = rng.randbytes(8 * (1 + (len(ui.add["steps"]) + 1 if ui.add is not None else 0)))
        if kind == "date":
            clock_ms += rng.choice([1, -1, 31]) * 86_400_000
            q.time(clock_ms)
        elif kind == "screen":
            q.screen(clock_ms)
        elif kind == "pass":
            q.pass_(clock_ms)
        elif kind == "fault":
            q.fault(rng.choice(["unavail", "unavail", "failappend"]))
        elif ui.add is not None and rng.random() < 0.6:
            # The add sheet is open: fill it in and save it, as a user mostly does.
            r = rng.random()
            if ("add_title", None) not in ui.dirty and r < 0.7:
                q.chg(("add_title", None), rng.choice(MA_TITLES), None, clock_ms, force)
            elif r < 0.75:
                q.chg(("add_step", None), rng.choice(MA_STEPS), None, clock_ms, force)
                q.ent(("add_step", None), clock_ms, rng.randbytes(8))
            elif r < 0.85:
                q.chg(("add_length", None), rng.choice(MA_LENGTHS), None, clock_ms, force)
            elif r < 0.95:
                q.press("add_save", [], [], clock_ms, force)
            else:
                q.ent(("add_title", None), clock_ms, force)
        elif kind in ("chg", "ent"):
            field = rng.choice(MA_FIELDS)
            if field[0] == "title":
                field = ("title", ui.task)
            if kind == "ent":
                q.ent(field, clock_ms, force)
            else:
                text = rng.choice(MA_LENGTHS if field[0] == "add_length" else
                                  MA_STEPS if field[0] == "add_step" else MA_TITLES)
                q.chg(field, text, None if rng.random() < 0.8 else "x", clock_ms, force)
        else:
            name = rng.choice(MA_PRESSES)
            args = _ma_args(rng, q, name)
            if args is None:
                continue
            q.press(name, args, [], clock_ms, force)
        clock_ms += rng.choice([0, 1, 1000])
    q.screen(clock_ms)
    q.end()


@generator("api_ui_ma")
def gen_api_ui_ma(rows):
    for number in range(220):
        _ma_one(rows, number, random.Random(12000 + number))
    # Every kind of screen of the Month view and the add sheet was shown (TEST-6).
    assert {("view", v) for v in ("day", "todo", "settings", "month")} <= MA_SEEN, MA_SEEN
    assert any(k[0] == "month" and k[2] for k in MA_SEEN)           # a place past an end
    assert any(k[0] == "month" and k[3] for k in MA_SEEN)           # chips
    assert {(True, False), (False, True), (False, False)} <= {
        (k[1], k[2]) for k in MA_SEEN if k[0] == "add"}
    assert any(k[0] == "add" and k[3] for k in MA_SEEN)             # draft steps
    assert {True, False} <= {k[4] for k in MA_SEEN if k[0] == "add"}


# ---- export (section 12): the export text of a cache --------------------------------------

EXP_TASKS = ["t%016x" % n for n in range(0x300, 0x318)]
EXP_STEPS = ["s%016x" % n for n in range(0x400, 0x420)]
EXP_TITLES = ["Walk", "Buy milk, eggs", 'Say "hi"', '"', ",", "a\nb", "a\rb", "=SUM(A1)",
              "-5 min", "\u00e9t\u00e9 \U0001f600", "x" * 200, "Plan tomorrow", "a\u0000b"]
EXP_TIMES = [0, 1, 999, 1000, 59_999, 86_399_999, 86_400_000, 951_782_400_000, 1_797_116_709_234,
             253_402_300_799_999, 253_402_300_800_000, 2 ** 53 - 1]
EXP_DAYS = ["1970-01-01", "2026-12-12", "2026-12-13", "2027-01-15", "2028-02-29", "9999-12-31"]


def _exp_writes(rng):
    """A random state: tasks on days, on the To-do list, done, deleted or without a title; steps,
    some of a missing or invisible task; segments, some of other ids."""
    writes = []
    tasks = rng.sample(EXP_TASKS, rng.randrange(0, 12))
    for t in tasks:
        if rng.random() < 0.9:
            writes.append((t, "title", "" if rng.random() < 0.08 else rng.choice(EXP_TITLES)))
        if rng.random() < 0.8:
            writes.append((t, "created", rng.choice(EXP_TIMES + [rng.randrange(0, 2 ** 53)])))
        if rng.random() < 0.5:
            writes.append((t, "icon", rng.choice(items.ICONS)))
        if rng.random() < 0.6:
            writes.append((t, "prio", rng.randrange(0, 4)))
        if rng.random() < 0.7:
            start = rng.choice([None, None, 0, 545, 719, 720, 1080, 1439])
            part = items.part_of(start) if start is not None else rng.randrange(0, 4)
            writes.append((t, "place", {"day": rng.choice(EXP_DAYS[:4] if rng.random() < 0.8
                                                            else EXP_DAYS),
                                        "part": part, "start": start,
                                        "at": rng.choice([0, 1, 2, 5, 2 ** 53 - 1])}))
        if rng.random() < 0.5:
            writes.append((t, "pos", rng.choice([0, 0, 1, 2, 7, 2 ** 53 - 1])))
        if rng.random() < 0.6:
            writes.append((t, "len", rng.choice([0, 1, 5, 60, 90, 1440])))
        if rng.random() < 0.4:
            writes.append((t, "done", rng.choice(EXP_TIMES)))
        if rng.random() < 0.08:
            writes.append((t, "deleted", True))
    others = tasks + ["t%016x" % 0x3ff, "x", ""]
    for st in rng.sample(EXP_STEPS, rng.randrange(0, 10)):
        writes.append((st, "task", rng.choice(others) if others else "x"))
        writes.append((st, "title", "" if rng.random() < 0.08 else rng.choice(EXP_TITLES)))
        if rng.random() < 0.5:
            writes.append((st, "icon", rng.choice(items.ICONS)))
        if rng.random() < 0.6:
            writes.append((st, "pos", rng.choice([0, 0, 1, 2, 3])))
        if rng.random() < 0.4:
            writes.append((st, "done", True))
        if rng.random() < 0.05:
            writes.append((st, "deleted", True))
    for k in range(rng.randrange(0, 6)):
        start = rng.choice([0, 1000, 60_000, 3_600_000, 1_797_116_709_234])
        writes.append(("g%016x" % (0x500 + k), "seg",
                       {"task": rng.choice(others) if others else "x", "by": "0123456789abcdef",
                        "start": start, "end": start + rng.choice([1, 59_999, 60_000, 5_400_000])}))
    return writes


@generator("export")
def gen_export(rows):
    """export LINES TEXT: LINES (hex joined by ';', "-" none) are the lines of one log in the
    folder; TEXT the export text of 12.2 (reference/export.py) once they are read."""
    for number in range(300):
        rng = random.Random(12000 + number)
        lines = _m4_lines(_exp_writes(rng))
        inst = Install(EFF_ID, FakeClock(W3_NOW), FakeRandom(number))
        for ln in lines:
            assert inst.apply_line(ln)
        rows.append(("export", ";".join(ln.hex() for ln in lines) or "-",
                     inst.export_text().encode("utf-8").hex()))
    for t in EXP_TIMES:
        from harness.reference.export import utc_text
        rows.append(("utc", str(t), utc_text(t).encode().hex()))
    for f in ["", "a", ",", '"', '""', "a,b", 'x"y', "\r", "\n", "a\r\nb", " lead", "=1+2",
              "\u00e9,\"\U0001f600\""]:
        from harness.reference.export import quote
        b = f.encode("utf-8")
        rows.append(("field", hx(b), quote(f).encode("utf-8").hex() or "-"))

def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    out = argv[1]
    os.makedirs(out, exist_ok=True)
    wanted = argv[2:] or sorted(GENERATORS)
    # Each generator seeds its own random source, so they run apart: on every core where the
    # system can fork (the C checks wait for these files; one after another they took two minutes
    # of the core job), one after another elsewhere (Windows).  Longest first, from earlier runs.
    import multiprocessing
    jobs = min(len(wanted), os.cpu_count() or 1)
    if jobs > 1 and "fork" in multiprocessing.get_all_start_methods():
        order = sorted(wanted, key=lambda m: -_SLOW.get(m, 0))
        with multiprocessing.get_context("fork").Pool(jobs) as pool:
            for _ in pool.imap_unordered(_write, [(out, m) for m in order]):
                pass
    else:
        for module in wanted:
            _write((out, module))
    return 0


# Seconds each slow generator took (2026-12-13, one core): the order in which they start.
_SLOW = {"api_ui_sug": 11, "actions": 6, "api_ui": 3, "screen": 3, "lists": 3, "api_ui_ma": 2}


def _write(job):
    out, module = job
    rows = []
    GENERATORS[module](rows)
    path = os.path.join(out, module + ".tsv")
    with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as f:
        f.write("# generated by harness/vectors/gen.py; do not edit\n")
        for row in rows:
            for field in row:
                if "\t" in field or "\n" in field:
                    # Not SystemExit: a worker of the pool would die without telling the pool.
                    raise ValueError(f"{module}: a field holds a tab or newline: {field!r}")
            f.write("\t".join(row) + "\n")
    os.replace(path + ".tmp", path)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
