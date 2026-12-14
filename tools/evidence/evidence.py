#!/usr/bin/env python3
"""The gate report: what was tested, how thoroughly, built from machine outputs only (docs/PLAN.md
H17, "Quality evidence").

    evidence.py facts OUT.json                       toolchain versions and the commit
    evidence.py coverage --layer L --profdata P --out OUT.json.gz BINARY...
                                                     llvm-cov export of one layer's profile
    evidence.py build RAW OUTDIR                     RAW/... -> OUTDIR/report.json, report.html
    evidence.py verify RAW OUTDIR                    rebuild from RAW, compare with OUTDIR

RAW is the folder of raw outputs CI uploads (every file optional; a missing one is reported, never
guessed):

    facts.json                 written by `facts` in the report job
    jobs.json                  the GitHub API's list of the jobs of the harness run for the commit
    results/<job>/*.xml        JUnit XML of ctest and pytest, one folder per CI job
    coverage/<layer>.json.gz   `coverage` output: c (the C checks), replay (layer 2), compare
                               (layer 3), sim (layer 4), golden (layer 6), all (every profile)
    fuzz/<target>.log          libFuzzer's output of one timed run (-print_final_stats=1)
    mutation/<anything>.json   Mull's Elements report (mutation-testing-elements schema)
    drift.json                 tools/evidence/check_drift.py --json

No model writes or edits the report: `build` is a pure function of RAW and of the files of the
repository at the commit (SPEC.md, the reviewed lists), and `verify` proves it by running it again.
Every raw input is listed with its SHA-256 (the "Integrity" section), so a report and the raw
outputs it claims to come from can be checked against each other by anyone with the artifacts.
"""
from __future__ import annotations

import argparse
import fnmatch
import gzip
import hashlib
import html
import importlib.util
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REPORT_VERSION = 1
# The raw inputs a full report has; the report lists the ones it was built without.
EXPECTED = ["facts.json", "jobs.json", "results/", "coverage/all.json.gz", "fuzz/", "mutation/",
            "drift.json", "perf/bench.json"]

LAYERS = [
    ("c", "C checks (harness/ctests, H4)"),
    ("replay", "Layer 2: model replays on the core"),
    ("compare", "Layer 3: random comparison with the reference"),
    ("sim", "Layer 4: seeded simulator on the core"),
    ("golden", "Layer 6: golden lines"),
    ("all", "All layers together"),
]

# How to run a CI job again on your own machine, by the name of its results folder.
RERUN = [
    ("core-*", "cmake -S . -B build/{cc} -DCMAKE_C_COMPILER={cc} -DWAYPOINT_SANITIZE=ON && "
               "cmake --build build/{cc} -j 4 && ctest --test-dir build/{cc} --output-on-failure"),
    ("selftest-fast", "TLA_JAR=tla2tools.jar python -m pytest -q -n auto -m 'not slow' harness/tests"),
    ("selftest-slow-*", "TLA_JAR=tla2tools.jar WAYPOINT_SHARD={shard} python -m pytest -q -n auto "
                        "-m slow harness/tests"),
    ("core-python-*", "cmake -S . -B build/shared -DWAYPOINT_SHARED=ON && cmake --build build/shared && "
                      "TLA_JAR=tla2tools.jar WAYPOINT_CORE_LIB=$PWD/build/shared/core/libwaypoint.so "
                      "python -m pytest -q -n auto $(sed -e 's/#.*//' "
                      "harness/build_checks/core_pytests.txt)"),
    ("windows-wine", "cmake -S . -B build/mingw -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake && "
                     "cmake --build build/mingw && ctest --test-dir build/mingw"),
    ("windows-msvc", "cmake -S . -B build/msvc && cmake --build build/msvc --config Debug && "
                     "ctest --test-dir build/msvc -C Debug"),
    ("coverage-*", "see .github/workflows/evidence.yml, job coverage (clang 18, -DWAYPOINT_COVERAGE=ON)"),
    ("fuzz-*", "cmake -S . -B build/fuzz -DCMAKE_C_COMPILER=clang -DWAYPOINT_SANITIZE=ON "
               "-DWAYPOINT_FUZZ=ON && cmake --build build/fuzz && "
               "build/fuzz/harness/fuzz/fuzz_<t> -max_total_time=300 harness/fuzz/corpus/<t>"),
]

# Which jobs run with which sanitizers (.github/workflows/*.yml); the report says whether each ran
# and passed in this run.
SANITIZED = [
    ("core-gcc", "gcc", "AddressSanitizer, UndefinedBehaviorSanitizer"),
    ("core-clang", "clang", "AddressSanitizer, UndefinedBehaviorSanitizer"),
    ("fuzz-line", "clang", "AddressSanitizer, UndefinedBehaviorSanitizer, libFuzzer"),
    ("fuzz-values", "clang", "AddressSanitizer, UndefinedBehaviorSanitizer, libFuzzer"),
]

# Files that are run against an implementation but are not test modules themselves: the test
# modules that drive them (for a rule's "did its checks pass in this run").
DRIVEN_BY = {
    "harness/replay/": ["harness/tests/test_replay.py", "harness/tests/test_timer_driver.py"],
    "harness/compare/": ["harness/tests/test_compare.py", "harness/tests/test_compare_core.py"],
    "harness/sim/": ["harness/tests/test_sim.py", "harness/tests/test_sim_core.py"],
}


# ---------------------------------------------------------------------------------------------
# Small helpers


def sha256(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 16), b""):
            h.update(block)
    return h.hexdigest()


def read_json(path: str):
    opener = gzip.open if path.endswith(".gz") else open
    with opener(path, "rt", encoding="utf-8") as f:
        return json.load(f)


