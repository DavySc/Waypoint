"""Writes harness/golden/golden.tsv: golden log folders and the cache each
one must give (HARNESS.md layer 6, docs/PLAN.md row 2.14).

Each case is a folder of logs (raw bytes) that the reference, reference/
storage.py App, starts on and reads (1.7), then what it holds: the cache's
entries, the pos and head of every log, N, the effective value of probed
fields (1.6), (L, C) (1.11), the stamp of a new edit (1.12 step 3) and what
Settings shows (1.9, 1.14).  harness/ctests/golden_test.c puts the same
folder on the C fakes, starts the core and compares, without Python (so
also on Wine and the emulator: harness/vectors/gen.py copies the file next
to the other vectors).

    python3 -I harness/golden/make.py [OUT]     (default: harness/golden/golden.tsv)

Deterministic: the same bytes on every run.  The file is committed;
harness/tests/test_golden_data.py checks that it is what this writes.
A new case goes at the end of CASES (TEST-11).

Rows (hex of bytes, "-" for none, as vec.h):
  golden NAME          a case starts
  clock MS             the device clock
  id HEX16             the install id (stored before the start)
  file NAME HEX        a file in the folder before the start
  x damaged N          N of 1.9
  x banner 0|1         "Folder unavailable" (1.10)
  x clock 0|1          "A device clock looks wrong" (1.14)
  x newest L C         (L, C) of 1.11
  x next L C | x next refused    the stamp of a new edit now (1.12 step 3)
  x entry ITEM FIELD L C D VALUE (hex of item, field, the value as the cache keeps it)
  x log NAME POS HEAD  the cache's record of a log (1.7)
  x value ITEM FIELD VALUE       the effective value (1.6), JSON text in hex
  end
"""
import os
import random
import sys

ROOT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
sys.path.insert(0, ROOT_DIR)

from harness.fakes.interfaces import (  # noqa: E402
    FakeClock, FakeDisk, FakeFolder, FakePrivateStorage, FakeRandom)
from harness.reference import items, storage  # noqa: E402
from harness.reference.line import crc32, value_text, write_line  # noqa: E402
from harness.reference.merge import next_stamp  # noqa: E402

ROOT = "/private/logs"
ME = "00000000000000aa"
B = "00000000000000bb"
C = "00000000000000cc"
D = "00000000000000dd"
T = 1_800_000_000_000
LIMIT = 2 ** 53 - 1
T1, T2, T3 = ("t00000000000000%02x" % n for n in (1, 2, 3))

CASES = []


def case(f):
    CASES.append(f)
    return f


def hx(b):
    return b.hex() if b else "-"


def line(l, c, d, *writes):
    return write_line(l, c, d, list(writes))


def raw(j):
    """A line around the JSON text `j` with a correct checksum, however odd."""
    j = j.encode("utf-8") if isinstance(j, str) else j
    return b"%08x %s\n" % (crc32(j), j)


def log(*lines):
    return b"".join(lines)


# ---- the cases ---------------------------------------------------------------

@case
def empty_folder():
    return "an empty folder", T, {}


@case
def own_log_only():
    return "the own log only", T, {ME + ".log": log(
        line(T - 5, 0, ME, (T1, "title", "Mine")),
        line(T - 4, 0, ME, (T1, "len", 30), (T1, "prio", 2)))}


@case
def two_installs_ties():
    # Equal (l, c): the larger d wins; equal stamps with other values.
    return "equal stamps, the install id decides", T, {
        B + ".log": log(line(T - 9, 0, B, (T1, "title", "From B"), (T1, "len", 10))),
        C + ".log": log(line(T - 9, 0, C, (T1, "title", "From C"))),
        D + ".log": log(line(T - 9, 0, D, (T1, "len", 20)),
                        line(T - 9, 0, D, (T1, "len", 25)))}


@case
def counters():
    return "counters break equal l", T, {
        B + ".log": log(line(T - 3, 0, B, (T1, "title", "a")),
                        line(T - 3, 7, B, (T1, "title", "b")),
                        line(T - 3, 6, B, (T1, "title", "c")),
                        line(T - 4, 99, B, (T1, "title", "d")))}


@case
def damaged_lines():
    ok = line(T - 20, 0, B, (T1, "title", "Fine"))
    bad_crc = bytearray(line(T - 19, 0, B, (T1, "title", "Bad")))
    bad_crc[0] ^= 1
    return "damaged lines are counted", T, {B + ".log": log(
        ok, bytes(bad_crc), b"not a line at all\n", b"\n",
        raw(b"\xef\xbb\xbf" + b'{"l":1,"c":0,"d":"%s","w":[["t","f",1]]}' % B.encode()),
        raw(b'{"l":1,"c":0,"d":"%s","w":[["t","f","\xff"]]}' % B.encode()),
        raw('{"l":1,"c":0,"d":"%s","w":[["t","f",1],["t","f",2]]}' % B),
        raw('{"l":-1,"c":0,"d":"%s","w":[["t","f",1]]}' % B),
        raw('{"l":%d,"c":0,"d":"%s","w":[["t","f",1]]}' % (LIMIT + 1, B)),
        raw('{"l":1,"c":0,"d":"%s","w":[]}' % B),
        line(T - 18, 0, B, (T1, "len", 40)))}


