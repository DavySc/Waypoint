"""The large folder of the perf bench (docs/PERF.md): five years of one person's
planning on three devices, as the logs Waypoint would have written.

    python -I tools/bench/gen.py OUT_DIR [--tasks 20000] [--seed 1]

Writes OUT_DIR/folder/ (the shared folder: one log per device and Syncthing
conflict copies), OUT_DIR/extra.log (100 more lines of device B, appended by
the bench for its "100 new lines" pass), and OUT_DIR/folder.json (the install
id the bench runs as, "now", and counts).  Same seed, same bytes.

The shape follows spec/SPEC.md sections 1 to 6: each task is created on a day
(3.2), most get a length, an icon, some a priority (3.3), steps (3.8), a start
time (3.7) or a move (3.6), timer segments and run writes (6.2), and most are
ticked (3.4); a few are renamed, unticked or deleted.  Lines are written as
1.12 step 4 writes them (harness/reference/line.py write_line), each device in
its own hybrid clock (1.11).  Nothing here is a check: it is input.
"""
import argparse
import datetime as dt
import json
import os
import random
import sys
import zlib

DEVICES = ["a1b2c3d4e5f60718", "b2c3d4e5f6071829", "c3d4e5f60718293a"]
# Share of edits per device: the work PC, the phone, an old laptop.
WEIGHTS = [0.5, 0.42, 0.08]
ICONS = ["code", "cards", "ask", "run", "home", "mail", "phone", "shop", "book", "health", "people"]
WORDS = ("plan write call email review fix read buy clean cook pay book check send update "
         "draft meet walk gym doctor groceries invoice report slides budget garden car "
         "bank tax dentist laundry kids school project design notes backup photos train "
         "trip gift birthday tickets insurance renew form letter").split()
DAY_MS = 86_400_000
NOW = dt.datetime(2026, 12, 12, 12, 0, tzinfo=dt.timezone.utc)
NOW_MS = int(NOW.timestamp() * 1000)
YEARS = 5


def crc32(b):
    return zlib.crc32(b) & 0xFFFFFFFF


def jstr(s):
    return json.dumps(s, ensure_ascii=False)


def jval(v):
    if v is None:
        return "null"
    if v is True:
        return "true"
    if v is False:
        return "false"
    if isinstance(v, int):
        return str(v)
    if isinstance(v, str):
        return jstr(v)
    if isinstance(v, list):
        return "[" + ",".join(jval(x) for x in v) + "]"
    # Objects in the member order of section 2 (the caller builds them in that order).
    return "{" + ",".join(jstr(k) + ":" + jval(x) for k, x in v.items()) + "}"


def line(l, c, d, writes):
    w = ",".join("[%s,%s,%s]" % (jstr(i), jstr(f), jval(v)) for i, f, v in writes)
    j = ('{"l":%d,"c":%d,"d":%s,"w":[%s]}' % (l, c, jstr(d), w)).encode("utf-8")
    return b"%08x %s\n" % (crc32(j), j)


def part_of(start):
    return 1 if start < 720 else 2 if start < 1080 else 3


