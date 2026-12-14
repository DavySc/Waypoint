#!/usr/bin/env python3
"""Rule coverage: every rule and guarantee of spec/SPEC.md must be named by a check.

    rule_coverage.py [--strict] [--spec spec/SPEC.md] [--tests DIR ...]

A check names what it enforces with a comment line anywhere in its source:

    # covers: 1.5, 1.12, S1          (Python)
    // covers: 5.4, M4               (C)

Rules are the numbered paragraphs of SPEC.md ("1.12", "10.7"); guarantees
are the ids in its tables ("S1", "T2b").  The comment must be alone on its
line.  Section 11 (what was run) holds no rules.

HARNESS.md layer 6 asks that every id be named by a check of layers 2-4,
that is by a check that is run against an implementation (the core, or
the reference standing in for it).  Those are the files of IMPLEMENTATION
below: the replays of layer 2, the comparison of layer 3 (its steps say
which rules each one reaches; every step compares screen and files with
the reference), the checks of the simulator of layer 4, and the golden
lines.  Every other `covers:` comment is a test of the reference or of
the harness itself, and is reported, but does not count.

Two files exempt ids, one per line, the id followed by its reason:

    harness/coverage/not_testable.txt    no automated check can enforce it
    harness/coverage/reference_only.txt  only tests of the reference check it,
                                         and why that is enough

Without --strict the script prints the report and exits 0.  With --strict
it exits 1 if any id is named by no check of an implementation and not
exempt, if an exemption gives no reason, or if a check or an exemption
names an id that does not exist (a typo, or a rule that was renumbered).
"""
from __future__ import annotations

import argparse
import os
import re
import sys

RULE = re.compile(r"^(\d{1,2}\.\d{1,2}[a-z]?) ")
GUARANTEE = re.compile(r"^\| ([SMTU]\d[a-z]?) \|")
COVERS = re.compile(r"^\s*(?:#|//)\s*covers:\s*(.+)$")
SOURCE_SUFFIXES = (".py", ".c", ".h")

# The checks that are run against an implementation, relative to the
# repository: a folder (every file in it) or one file.
IMPLEMENTATION = (
    "harness/replay/",                  # layer 2: model steps replayed on an adapter
    "harness/compare/steps.py",         # layer 3: what each compared step reaches
    "harness/compare/compare.py",       # layer 3: the comparison itself
    "harness/sim/checks.py",            # layer 4: the guarantees asserted per step
    "harness/sim/world.py",             # layer 4: checks made by the fault ops
    "harness/tests/test_golden_lines.py",   # layer 6: golden lines, core included
    "harness/ctests/",                  # the C checks of the core's modules (docs/PLAN.md H4)
)


def spec_ids(spec_text: str) -> list[str]:
    ids: list[str] = []
    previous = ""
    for line in spec_text.splitlines():
        # A rule number starts a paragraph; a wrapped line that happens to
        # begin with "3.6 " in the middle of one is not a rule.
        m = (RULE.match(line) if not previous.strip() else None) or GUARANTEE.match(line)
        previous = line
        if m and not m.group(1).startswith("11.") and m.group(1) not in ids:
            ids.append(m.group(1))
    return ids


def covered_ids(test_dirs: list[str]) -> dict[str, list[str]]:
    found: dict[str, list[str]] = {}
    for root_dir in test_dirs:
        for folder, _, files in os.walk(root_dir):
            for name in sorted(files):
                if not name.endswith(SOURCE_SUFFIXES):
                    continue
                path = os.path.join(folder, name)
                with open(path, encoding="utf-8") as f:
                    for line in f:
                        m = COVERS.search(line)
                        if not m:
                            continue
                        for rule_id in re.split(r"[,\s]+", m.group(1).strip()):
                            if rule_id:
                                found.setdefault(rule_id, []).append(path)
    return found


def against_an_implementation(path: str, repo: str) -> bool:
    """Whether the check in file `path` is run against an implementation."""
    rel = os.path.relpath(os.path.abspath(path), os.path.abspath(repo)).replace(os.sep, "/")
    return any(rel.startswith(p) if p.endswith("/") else rel == p for p in IMPLEMENTATION)


def split(covered: dict[str, list[str]], repo: str):
    """The ids named by a check of an implementation, and the others."""
    real = {i: [p for p in paths if against_an_implementation(p, repo)]
            for i, paths in covered.items()}
    real = {i: paths for i, paths in real.items() if paths}
    other = {i: paths for i, paths in covered.items() if i not in real}
    return real, other


def exempt_ids(path: str) -> dict[str, str]:
    out: dict[str, str] = {}
    if not os.path.exists(path):
        return out
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                rule_id, _, reason = line.partition(" ")
                out[rule_id] = reason.strip()
    return out


def report(ids, covered, exempt):
    uncovered = [i for i in ids if i not in covered and i not in exempt]
    unknown = sorted(i for i in covered if i not in ids)
    stale_exempt = sorted(i for i in exempt if i not in ids)
    return uncovered, unknown, stale_exempt


def gaps(ids, covered, repo, not_testable, reference_only):
    """What --strict fails on: ids no check of an implementation names
    (none at all, or tests of the reference only) and that are not
    exempt; ids named or exempted that SPEC.md does not have; exemptions
    without a reason."""
    real, other = split(covered, repo)
    exempt = {**reference_only, **not_testable}
    uncovered = [i for i in ids if i not in covered and i not in exempt]
    reference = [i for i in ids if i in other and i not in exempt]
    unknown = sorted(i for i in covered if i not in ids)
    stale = sorted(i for i in exempt if i not in ids)
    reasonless = sorted(i for i, why in exempt.items() if not why)
    return uncovered, reference, unknown, stale, reasonless


def main(argv: list[str]) -> int:
    here = os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(os.path.dirname(here))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--spec", default=os.path.join(repo, "spec", "SPEC.md"))
    ap.add_argument("--tests", nargs="*", default=[
        os.path.join(repo, "harness", d) for d in ("tests", "replay", "compare", "sim", "ctests")])
    ap.add_argument("--exempt", default=os.path.join(here, "not_testable.txt"))
    ap.add_argument("--reference-only", default=os.path.join(here, "reference_only.txt"))
    args = ap.parse_args(argv[1:])

    with open(args.spec, encoding="utf-8") as f:
        ids = spec_ids(f.read())
    covered = covered_ids(args.tests)
    not_testable, reference_only = exempt_ids(args.exempt), exempt_ids(args.reference_only)
    uncovered, reference, unknown, stale, reasonless = gaps(
        ids, covered, repo, not_testable, reference_only)
    real, _ = split(covered, repo)

    n_real = sum(1 for i in ids if i in real)
    n_exempt = sum(1 for i in ids if i not in real and (i in not_testable or i in reference_only))
    print(f"rule coverage: {n_real} of {len(ids)} rules and guarantees named by a check "
          f"run against an implementation, {n_exempt} exempt")
    if uncovered:
        print("named by no check: " + ", ".join(uncovered))
    if reference:
        print("named only by tests of the reference: " + ", ".join(reference))
    if unknown:
        print("named by a check but not in SPEC.md: " + ", ".join(unknown))
    if stale:
        print("exempt but not in SPEC.md: " + ", ".join(stale))
    if reasonless:
        print("exempt without a reason: " + ", ".join(reasonless))
    failed = uncovered or reference or unknown or stale or reasonless
    return 1 if args.strict and failed else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
