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

from harness.reference import fields, items  # noqa: E402
from harness.reference import line as ref_line  # noqa: E402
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