class Gen:
    def __init__(self, seed, tasks):
        self.r = random.Random(seed)
        self.n_tasks = tasks
        self.edits = []  # (ms, device index, writes)
        self.ids = set()

    def new_id(self, kind):
        while True:
            i = kind + "%016x" % self.r.getrandbits(64)
            if i not in self.ids:
                self.ids.add(i)
                return i

    def device(self):
        return self.r.choices(range(3), WEIGHTS)[0]

    def title(self):
        n = self.r.randint(1, 4)
        return " ".join(self.r.choice(WORDS) for _ in range(n)).capitalize()

    def edit(self, ms, writes, dev=None):
        self.edits.append((ms, self.device() if dev is None else dev, writes))

    def task(self, created):
        r = self.r
        t = self.new_id("t")
        day_ms = created + r.choice([0, 0, 0, DAY_MS, DAY_MS, 2 * DAY_MS, 7 * DAY_MS])
        day = dt.datetime.fromtimestamp(day_ms / 1000, dt.timezone.utc).strftime("%Y-%m-%d")
        part = r.choice([0, 1, 1, 2, 2, 3])
        on_todo = r.random() < 0.15
        w = [(t, "created", created), (t, "title", self.title())]
        if not on_todo:
            w.append((t, "place", {"day": day, "part": part, "start": None, "at": created}))
        self.edit(created, w)
        ms = created
        if r.random() < 0.4:
            ms += r.randint(1000, 60000)
            self.edit(ms, [(t, "icon", r.choice(ICONS))])
        if on_todo and r.random() < 0.5:
            ms += r.randint(1000, 60000)
            self.edit(ms, [(t, "prio", r.randint(1, 3))])
        for _ in range(r.choice([0, 1, 1, 2, 3])):
            ms += r.randint(1000, 60000)
            self.edit(ms, [(t, "len", r.choice([5, 10, 15, 20, 30, 45, 60, 90, 120]))])
        steps = []
        if r.random() < 0.6:
            for k in range(r.randint(1, 8)):
                s = self.new_id("s")
                steps.append(s)
                ms += r.randint(1000, 30000)
                self.edit(ms, [(s, "task", t), (s, "title", self.title()), (s, "pos", k + 1)])
                if r.random() < 0.2:
                    ms += r.randint(1000, 30000)
                    self.edit(ms, [(s, "icon", r.choice(ICONS))])
        if r.random() < 0.1:
            ms += r.randint(10000, 600000)
            self.edit(ms, [(t, "title", self.title())])
        place_day = day
        if not on_todo and r.random() < 0.45:
            # Moved once to three times (3.6, 5.6).
            for _ in range(r.randint(1, 3)):
                ms += r.randint(60000, DAY_MS)
                d2 = dt.datetime.fromtimestamp((ms + r.randint(0, 3) * DAY_MS) / 1000,
                                               dt.timezone.utc).strftime("%Y-%m-%d")
                place_day = d2
                part = r.choice([0, 1, 2, 3])
                self.edit(ms, [(t, "place", {"day": d2, "part": part, "start": None, "at": ms}),
                               (t, "pos", 0)])
        if not on_todo and r.random() < 0.3:
            start = r.randint(6 * 60, 21 * 60)
            ms += r.randint(1000, 600000)
            self.edit(ms, [(t, "place", {"day": place_day, "part": part_of(start),
                                         "start": start, "at": created})])
        if r.random() < 0.08:
            ms += r.randint(1000, 600000)
            self.edit(ms, [(t, "deleted", True)])
            return ms
        # Work on it: the timer (6.2), steps ticked, the task ticked.
        if ms > NOW_MS - DAY_MS:
            return ms  # today's and future tasks stay open
        dev = self.device()
        for _ in range(r.choice([0, 0, 1, 1, 2, 3])):
            ms += r.randint(600000, 4 * 3600000)
            run = "r" + DEVICES[dev]
            self.edit(ms, [(run, "run", {"task": t, "start": ms})], dev)
            end = ms + r.randint(5, 120) * 60000
            g = self.new_id("g")
            self.edit(end, [(g, "seg", {"task": t, "by": DEVICES[dev], "start": ms, "end": end}),
                            (run, "run", None)], dev)
            ms = end
        for s in steps:
            if r.random() < 0.85:
                ms += r.randint(1000, 600000)
                self.edit(ms, [(s, "done", True)])
            elif r.random() < 0.3:
                ms += r.randint(1000, 600000)
                self.edit(ms, [(s, "deleted", True)])
        if r.random() < 0.88:
            ms += r.randint(1000, 3600000)
            self.edit(ms, [(t, "done", ms)])
            if r.random() < 0.04:
                ms += r.randint(1000, 600000)
                self.edit(ms, [(t, "done", None)])
                ms += r.randint(1000, 600000)
                self.edit(ms, [(t, "done", ms)])
        return ms

    def run(self):
        r = self.r
        start = NOW_MS - YEARS * 365 * DAY_MS
        span = NOW_MS - start
        for k in range(self.n_tasks):
            # Evenly over the five years, with a few tasks for the coming two weeks.
            created = start + int(span * (k + r.random()) / self.n_tasks)
            created = min(created, NOW_MS - 3600000)
            self.task(created)
        for k in range(1, 30):
            budget = [r.choice([240, 360, 420, 480, 540]) for _ in range(7)]
            self.edit(start + k * span // 30, [("settings", "budget", budget)])
        self.edits.sort(key=lambda e: e[0])


def hlc_lines(edits, dev_index):
    """The lines of one device in the order it wrote them, with 1.11/1.12 stamps:
    l = max(now, L), c counts within one l.  (Its L also follows the edits it has
    read from other devices; that only raises l, so this is the same shape.)"""
    out = []
    l = c = 0
    for ms, dev, writes in edits:
        if dev != dev_index:
            continue
        if ms > l:
            l, c = ms, 0
        else:
            c += 1
        out.append(line(l, c, DEVICES[dev], writes))
    return out


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument("out")
    p.add_argument("--tasks", type=int, default=20000)
    p.add_argument("--seed", type=int, default=1)
    a = p.parse_args(argv)
    g = Gen(a.seed, a.tasks)
    g.run()
    folder = os.path.join(a.out, "folder")
    os.makedirs(folder, exist_ok=True)
    for f in os.listdir(folder):
        os.remove(os.path.join(folder, f))
    counts = {}
    total = 0
    r = random.Random(a.seed + 1)
    for i, d in enumerate(DEVICES):
        lines = hlc_lines(g.edits, i)
        extra = []
        if i == 1:
            # 100 more lines of device B, stamped after everything: the bench appends them.
            last = max(e[0] for e in g.edits)
            t = g.new_id("t")
            extra.append(line(last + 1000, 0, d, [(t, "created", last + 1000),
                                                  (t, "title", "New from the phone")]))
            for k in range(99):
                tid = "t%016x" % r.getrandbits(64) if k % 3 else t
                extra.append(line(last + 2000 + k * 10, 0, d, [(tid, "len", 5 + k % 50)]))
            with open(os.path.join(a.out, "extra.log"), "wb") as f:
                f.writelines(extra)
        with open(os.path.join(folder, d + ".log"), "wb") as f:
            f.writelines(lines)
        counts[d] = len(lines)
        total += len(lines)
        if i > 0:
            # Syncthing conflict copies: the file as another device had it at some point,
            # plus lines of its own that the other version did not keep.
            for k in range(2 if i == 1 else 1):
                cut = r.randint(len(lines) // 4, len(lines) * 3 // 4)
                ms = int(lines[cut].split(b'"l":')[1].split(b",")[0])
                stamp = dt.datetime.fromtimestamp(ms / 1000, dt.timezone.utc).strftime("%Y%m%d-%H%M%S")
                own = []
                for j in range(40):
                    t = g.new_id("t")
                    own.append(line(ms + j, 1, d, [(t, "created", ms + j), (t, "title", "Lost " + str(j))]))
                name = "%s.sync-conflict-%s-%s.log" % (d, stamp, "ABCDEFG"[k:k + 7].ljust(7, "X"))
                with open(os.path.join(folder, name), "wb") as f:
                    f.writelines(lines[:cut] + own)
                counts[name] = cut + len(own)
                total += cut + len(own)
    meta = {"install": DEVICES[0], "now_ms": NOW_MS, "tasks": a.tasks, "seed": a.seed,
            "lines": counts, "total_lines": total,
            "bytes": sum(os.path.getsize(os.path.join(folder, f)) for f in os.listdir(folder))}
    with open(os.path.join(a.out, "folder.json"), "w") as f:
        json.dump(meta, f, indent=1)
    print("%d lines in %d logs, %.1f MB" % (total, len(counts), meta["bytes"] / 1e6))


if __name__ == "__main__":
    main(sys.argv[1:])
