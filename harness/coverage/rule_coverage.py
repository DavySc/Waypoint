#!/usr/bin/env python3
"""Rule coverage: every rule and guarantee of spec/SPEC.md must be named by a check.

    rule_coverage.py [--strict] [--spec spec/SPEC.md] [--tests DIR ...]

A check names what it enforces with a comment line anywhere in its source:

    # covers: 1.5, 1.12, S1          (Python)
    // covers: 5.4, M4               (C)

Rules are the numbered paragraphs of SPEC.md ("1.12", "10.7"); guarantees
are the ids in its tables ("S1", "T2b").  The comment must be alone on its
line.  Section 11 (what was run) holds no
rules.  Ids listed in harness/coverage/not_testable.txt are exempt; each
line there is an id followed by the reason.

Without --strict the script prints the report and exits 0.  With --strict
it exits 1 if any id is uncovered, or if a check names an id that does not
exist (a typo, or a rule that was renumbered).
"""
from __future__ import annotations

import argparse
import os
import re
import sys

RULE = re.compile(r"^(\d{1,2}\.\d{1,2}) ")
GUARANTEE = re.compile(r"^\| ([SMTU]\d[a-z]?) \|")
COVERS = re.compile(r"^\s*(?:#|//)\s*covers:\s*(.+)$")
SOURCE_SUFFIXES = (".py", ".c", ".h")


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


def main(argv: list[str]) -> int:
    here = os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(os.path.dirname(here))
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--spec", default=os.path.join(repo, "spec", "SPEC.md"))
    ap.add_argument("--tests", nargs="*", default=[os.path.join(repo, "harness", "tests"),
                             os.path.join(repo, "harness", "replay")])
    ap.add_argument("--exempt", default=os.path.join(here, "not_testable.txt"))
    args = ap.parse_args(argv[1:])

    with open(args.spec, encoding="utf-8") as f:
        ids = spec_ids(f.read())
    covered = covered_ids(args.tests)
    exempt = exempt_ids(args.exempt)
    uncovered, unknown, stale = report(ids, covered, exempt)

    done = len(ids) - len(uncovered)
    print(f"rule coverage: {done} of {len(ids)} rules and guarantees covered or exempt")
    if uncovered:
        print("uncovered: " + ", ".join(uncovered))
    if unknown:
        print("named by a check but not in SPEC.md: " + ", ".join(unknown))
    if stale:
        print("exempt but not in SPEC.md: " + ", ".join(stale))
    return 1 if args.strict and (uncovered or unknown or stale) else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