def rel_core(path: str) -> str | None:
    """core/src/x.c for any absolute or relative path of a core source, else None."""
    p = path.replace("\\", "/")
    i = p.rfind("core/src/")
    return p[i:] if i >= 0 else None


def pct(covered: int, count: int) -> float | None:
    return None if count == 0 else round(100.0 * covered / count, 2)


def run(cmd: list[str]) -> str:
    try:
        out = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        lines = [ln for ln in (out.stdout + out.stderr).splitlines()
                 if ln.strip() and not ln.startswith("Picked up")]
        return lines[0].strip() if lines else ""
    except (OSError, subprocess.SubprocessError):
        return ""


def read_tsv(path: str) -> list[list[str]]:
    if not os.path.exists(path):
        return []
    with open(path, encoding="utf-8") as f:
        return [ln.rstrip("\n").split("\t") for ln in f if ln.strip() and not ln.startswith("#")]


# ---------------------------------------------------------------------------------------------
# facts, coverage: run in CI to make raw inputs


TOOLS = [
    ("gcc", ["gcc", "--version"]),
    ("clang", ["clang", "--version"]),
    ("clang-18", ["clang-18", "--version"]),
    ("llvm-cov-18", ["llvm-cov-18", "--version"]),
    ("cmake", ["cmake", "--version"]),
    ("python", [sys.executable, "--version"]),
    ("java", ["java", "-version"]),
    ("mingw-gcc", ["x86_64-w64-mingw32-gcc", "--version"]),
    ("wine", ["wine64", "--version"]),
]


def cmd_facts(args) -> int:
    facts = {
        "commit": os.environ.get("GITHUB_SHA") or run(["git", "-C", REPO, "rev-parse", "HEAD"]),
        "ref": os.environ.get("GITHUB_REF", ""),
        "run": os.environ.get("GITHUB_RUN_ID", ""),
        "runner_image": f"{os.environ.get('ImageOS', '')} {os.environ.get('ImageVersion', '')}".strip(),
        "toolchains": {name: v for name, cmd in TOOLS if (v := run(cmd))},
    }
    try:
        import hypothesis  # noqa: F401  (only for its version)
        facts["toolchains"]["hypothesis"] = hypothesis.__version__
    except ImportError:
        pass
    # Pins the workflows hold (versions of tools that run in jobs other than this one).
    pins = {}
    wf = os.path.join(REPO, ".github", "workflows")
    for name in sorted(os.listdir(wf)) if os.path.isdir(wf) else []:
        with open(os.path.join(wf, name), encoding="utf-8") as f:
            text = f.read()
        for pat, key in [(r"pytest==([\w.]+)", "pytest"), (r"hypothesis==([\w.]+)", "hypothesis"),
                         (r"pytest-xdist==([\w.]+)", "pytest-xdist"),
                         (r"ndk-version: (r\w+)", "ndk"), (r"tlaplus/releases/download/(v[\w.]+)", "tla2tools"),
                         (r"([0-9a-f]{64})  tla2tools.jar", "tla2tools-sha256"),
                         (r"java-version: \"(\d+)\"", "java"), (r"python-version: \"([\d.]+)\"", "python")]:
            for m in re.finditer(pat, text):
                pins.setdefault(key, set()).add(m.group(1))
    facts["pinned_in_workflows"] = {k: sorted(v) for k, v in sorted(pins.items())}
    seeds = os.path.join(REPO, "harness", "tests", "conftest.py")
    if os.path.exists(seeds):
        with open(seeds, encoding="utf-8") as f:
            facts["hypothesis_settings"] = sorted(
                set(m.group(0) for m in re.finditer(r"(derandomize|max_examples|seed)\s*=\s*[\w.]+", f.read())))
    with open(args.out, "w", encoding="utf-8") as f:
        json.dump(facts, f, indent=1, sort_keys=True)
        f.write("\n")
    return 0


def cmd_coverage(args) -> int:
    llvm_cov = os.environ.get("LLVM_COV", "llvm-cov")
    cmd = [llvm_cov, "export", "-instr-profile", args.profdata, args.binaries[0]]
    for b in args.binaries[1:]:
        cmd += ["-object", b]
    out = subprocess.run(cmd, capture_output=True, check=True).stdout
    with open(args.out, "wb") as f:
        # mtime 0: the same export gives the same bytes, so its hash is reproducible.
        with gzip.GzipFile(fileobj=f, mode="wb", mtime=0) as gz:
            gz.write(out)
    return 0


def cmd_uncovered(args) -> int:
    """The outcomes of core/src that no check reaches, in harness/coverage/uncovered.tsv's
    columns plus the line (first), from one llvm-cov export; with --unlisted only those without an
    entry, with --file only those of files whose path contains one of the given texts."""
    export = read_json(args.export)
    cov = coverage_layer(export)
    items = uncovered_items(export, cov["_spans"])
    m = match_uncovered(items, read_tsv(os.path.join(REPO, "harness", "coverage", "uncovered.tsv")))
    for it in items:
        if args.file and not any(f in it["file"] for f in args.file):
            continue
        if args.unlisted and it["reason"] is not None:
            continue
        print("\t".join([str(it["line"]), it["file"], it["function"], it["kind"], it["what"], it["text"],
                         it["reason"] or ""]))
    t = cov["totals"]
    print(f"# lines {pct(*t['lines'])}%, branches {pct(*t['branches'])}%, MC/DC {pct(*t['mcdc'])}%; "
          f"{len(items)} not reached, {m['unlisted']} without an entry, {len(m['stale_entries'])} entries "
          f"that match nothing", file=sys.stderr)
    for row in m["stale_entries"]:
        print("# matches nothing (delete it, or fix its first five columns): " + "\t".join(row), file=sys.stderr)
    if args.gate and (m["unlisted"] or m["stale_entries"]):
        print("# coverage gate (H19): every outcome of core/src that no check reaches needs a check or a reviewed "
              "entry in harness/coverage/uncovered.tsv; see docs/PLAN.md 'How to read and use it'", file=sys.stderr)
        return 1
    return 0