@case
def torn_tail():
    full = line(T - 30, 0, B, (T2, "title", "Whole"))
    return "a torn last line is waited for", T, {
        B + ".log": log(line(T - 31, 0, B, (T2, "len", 5)), full[:-1]),
        C + ".log": log(line(T - 31, 1, C, (T2, "len", 6)), full[:25])}


@case
def other_files():
    return "files that are not logs are not read", T, {
        B + ".log": log(line(T - 40, 0, B, (T1, "title", "Kept"))),
        "notes.txt": line(T - 40, 1, B, (T1, "title", "no")),
        B.upper() + ".log": line(T - 40, 2, B, (T1, "title", "no")),
        "00000000000000b.log": line(T - 40, 3, B, (T1, "title", "no")),
        C + ".log.bak": line(T - 40, 4, C, (T1, "title", "no")),
        C + ".LOG": line(T - 40, 5, C, (T1, "title", "no"))}


@case
def unknown_and_disallowed():
    return "unknown fields, items and values that are not allowed", T, {B + ".log": log(
        line(T - 50, 0, B, (T1, "title", "Ok"), (T1, "future", {"a": [1, 2, {"b": None}]})),
        line(T - 49, 0, B, ("x" + "9" * 16, "anything", 1), ("settings", "theme", "dark")),
        line(T - 48, 0, B, (T1, "len", "long"), (T1, "prio", 9), (T1, "deleted", 1),
             (T1, "icon", "nothing"), (T1, "created", -3)),
        line(T - 47, 0, B, (T2, "title", " padded "), (T2, "len", 1442), (T2, "done", "x")),
        line(T - 46, 0, B, ("settings", "budget", [480] * 6), (T3, "place", {"day": "x"})))}


@case
def every_kind_of_value():
    return "values of every JSON type", T, {B + ".log": log(
        line(T - 60, 0, B, (T1, "title", "Café \U0001F600 \"q\" \\ / \u0001"), (T1, "len", 90)),
        line(T - 59, 0, B, ("settings", "budget", [480, 0, 1441, 60, 5, 6, 7]),
             (T1, "done", None), (T1, "deleted", True)),
        line(T - 58, 0, B, (T2, "place", {"day": "2026-12-07", "part": 1, "start": None, "at": T - 70}),
             (T2, "kept", 45)),
        raw('{"l":%d,"c":0,"d":"%s","w":[["%s","len",1.0],["%s","prio",-0],["%s","extra",1e400]]}'
            % (T - 57, B, T3, T3, T3)),
        raw(' {"w":[["%s","title","\\ud83d\\ude00 \\u00e9"]] ,"d":"%s", "c":0,"l":%d,"future":[]}\t'
            % (T3, B, T - 56)))}


@case
def clock_ahead_just_enough():
    return "L 600000 ahead of the clock: no warning", T, {
        B + ".log": log(line(T + 600000, 0, B, (T1, "title", "Ahead")))}


@case
def clock_wrong():
    return "L 600001 ahead of the clock: the warning", T, {
        B + ".log": log(line(T + 600001, 3, B, (T1, "title", "Far ahead")))}


@case
def clock_wrong_own_log():
    # The own log counts as much as any other.
    return "the own log ahead of the clock", T, {
        ME + ".log": log(line(T + 5_000_000, 0, ME, (T1, "len", 15)))}


@case
def clock_back():
    return "the clock far behind the entries", 1000, {
        B + ".log": log(line(T, 0, B, (T1, "title", "Future")))}


@case
def limit_counters():
    return "counters at 2^53 - 1", T, {B + ".log": log(
        line(LIMIT, 0, B, (T1, "title", "Last l")),
        line(LIMIT - 1, LIMIT, B, (T2, "title", "Last c")))}


@case
def limit_counter_refused():
    return "a new edit that would pass 2^53 - 1 is refused", T, {B + ".log": log(
        line(LIMIT, LIMIT, B, (T1, "title", "End of time")))}