# ---------------------------------------------------------------------------------------------
# build: the report


def junit_cases(path: str):
    """(name, classname, outcome, message) of every testcase of one JUnit file."""
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as e:
        return [("(unreadable)", os.path.basename(path), "error", str(e))]
    out = []
    for case in root.iter("testcase"):
        outcome, message = "passed", ""
        for tag in ("failure", "error", "skipped"):
            el = case.find(tag)
            if el is not None:
                outcome = {"failure": "failed", "error": "failed", "skipped": "skipped"}[tag]
                message = (el.get("message") or el.text or "").strip().splitlines()[0][:300] \
                    if (el.get("message") or el.text) else ""
                break
        if case.get("status") == "notrun" and outcome == "passed":   # ctest
            outcome = "skipped"
        out.append((case.get("name", ""), case.get("classname", ""), outcome, message))
    return out


def check_count(raw: str, case_name: str) -> int | None:
    """The C checks print '<name>: N checks, M failed' (harness/ctests/vec.h)."""
    m = re.search(r"(\d+) checks, \d+ failed", raw)
    return int(m.group(1)) if m else None


def load_jobs(raw: str, skips: list[list[str]]):
    results = os.path.join(raw, "results")
    jobs = []
    by_module: dict[str, list[str]] = {}   # test module or ctest name -> outcomes
    for job in sorted(os.listdir(results)) if os.path.isdir(results) else []:
        cases = []
        checks = 0
        for name in sorted(os.listdir(os.path.join(results, job))):
            if not name.endswith(".xml"):
                continue
            path = os.path.join(results, job, name)
            cases += junit_cases(path)
            try:
                for case in ET.parse(path).getroot().iter("testcase"):
                    out = case.find("system-out")
                    if out is not None and out.text:
                        checks += check_count(out.text, case.get("name", "")) or 0
            except ET.ParseError:
                pass
        skipped = []
        for name, cls, outcome, message in cases:
            key = cls if cls.startswith("harness.") else name
            by_module.setdefault(key, []).append(outcome)
            if outcome == "skipped":
                reviewed = next((s[2] for s in skips if len(s) >= 3 and fnmatch.fnmatch(job, s[0])
                                 and s[1] in message), None)
                skipped.append({"test": f"{cls}::{name}" if cls and cls != name else name,
                                "message": message, "reviewed": reviewed})
        rerun = next((cmd for pat, cmd in RERUN if fnmatch.fnmatch(job, pat)), "")
        m = re.match(r"core-(\w+)$", job)
        rerun = rerun.replace("{cc}", m.group(1) if m else "gcc")
        m = re.match(r"selftest-slow-(\d+)-(\d+)$", job)
        rerun = rerun.replace("{shard}", f"{m.group(1)}/{m.group(2)}" if m else "i/n")
        jobs.append({
            "job": job,
            "tests": len(cases),
            "passed": sum(1 for c in cases if c[2] == "passed"),
            "failed": sum(1 for c in cases if c[2] == "failed"),
            "skipped": len(skipped),
            "unreviewed_skips": sum(1 for s in skipped if not s["reviewed"]),
            "skips": skipped[:200],
            "c_vector_checks": checks or None,
            "rerun": rerun,
        })
    return jobs, by_module


def module_status(path: str, by_module: dict[str, list[str]]) -> str:
    """passed / failed / skipped / not run, for one check file, over every job of this run."""
    if path.startswith("harness/ctests/") and path.endswith("_test.c"):
        keys = [os.path.basename(path)[:-len("_test.c")]]
    elif path.endswith(".py") and "/tests/" in path:
        keys = [path[:-3].replace("/", ".")]
    else:
        drivers = next((d for p, d in DRIVEN_BY.items() if path.startswith(p)), [])
        keys = [d[:-3].replace("/", ".") for d in drivers]
    # A C check split in parts (harness/ctests/CMakeLists.txt): NAME-1of5 ... are NAME's too.
    keys += [k for k in by_module if any(re.fullmatch(re.escape(m) + r"-\d+of\d+", k) for m in keys)]
    outcomes = [o for k in keys for o in by_module.get(k, [])]
    if not outcomes:
        return "not run"
    if "failed" in outcomes:
        return "failed"
    if "passed" in outcomes:
        return "passed"
    return "skipped"


def load_rule_coverage():
    path = os.path.join(REPO, "harness", "coverage", "rule_coverage.py")
    spec = importlib.util.spec_from_file_location("wp_rule_coverage", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def rules_section(by_module):
    rc = load_rule_coverage()
    with open(os.path.join(REPO, "spec", "SPEC.md"), encoding="utf-8") as f:
        ids = rc.spec_ids(f.read())
    dirs = [os.path.join(REPO, "harness", d) for d in ("tests", "replay", "compare", "sim", "ctests", "fuzz")]
    covered = rc.covered_ids(dirs)
    here = os.path.join(REPO, "harness", "coverage")
    not_testable = rc.exempt_ids(os.path.join(here, "not_testable.txt"))
    reference_only = rc.exempt_ids(os.path.join(here, "reference_only.txt"))
    rules = []
    for rule in ids:
        checks = []
        for p in sorted(set(covered.get(rule, []))):
            rel = os.path.relpath(p, REPO).replace(os.sep, "/")
            checks.append({"file": rel, "against_implementation": rc.against_an_implementation(p, REPO),
                           "status": module_status(rel, by_module)})
        impl = [c for c in checks if c["against_implementation"]]
        if impl and all(c["status"] == "passed" for c in impl):
            verdict = "passed"
        elif any(c["status"] == "failed" for c in impl):
            verdict = "failed"
        elif rule in not_testable:
            verdict = "exempt: not testable"
        elif rule in reference_only and not impl:
            verdict = "exempt: reference only"
        elif impl:
            verdict = "partly run"
        else:
            verdict = "no check"
        rules.append({"id": rule, "verdict": verdict, "checks": checks,
                      "exempt_reason": not_testable.get(rule) or reference_only.get(rule)})
    return rules


def source_text(rel: str, l1: int, c1: int, l2: int, c2: int) -> str:
    path = os.path.join(REPO, rel)
    if not os.path.exists(path):
        return ""
    with open(path, encoding="utf-8", errors="replace") as f:
        lines = f.read().split("\n")
    if l1 < 1 or l2 > len(lines):
        return ""
    if l1 == l2:
        text = lines[l1 - 1][c1 - 1:c2 - 1]
    else:
        text = " ".join([lines[l1 - 1][c1 - 1:]] + lines[l1:l2 - 1] + [lines[l2 - 1][:c2 - 1]])
    return re.sub(r"\s+", " ", text).strip()[:200]


def coverage_layer(export) -> dict:
    """Totals, per file and per function of core/src, and every branch outcome and MC/DC
    condition not reached, from one llvm-cov export."""
    data = export["data"][0]
    files = {}
    tot = {k: [0, 0] for k in ("lines", "branches", "mcdc", "functions", "regions")}
    for f in data["files"]:
        rel = rel_core(f["filename"])
        if not rel or rel in files:
            continue
        s = f["summary"]
        row = {}
        for k in tot:
            count = s.get(k, {}).get("count", 0)
            covered = s.get(k, {}).get("covered", 0)
            row[k] = [covered, count]
            tot[k][0] += covered
            tot[k][1] += count
        files[rel] = row
    functions = {}
    func_spans = {}
    for fn in data["functions"]:
        if not fn.get("regions"):
            continue
        r0 = fn["regions"][0]
        rel = rel_core(fn["filenames"][r0[5]] if r0[5] < len(fn["filenames"]) else fn["filenames"][0])
        if not rel:
            continue
        key = f"{rel}:{fn['name'].split(':')[-1]}"
        regions = [r for r in fn["regions"] if r[7] == 0]   # code regions
        br = fn.get("branches", [])
        mc = fn.get("mcdc_records", [])
        row = functions.setdefault(key, {"regions": [0, 0], "branches": [0, 0], "mcdc": [0, 0], "line": r0[0]})
        row["regions"][0] = max(row["regions"][0], sum(1 for r in regions if r[4] > 0))
        row["regions"][1] = max(row["regions"][1], len(regions))
        row["branches"][0] = max(row["branches"][0], sum((b[4] > 0) + (b[5] > 0) for b in br))
        row["branches"][1] = max(row["branches"][1], 2 * len(br))
        conds = [c for m in mc for c in m[-1]]
        row["mcdc"][0] = max(row["mcdc"][0], sum(1 for c in conds if c))
        row["mcdc"][1] = max(row["mcdc"][1], len(conds))
        func_spans.setdefault(rel, []).append((r0[0], r0[2], key.split(":", 1)[1]))
    return {"totals": tot, "files": dict(sorted(files.items())),
            "functions": dict(sorted(functions.items())), "_spans": func_spans}


def uncovered_items(export, spans) -> list[dict]:
    items = {}
    for f in export["data"][0]["files"]:
        rel = rel_core(f["filename"])
        if not rel:
            continue

        def func(line, rel=rel):
            best = [n for a, b, n in spans.get(rel, []) if a <= line <= b]
            return best[-1] if best else ""

        for b in f.get("branches", []):
            l1, c1, l2, c2, t, fl = b[:6]
            for taken, side in ((t, "true"), (fl, "false")):
                if taken == 0:
                    text = source_text(rel, l1, c1, l2, c2)
                    k = (rel, l1, c1, "branch", side)
                    items[k] = {"file": rel, "line": l1, "col": c1, "function": func(l1),
                                "kind": "branch", "what": f"never {side}", "text": text}
        for m in f.get("mcdc_records", []):
            l1, c1, l2, c2 = m[:4]
            for i, ok in enumerate(m[-1]):
                if not ok:
                    k = (rel, l1, c1, "mcdc", i)
                    items[k] = {"file": rel, "line": l1, "col": c1, "function": func(l1),
                                "kind": "mcdc", "what": f"condition {i + 1} of {len(m[-1])} not shown to "
                                                        f"decide the outcome on its own",
                                "text": source_text(rel, l1, c1, l2, c2)}
    return [items[k] for k in sorted(items, key=lambda k: (k[0], k[1], k[2], k[3], str(k[4])))]


def match_uncovered(items: list[dict], listed: list[list[str]]) -> dict:
    """Matches each uncovered item to a line of harness/coverage/uncovered.tsv:
    file, function, kind (branch/mcdc), what, the condition's source text, reason.  Line numbers
    are not part of the key: they move with every edit above them."""
    table = {}
    for row in listed:
        if len(row) >= 6:
            table[tuple(row[:5])] = row[5]
    used = set()
    for it in items:
        key = (it["file"], it["function"], it["kind"], it["what"], it["text"])
        it["reason"] = table.get(key)
        if it["reason"] is not None:
            used.add(key)
    stale = [list(k) for k in table if k not in used]
    return {"listed": sum(1 for it in items if it["reason"] is not None),
            "unlisted": sum(1 for it in items if it["reason"] is None), "stale_entries": stale}


def fuzz_section(raw: str):
    folder = os.path.join(raw, "fuzz")
    out = []
    for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if not name.endswith(".log"):
            continue
        with open(os.path.join(folder, name), encoding="utf-8", errors="replace") as f:
            text = f.read()
        stats = dict(re.findall(r"stat::(\w+):\s+(\d+)", text))
        done = re.findall(r"#\d+\s+DONE\s+cov: (\d+) ft: \d+ corp: (\d+)/", text)
        secs = re.search(r"Done \d+ runs in (\d+) second", text)
        crashed = bool(re.search(r"ERROR: libFuzzer|SUMMARY: (AddressSanitizer|UndefinedBehavior)|"
                                 r"deadly signal|Test unit written to", text))
        out.append({
            "target": name[:-4],
            "seconds": int(secs.group(1)) if secs else None,
            "executions": int(stats["number_of_executed_units"]) if "number_of_executed_units" in stats else None,
            "new_inputs": int(stats["new_units_added"]) if "new_units_added" in stats else None,
            "corpus_size": int(done[-1][1]) if done else None,
            "edges": int(done[-1][0]) if done else None,
            "crashes": 1 if crashed else 0,
        })
    return out


def mutation_section(raw: str, equivalent: list[list[str]]):
    folder = os.path.join(raw, "mutation")
    mutants = []
    for name in sorted(os.listdir(folder)) if os.path.isdir(folder) else []:
        if not name.endswith(".json"):
            continue
        doc = read_json(os.path.join(folder, name))
        for path, f in sorted(doc.get("files", {}).items()):
            rel = rel_core(path) or path
            for m in f.get("mutants", []):
                loc = m.get("location", {}).get("start", {})
                mutants.append({"file": rel, "line": loc.get("line"), "col": loc.get("column"),
                                "mutator": m.get("mutatorName", ""), "replacement": m.get("replacement", ""),
                                "status": m.get("status", "")})
    if not mutants:
        return None
    seen = {}
    for m in mutants:   # one test binary per C check: a mutant counts as killed if any killed it
        k = (m["file"], m["line"], m["col"], m["mutator"])
        if k not in seen or m["status"] == "Killed":
            seen[k] = m
    eq = {tuple(r[:3]): r[3] for r in equivalent if len(r) >= 4}   # file, function-free key: line text
    survivors = []
    for m in seen.values():
        if m["status"] in ("Survived", "NoCoverage"):
            text = source_text(m["file"], m["line"] or 0, 1, m["line"] or 0, 10000) if m["line"] else ""
            m = dict(m, text=text, reviewed=eq.get((m["file"], m["mutator"], text)))
            survivors.append(m)
    survivors.sort(key=lambda m: (m["file"], m["line"] or 0, m["col"] or 0, m["mutator"]))
    return {"mutants": len(seen), "killed": sum(1 for m in seen.values() if m["status"] == "Killed"),
            "survived": len(survivors), "unreviewed": sum(1 for m in survivors if not m["reviewed"]),
            "survivors": survivors}


def perf_section(raw: str):
    """The perf bench (docs/PERF.md, tools/bench): its passes against tools/bench/budgets.json.
    Measured, not gated: a pass over budget shows as "over", never red (runners' speed varies)."""
    bench_path = os.path.join(raw, "perf", "bench.json")
    if not os.path.exists(bench_path):
        return None
    sys.path.insert(0, os.path.join(REPO, "tools", "bench"))
    try:
        import budget
    finally:
        sys.path.pop(0)
    folder_path = os.path.join(raw, "perf", "folder.json")
    folder = read_json(folder_path) if os.path.exists(folder_path) else {}
    return {"folder": {k: folder.get(k) for k in ("tasks", "total_lines", "bytes")},
            "passes": budget.rows(read_json(bench_path), budget.budgets())}


def build(raw: str) -> dict:
    inputs = {}
    for folder, _, names in os.walk(raw):
        for name in names:
            p = os.path.join(folder, name)
            inputs[os.path.relpath(p, raw).replace(os.sep, "/")] = sha256(p)
    facts_path = os.path.join(raw, "facts.json")
    facts = read_json(facts_path) if os.path.exists(facts_path) else None
    skips = read_tsv(os.path.join(REPO, "harness", "coverage", "skips.tsv"))
    jobs, by_module = load_jobs(raw, skips)
    gh_jobs_path = os.path.join(raw, "jobs.json")
    gh_jobs = None
    if os.path.exists(gh_jobs_path):
        gh_jobs = sorted(({"name": j.get("name"), "conclusion": j.get("conclusion")}
                          for j in read_json(gh_jobs_path).get("jobs", [])), key=lambda j: j["name"] or "")

    layers = {}
    items = []
    spans = {}
    for layer, title in LAYERS:
        p = os.path.join(raw, "coverage", f"{layer}.json.gz")
        if not os.path.exists(p):
            continue
        export = read_json(p)
        cov = coverage_layer(export)
        if layer == "all":
            spans = cov["_spans"]
            items = uncovered_items(export, spans)
        del cov["_spans"]
        if layer != "all":
            del cov["functions"]
        t = cov["totals"]
        cov["title"] = title
        cov["percent"] = {k: pct(*t[k]) for k in ("lines", "branches", "mcdc", "functions")}
        layers[layer] = cov
    uncovered = match_uncovered(items, read_tsv(os.path.join(REPO, "harness", "coverage", "uncovered.tsv")))
    uncovered["items"] = items

    mutation = mutation_section(raw, read_tsv(os.path.join(REPO, "harness", "mutation", "equivalent.tsv")))
    fuzz = fuzz_section(raw)
    drift_path = os.path.join(raw, "drift.json")
    drift = read_json(drift_path) if os.path.exists(drift_path) else None

    job_names = {j["job"]: j for j in jobs}
    fuzz_names = {f"fuzz-{f['target']}": f for f in fuzz}
    sanitizers = []
    for job, cc, what in SANITIZED:
        j = job_names.get(job)
        fz = fuzz_names.get(job)
        if j:
            state = "passed" if j["failed"] == 0 and j["tests"] > 0 else "failed"
        elif fz:
            state = "passed" if fz["crashes"] == 0 else "failed"
        else:
            state = "not in this report"
        sanitizers.append({"job": job, "compiler": cc, "sanitizers": what, "result": state})

    red = []
    for j in jobs:
        if j["failed"]:
            red.append(f"job {j['job']}: {j['failed']} failed")
        if j["unreviewed_skips"]:
            red.append(f"job {j['job']}: {j['unreviewed_skips']} skips not on harness/coverage/skips.tsv (TEST-7)")
    if gh_jobs:
        red += [f"CI job {j['name']}: {j['conclusion']}" for j in gh_jobs
                if j["conclusion"] not in ("success", "skipped")]
    red += [f"fuzz {f['target']}: crash" for f in fuzz if f["crashes"]]
    if "all" in layers:
        # H19 (Davy, 2026-12-09): 100% branch and MC/DC of core/src with reviewed exceptions.
        if uncovered["unlisted"]:
            red.append(f"coverage: {uncovered['unlisted']} outcomes of core/src reached by no check and not on "
                       f"harness/coverage/uncovered.tsv")
        if uncovered["stale_entries"]:
            red.append(f"coverage: {len(uncovered['stale_entries'])} entries of harness/coverage/uncovered.tsv "
                       f"match nothing")
    rules = rules_section(by_module)
    red += [f"rule {r['id']}: {r['verdict']}" for r in rules if r["verdict"] == "failed"]
    if drift and drift.get("failures"):
        red += [f"check drift: {x}" for x in drift["failures"]]

    report = {
        "report_version": REPORT_VERSION,
        "commit": facts.get("commit") if facts else None,
        "build": facts,
        "red": red,
        "rules": rules,
        "jobs": jobs,
        "ci_jobs": gh_jobs,
        "sanitizers": sanitizers,
        "coverage": {"layers": layers, "uncovered": uncovered,
                     "gate": "measured only (docs/PLAN.md H19 turns on the gate)"},
        "mutation": mutation,
        "fuzzing": fuzz,
        "perf": perf_section(raw),
        "model_checking": None,   # H17b: states explored per TLA+ config, replayed steps per adapter
        "check_drift": drift,
        "missing": [want for want in EXPECTED if not any(i == want or i.startswith(want) for i in inputs)],
        "integrity": {"inputs": dict(sorted(inputs.items())),
                      "verify": "python3 tools/evidence/evidence.py verify RAW REPORT_DIR"},
    }
    return report


# ---------------------------------------------------------------------------------------------
# HTML


def esc(x) -> str:
    return html.escape("" if x is None else str(x))


def bar(covered_count) -> str:
    c, n = covered_count
    p = pct(c, n)
    if p is None:
        return "<td>-</td>"
    cls = "ok" if c == n else ("warn" if p >= 90 else "bad")
    return f'<td class="{cls}">{p:.1f}% <small>({c}/{n})</small></td>'


def render_html(r: dict) -> str:
    o = io.StringIO()
    w = o.write
    commit = r.get("commit") or "(unknown commit)"
    w("<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\">")
    w(f"<title>Waypoint gate report {esc(commit[:12])}</title><style>"
      "body{font:14px/1.45 system-ui,sans-serif;margin:2rem auto;max-width:1100px;padding:0 1rem;color:#1d1d1f}"
      "table{border-collapse:collapse;margin:.5rem 0 1.5rem;width:100%}td,th{border-bottom:1px solid #ddd;"
      "padding:.25rem .5rem;text-align:left;vertical-align:top}th{background:#f4f4f6}"
      ".ok{color:#0a7a2f}.warn{color:#9a6700}.bad{color:#b3261e;font-weight:600}code{font-size:12px}"
      "details{margin:.5rem 0}.red{background:#fdecea;border:1px solid #b3261e;padding:.5rem 1rem;border-radius:6px}"
      ".green{background:#e8f5ec;border:1px solid #0a7a2f;padding:.5rem 1rem;border-radius:6px}"
      "</style></head><body>\n")
    w(f"<h1>Gate report</h1><p>Commit <code>{esc(commit)}</code>. Built by "
      "<code>tools/evidence/evidence.py</code> from CI's raw outputs only; "
      "<code>evidence.py verify</code> rebuilds it from them.</p>\n")
    if r["red"]:
        w('<div class="red"><b>Red:</b><ul>' + "".join(f"<li>{esc(x)}</li>" for x in r["red"]) + "</ul></div>")
    else:
        w('<div class="green"><b>Nothing red</b> in the inputs this report has.</div>')
    if r["missing"]:
        w("<p>Inputs this report does not have: " + ", ".join(f"<code>{esc(m)}</code>" for m in r["missing"]) + "</p>")

    w("<h2>Build</h2>")
    b = r.get("build") or {}
    w("<table>" + "".join(f"<tr><th>{esc(k)}</th><td><code>{esc(v)}</code></td></tr>"
                          for k, v in sorted((b.get("toolchains") or {}).items())))
    for k in ("runner_image", "run", "ref"):
        w(f"<tr><th>{esc(k)}</th><td><code>{esc(b.get(k))}</code></td></tr>")
    for k, v in sorted((b.get("pinned_in_workflows") or {}).items()):
        w(f"<tr><th>pinned: {esc(k)}</th><td><code>{esc(', '.join(v))}</code></td></tr>")
    w("</table>")

    cov = r["coverage"]
    w("<h2>Coverage of core/src</h2><p>Gate: " + esc(cov["gate"]) + "</p>")
    w("<table><tr><th>Layer</th><th>Lines</th><th>Branches</th><th>MC/DC</th><th>Functions</th></tr>")
    for name, layer in cov["layers"].items():
        t = layer["totals"]
        w(f"<tr><td>{esc(layer['title'])}</td>{bar(t['lines'])}{bar(t['branches'])}{bar(t['mcdc'])}"
          f"{bar(t['functions'])}</tr>")
    w("</table>")
    if "all" in cov["layers"]:
        names = list(cov["layers"])
        w("<details><summary>Per file: branches, then MC/DC, per layer</summary><table><tr><th>File</th>"
          + "".join(f"<th>{esc(n)}</th>" for n in names) + "</tr>")
        for f in cov["layers"]["all"]["files"]:
            w(f"<tr><td><code>{esc(f)}</code></td>")
            for n in names:
                row = cov["layers"][n]["files"].get(f)
                w(bar(row["branches"]) if row else "<td>-</td>")
            w("</tr>")
        w("</table></details>")
        w("<details><summary>Per function (all layers)</summary><table><tr><th>Function</th><th>Regions</th>"
          "<th>Branches</th><th>MC/DC</th></tr>")
        for k, fn in cov["layers"]["all"]["functions"].items():
            w(f"<tr><td><code>{esc(k)}</code></td>{bar(fn['regions'])}{bar(fn['branches'])}{bar(fn['mcdc'])}</tr>")
        w("</table></details>")
    u = cov["uncovered"]
    w(f"<h3>Not reached: {len(u['items'])} ({u['listed']} with a reviewed reason in "
      f"<code>harness/coverage/uncovered.tsv</code>, {u['unlisted']} without)</h3>")
    w("<details><summary>List</summary><table><tr><th>Where</th><th>Function</th><th>What</th>"
      "<th>Condition</th><th>Reason</th></tr>")
    for it in u["items"]:
        w(f"<tr><td><code>{esc(it['file'])}:{it['line']}</code></td><td><code>{esc(it['function'])}</code></td>"
          f"<td>{esc(it['what'])}</td><td><code>{esc(it['text'])}</code></td>"
          f"<td class=\"{'ok' if it['reason'] else 'warn'}\">{esc(it['reason'] or 'not listed')}</td></tr>")
    w("</table></details>")

    w("<h2>Rules</h2>")
    counts = {}
    for rule in r["rules"]:
        counts[rule["verdict"]] = counts.get(rule["verdict"], 0) + 1
    w("<p>" + ", ".join(f"{esc(k)}: {v}" for k, v in sorted(counts.items())) + "</p>")
    w("<details><summary>Every rule and guarantee of SPEC.md</summary><table><tr><th>Id</th><th>Verdict</th>"
      "<th>Checks (run against an implementation in bold)</th></tr>")
    for rule in r["rules"]:
        cls = {"passed": "ok", "failed": "bad"}.get(rule["verdict"], "warn")
        checks = "<br>".join(
            (f"<b>{esc(c['file'])}</b>" if c["against_implementation"] else esc(c["file"])) + f" ({esc(c['status'])})"
            for c in rule["checks"])
        if rule["exempt_reason"]:
            checks += f"<br><i>{esc(rule['exempt_reason'])}</i>"
        w(f"<tr><td>{esc(rule['id'])}</td><td class=\"{cls}\">{esc(rule['verdict'])}</td><td>{checks}</td></tr>")
    w("</table></details>")

    w("<h2>Jobs</h2><table><tr><th>Job</th><th>Tests</th><th>Failed</th><th>Skipped (unreviewed)</th>"
      "<th>C vector checks</th><th>Run it again</th></tr>")
    for j in r["jobs"]:
        w(f"<tr><td>{esc(j['job'])}</td><td>{j['tests']}</td><td class=\"{'bad' if j['failed'] else 'ok'}\">"
          f"{j['failed']}</td><td class=\"{'bad' if j['unreviewed_skips'] else 'ok'}\">{j['skipped']} "
          f"({j['unreviewed_skips']})</td><td>{esc(j['c_vector_checks'] or '')}</td>"
          f"<td><code>{esc(j['rerun'])}</code></td></tr>")
    w("</table>")
    if r["ci_jobs"]:
        w("<details><summary>Every CI job of the harness run</summary><table>")
        for j in r["ci_jobs"]:
            w(f"<tr><td>{esc(j['name'])}</td><td class=\"{'ok' if j['conclusion'] in ('success', 'skipped') else 'bad'}\">"
              f"{esc(j['conclusion'])}</td></tr>")
        w("</table></details>")

    w("<h2>Sanitizers</h2><table><tr><th>Job</th><th>Compiler</th><th>Sanitizers</th><th>Result</th></tr>")
    for s in r["sanitizers"]:
        w(f"<tr><td>{esc(s['job'])}</td><td>{esc(s['compiler'])}</td><td>{esc(s['sanitizers'])}</td>"
          f"<td class=\"{'ok' if s['result'] == 'passed' else 'warn'}\">{esc(s['result'])}</td></tr>")
    w("</table>")

    w("<h2>Fuzzing</h2><table><tr><th>Target</th><th>Seconds</th><th>Executions</th><th>Corpus</th>"
      "<th>Edges</th><th>Crashes</th></tr>")
    for f in r["fuzzing"]:
        w(f"<tr><td>{esc(f['target'])}</td><td>{esc(f['seconds'])}</td><td>{esc(f['executions'])}</td>"
          f"<td>{esc(f['corpus_size'])}</td><td>{esc(f['edges'])}</td>"
          f"<td class=\"{'bad' if f['crashes'] else 'ok'}\">{f['crashes']}</td></tr>")
    w("</table>")

    w("<h2>Mutation testing</h2>")
    m = r["mutation"]
    if m:
        w(f"<p>{m['mutants']} mutants, {m['killed']} killed, {m['survived']} survived "
          f"({m['unreviewed']} not on <code>harness/mutation/equivalent.tsv</code>).</p>")
        w("<details><summary>Survivors</summary><table><tr><th>Where</th><th>Mutator</th><th>Line</th>"
          "<th>Reviewed</th></tr>")
        for s in m["survivors"]:
            w(f"<tr><td><code>{esc(s['file'])}:{esc(s['line'])}</code></td><td>{esc(s['mutator'])}</td>"
              f"<td><code>{esc(s['text'])}</code></td><td>{esc(s['reviewed'] or 'no')}</td></tr>")
        w("</table></details>")
    else:
        w("<p>Not in this report (Mull runs nightly: docs/PLAN.md H18b).</p>")

    w("<h2>Speed</h2>")
    pf = r.get("perf")
    if pf:
        fo = pf["folder"]
        w(f"<p>Perf bench (<code>docs/PERF.md</code>) on a 5-year folder: {esc(fo['tasks'])} tasks, "
          f"{esc(fo['total_lines'])} lines. Medians in ms; measured, not gated.</p>")
        w("<table><tr><th>Pass</th><th>Median</th><th>Range</th><th>Runs</th><th>Peak memory</th>"
          "<th>Budget</th></tr>")
        for x in pf["passes"]:
            cls = {"ok": "ok", "over": "bad"}.get(x["verdict"], "")
            w(f"<tr><td>{esc(x['what'])}</td><td class=\"{cls}\">{x['median_ms']:.1f}</td>"
              f"<td>{x['min_ms']:.1f}..{x['max_ms']:.1f}</td><td>{x['runs']}</td>"
              f"<td>{x['rss_kb'] / 1024:.0f} MB</td><td>{esc(x['budget_ms'] or '')}</td></tr>")
        w("</table>")
    else:
        w("<p>Not in this report.</p>")

    w("<h2>Model checking</h2><p>Not collected yet (docs/PLAN.md H17b).</p>")

    w("<h2>Check drift</h2>")
    d = r["check_drift"]
    if d:
        w(f"<p>Compared with <code>{esc(d.get('base'))}</code>.</p><ul>"
          + "".join(f"<li class=\"bad\">{esc(x)}</li>" for x in d.get("failures", []))
          + "".join(f"<li>{esc(x)}</li>" for x in d.get("changes", [])) + "</ul>")
    else:
        w("<p>Not in this report.</p>")

    w("<h2>Integrity</h2><details><summary>SHA-256 of every raw input</summary><table>")
    for k, v in r["integrity"]["inputs"].items():
        w(f"<tr><td><code>{esc(k)}</code></td><td><code>{esc(v)}</code></td></tr>")
    w("</table></details></body></html>\n")
    return o.getvalue()


def write_report(raw: str, out: str) -> None:
    os.makedirs(out, exist_ok=True)
    report = build(raw)
    with open(os.path.join(out, "report.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(report, f, indent=1, sort_keys=True, ensure_ascii=False)
        f.write("\n")
    with open(os.path.join(out, "report.html"), "w", encoding="utf-8", newline="\n") as f:
        f.write(render_html(report))


def cmd_build(args) -> int:
    write_report(args.raw, args.out)
    with open(os.path.join(args.out, "report.json"), encoding="utf-8") as f:
        red = json.load(f)["red"]
    print(f"report: {args.out}/report.json, report.html; {len(red)} red")
    for x in red[:20]:
        print("  red:", x)
    return 0


def cmd_verify(args) -> int:
    with tempfile.TemporaryDirectory() as tmp:
        write_report(args.raw, tmp)
        bad = []
        for name in ("report.json", "report.html"):
            with open(os.path.join(tmp, name), "rb") as a, open(os.path.join(args.report, name), "rb") as b:
                if a.read() != b.read():
                    bad.append(name)
    if bad:
        print("verify: differs from a rebuild from the raw outputs: " + ", ".join(bad))
        return 1
    print("verify: the report is exactly what the raw outputs give")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("facts")
    p.add_argument("out")
    p.set_defaults(fn=cmd_facts)
    p = sub.add_parser("coverage")
    p.add_argument("--layer", required=True)
    p.add_argument("--profdata", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("binaries", nargs="+")
    p.set_defaults(fn=cmd_coverage)
    p = sub.add_parser("uncovered")
    p.add_argument("export")
    p.add_argument("--unlisted", action="store_true")
    p.add_argument("--gate", action="store_true", help="exit 1 if an outcome has no entry or an entry matches nothing")
    p.add_argument("--file", action="append")
    p.set_defaults(fn=cmd_uncovered)
    p = sub.add_parser("build")
    p.add_argument("raw")
    p.add_argument("out")
    p.set_defaults(fn=cmd_build)
    p = sub.add_parser("verify")
    p.add_argument("raw")
    p.add_argument("report")
    p.set_defaults(fn=cmd_verify)
    args = ap.parse_args(argv[1:])
    return args.fn(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