@case
def many_lines():
    """About 600 lines over four logs, some damaged, in a fixed random order."""
    rng = random.Random(214)
    ids = [ME, B, C, D]
    tasks = [T1, T2, T3, "t00000000000000a4", "s00000000000000b5", "settings"]
    fields = {"t": ["title", "len", "prio", "done", "deleted", "kept", "icon", "created", "mystery"],
              "s": ["task", "title", "pos", "done", "deleted"], "settings": ["budget"]}
    values = {"title": ["A", "Buy milk", "x" * 200, "", " a"], "len": [0, 5, 60, 1441, 1442, -1, "x"],
              "prio": [0, 1, 4, 5, None], "done": [None, T - 100, True, False],
              "deleted": [True, False, 0], "kept": [0, 30, 1441], "icon": ["task", "?"],
              "created": [0, T - 1000], "mystery": [1, [2], {"k": "v"}], "task": [T1, "zz", 5],
              "pos": [0, 7], "budget": [[480] * 7, [0] * 7, [1] * 3]}
    files = {}
    for d in ids:
        data = b""
        for i in range(150):
            item = rng.choice(tasks)
            kind = "settings" if item == "settings" else item[0]
            picked = rng.sample(fields[kind], rng.randint(1, min(3, len(fields[kind]))))
            writes = [(item, f, rng.choice(values.get(f, [1]))) for f in picked]
            l = T - rng.randint(0, 300)
            c = rng.randint(0, 4) if rng.random() < 0.4 else 0
            one = line(l, c, d, *writes)
            roll = rng.random()
            if roll < 0.04:
                one = one[:5] + bytes([one[5] ^ 4]) + one[6:]
            elif roll < 0.07:
                one = b"junk " * rng.randint(1, 3) + b"\n"
            data += one
        files[d + ".log"] = data
    return "600 lines of four installs", T, files


@case
def long_line():
    return "a long line and a long value", T, {B + ".log": log(
        line(T - 70, 0, B, (T1, "title", "t" * 200), (T1, "future", ["z" * 1000] * 20)),
        line(T - 69, 0, B, (T2, "future", "y" * 100_000)))}


# ---- run the reference ----------------------------------------------------------

PROBES = [(T1, f) for f in ("title", "created", "icon", "prio", "place", "len", "done", "kept",
                            "deleted")] + [
    (T2, "title"), (T2, "len"), (T2, "place"), (T2, "done"), (T2, "kept"), (T3, "place"),
    (T3, "len"), ("t00000000000000a4", "len"), ("settings", "budget"),
    ("s00000000000000b5", "task"), ("s00000000000000b5", "title"), ("s00000000000000b5", "pos"),
    ("s00000000000000b5", "done"), ("s00000000000000b5", "deleted"),
    ("g00000000000000b5", "seg"), ("r00000000000000b5", "run")]


def run(name, now, files, rows):
    clock = FakeClock(now_ms=now)
    private = FakePrivateStorage()
    disk = FakeDisk()
    folder = FakeFolder()
    for fname, data in files.items():
        folder.deliver(fname, data)
    disk.folders[ROOT] = folder
    private.put("install id", ME.encode())
    app = storage.App(clock, FakeRandom(1), private, disk)
    assert app.exit is None and not app.unavailable, name
    rows.append(("golden", name))
    rows.append(("clock", str(now)))
    rows.append(("id", ME))
    for fname in sorted(files):
        rows.append(("file", fname, hx(files[fname])))
    x = lambda *f: rows.append(("x",) + tuple(str(v) for v in f))   # noqa: E731
    x("damaged", app.store.damaged)
    x("banner", int(app.unavailable))
    x("clock", int(app.clock_warning() is not None))
    big_l, big_c = app.newest_lc()
    x("newest", big_l, big_c)
    nxt = next_stamp(app.cache(), app.now(), ME)
    x(*(("next", nxt[0], nxt[1]) if nxt else ("next", "refused")))
    cache = app.cache()
    for (item, field), (e, w) in sorted(cache.items()):
        x("entry", hx(item.encode()), hx(field.encode()), e.l, e.c, e.d, hx(w.value_bytes))
    for lname, (pos, head) in sorted(app.store.logs.items()):
        x("log", lname, pos, head)
    probes = sorted(set(PROBES) | {k for k in cache if items.kind_of(k[0])
                                   and k[1] in items.FIELDS[items.kind_of(k[0])]})
    for item, field in probes:
        got = cache.get((item, field))
        if got is not None and items.allowed(item, field, got[1].value) \
                and got[1].value_bytes != value_text(got[1].value).encode():
            # The cache keeps the value as it appeared in the line (1.5); whether the
            # effective value is given back as that text or re-written is the core's
            # business (wp_test_value says "JSON text"): probe only values that are the same.
            continue
        x("value", hx(item.encode()), hx(field.encode()), hx(value_text(app.value(item, field)).encode()))
    rows.append(("end",))


def generate():
    rows = []
    names = set()
    for f in CASES:
        name, now, files = f()
        assert name not in names, name
        names.add(name)
        run(name, now, files, rows)
    return rows


def render(rows):
    out = ["# generated by harness/golden/make.py; do not edit\n"]
    for row in rows:
        for field in row:
            assert "\t" not in field and "\n" not in field, field
        out.append("\t".join(row) + "\n")
    return "".join(out)


def main(argv):
    path = argv[1] if len(argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                                      "golden.tsv")
    text = render(generate())
    with open(path + ".tmp", "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    os.replace(path + ".tmp", path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
