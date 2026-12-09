#!/usr/bin/env python3
"""Check drift: did this change weaken a check? (docs/PLAN.md H20, STYLE.md TEST-13.)

    check_drift.py --base SHA [--pr-body FILE] [--json OUT] [--summary OUT.md] [--no-vectors]

Compares the working tree (the PR merged into main, as CI checks it out) with commit SHA (main)
and lists what changed in the checks themselves:

  - test counts: pytest's collected ids per layer, and the vectors of every C check
    (harness/vectors/gen.py, rows per file); every C check file and fuzz corpus input;
  - each `covers:` id a check names (rule coverage, layer 6);
  - the Python checks that run against the core (harness/build_checks/core_pytests.txt);
  - the reviewed lists: harness/coverage/not_testable.txt, reference_only.txt, uncovered.tsv,
    skips.tsv, harness/mutation/equivalent.tsv, and the KNOWN_MISSES of harness/compare;
  - skips, thresholds, seeds and budgets in harness/, tools/ and the workflows; tools/wo-check;
  - the CI jobs, and the jobs `all-green` waits for.

It FAILS (exit 1) when a check was deleted or a count dropped: a test id, a C check file, a vector,
a corpus input, a `covers:` id or a core_pytests.txt line gone; an entry added to a reviewed list;
a skip, xfail, continue-on-error or `|| true` added; a budget, example count or seed count
lowered; a CI job or an all-green need removed.  Unless the PR description has a line

    CHECK-CHANGE: <why each of these is right>

Then it passes and still lists everything, here, in the job summary and in the gate report.
Everything else that changed in the checks is listed and does not fail.
"""
from __future__ import annotations

import argparse
import ast
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

REVIEWED_LISTS = [
    "harness/coverage/not_testable.txt",
    "harness/coverage/reference_only.txt",
    "harness/coverage/uncovered.tsv",
    "harness/coverage/skips.tsv",
    "harness/mutation/equivalent.tsv",
]
KNOWN_MISSES = ["harness/compare/plants.py", "harness/compare/scope.py"]
WATCHED = ("harness/", "tools/", ".github/workflows/", "CMakeLists.txt", "core/CMakeLists.txt")
# A line added with one of these weakens a check (or hides its failure).
WEAKENING_ADDED = re.compile(
    r"pytest\.mark\.skip|pytest\.skip\(|pytest\.mark\.xfail|pytest\.xfail\(|@unittest\.skip|"
    r"continue-on-error:\s*true|\|\|\s*true\b|--deselect\b|-k\s+['\"]?not\b")
# Skips that only say "this runs elsewhere": the core-python job sets WAYPOINT_CORE_LIB, the
# replay jobs TLA_JAR, and CI has a C compiler.  The gate report still lists every skip of a run.
ENV_GATES = re.compile(r"WAYPOINT_CORE_LIB is not set|TLA_JAR is not set|no C compiler|WAYPOINT_SLOW")
# Workflows of the apps (not of the checks of the core): a changed line there is listed only.
LIST_ONLY = (".github/workflows/windows-shell.yml", ".github/workflows/android-shell.yml")
# Numbers that mean "how much is tried": lowering one weakens a check.
BUDGET = re.compile(r"(max_examples|budget|BUDGET|SEQUENCES|sequences|seeds|SEEDS|n_seeds|examples|"
                    r"iterations|runs|max_total_time|STEPS|steps)\b\D{0,20}?(\d+)")
# Changed lines with these words are listed (thresholds, seeds, skips, timeouts).
NOTABLE = re.compile(r"skip|xfail|seed|threshold|max_examples|budget|deadline|timeout|SLOW|slow|"
                     r"derandomize|settings\(|SHARD|-m \"", re.I)
PYTEST_LAYERS = [
    ("layer 2 (replays)", ("harness/tests/test_replay.py", "harness/tests/test_timer")),
    ("layer 3 (comparison)", ("harness/tests/test_compare",)),
    ("layer 4 (simulator)", ("harness/tests/test_sim",)),
    ("layer 6 (golden, rule coverage)", ("harness/tests/test_golden", "harness/tests/test_rule_coverage")),
    ("reference and harness self-tests", ("harness/tests/",)),
]


def git(*args: str, cwd: str = REPO) -> str:
    return subprocess.run(["git", *args], cwd=cwd, capture_output=True, text=True, errors="replace",
                          check=True).stdout


def layer_of(test_id: str) -> str:
    return next((name for name, prefixes in PYTEST_LAYERS if test_id.startswith(prefixes)), "other")


def collect(tree: str):
    """pytest's collected ids, or None and the error when collection fails."""
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    env.pop("WAYPOINT_SHARD", None)
    p = subprocess.Popen([sys.executable, "-m", "pytest", "--collect-only", "-q", "-p", "no:cacheprovider",
                          "harness/tests"], cwd=tree, env=env, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, text=True)
    return p


def collected(p) -> tuple[set[str] | None, str]:
    out, _ = p.communicate()
    ids = {ln.strip() for ln in out.splitlines() if "::" in ln and not ln.startswith(("=", " "))}
    if p.returncode != 0:
        return None, "\n".join(out.splitlines()[-15:])
    return ids, ""


def vectors(tree: str, out: str):
    return subprocess.Popen([sys.executable, "-I", os.path.join(tree, "harness/vectors/gen.py"), out],
                            cwd=tree, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def vector_counts(p, out: str) -> tuple[dict[str, int] | None, str]:
    text, _ = p.communicate()
    if p.returncode != 0:
        return None, "\n".join(text.splitlines()[-15:])
    counts = {}
    for name in sorted(os.listdir(out)):
        if name.endswith(".tsv"):
            with open(os.path.join(out, name), encoding="utf-8", errors="replace") as f:
                counts[name] = sum(1 for ln in f if ln.strip() and not ln.startswith("#"))
    return counts, ""


def files(tree: str, folder: str, suffix: str = "") -> set[str]:
    root = os.path.join(tree, folder)
    out = set()
    for d, _, names in os.walk(root):
        for n in names:
            if n.endswith(suffix) and "__pycache__" not in d:
                out.add(os.path.relpath(os.path.join(d, n), tree).replace(os.sep, "/"))
    return out


def covers(tree: str) -> set[tuple[str, str]]:
    pat = re.compile(r"^\s*(?:#|//)\s*covers:\s*(.+)$")
    out = set()
    for path in files(tree, "harness"):
        if not path.endswith((".py", ".c", ".h")):
            continue
        with open(os.path.join(tree, path), encoding="utf-8", errors="replace") as f:
            for line in f:
                m = pat.match(line)
                if m:
                    out |= {(path, i) for i in re.split(r"[,\s]+", m.group(1).strip()) if i}
    return out


def list_entries(tree: str, rel: str) -> set[str]:
    path = os.path.join(tree, rel)
    if not os.path.exists(path):
        return set()
    with open(path, encoding="utf-8", errors="replace") as f:
        return {ln.strip() for ln in f if ln.strip() and not ln.lstrip().startswith("#")}


def known_misses(tree: str, rel: str) -> set[str]:
    path = os.path.join(tree, rel)
    if not os.path.exists(path):
        return set()
    with open(path, encoding="utf-8") as f:
        try:
            mod = ast.parse(f.read())
        except SyntaxError:
            return {"(does not parse)"}
    out = set()
    for node in ast.walk(mod):
        if isinstance(node, ast.Assign) and isinstance(node.value, ast.Dict) and any(
                isinstance(t, ast.Name) and "KNOWN_MISSES" in t.id for t in node.targets):
            for k in node.value.keys:
                if isinstance(k, ast.Constant):
                    out.add(f"{node.targets[0].id}[{k.value!r}]")
    return out


def workflow_jobs(tree: str) -> tuple[set[str], set[str]]:
    jobs, needs = set(), set()
    wf = os.path.join(tree, ".github", "workflows")
    for name in sorted(os.listdir(wf)) if os.path.isdir(wf) else []:
        with open(os.path.join(wf, name), encoding="utf-8") as f:
            text = f.read()
        body = text.split("\njobs:\n", 1)[1] if "\njobs:\n" in text else ""
        for m in re.finditer(r"^  ([\w-]+):\s*$", body, re.M):
            jobs.add(f"{name}:{m.group(1)}")
        m = re.search(r"^  all-green:.*?^    needs: \[([^\]]*)\]", body, re.M | re.S)
        if m:
            needs |= {f"{name}:{n.strip()}" for n in m.group(1).split(",") if n.strip()}
    return jobs, needs


def diff_lines(base: str):
    """(path, '+'/'-', text) of every changed line under WATCHED."""
    out = []
    text = git("diff", "--unified=0", "--no-color", base, "--", *WATCHED,
               ":(exclude)harness/fuzz/corpus")
    path = None
    for line in text.splitlines():
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
        elif line.startswith("--- "):
            continue
        elif path and line[:1] in ("+", "-") and not line.startswith(("+++", "---")):
            out.append((path, line[0], line[1:]))
    return out


def budgets(text: str) -> dict[str, int]:
    return {m.group(1): int(m.group(2)) for m in BUDGET.finditer(text)}


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--base", required=True)
    ap.add_argument("--pr-body", help="file holding the PR description (CHECK-CHANGE: lines)")
    ap.add_argument("--json")
    ap.add_argument("--summary")
    ap.add_argument("--no-vectors", action="store_true", help="skip the vector counts (faster, local)")
    args = ap.parse_args(argv[1:])

    base = git("rev-parse", args.base).strip()
    failures: list[str] = []
    changes: list[str] = []
    tmp = tempfile.mkdtemp(prefix="drift-")
    old = os.path.join(tmp, "base")
    try:
        git("worktree", "add", "--detach", old, base)
        procs = {"old": collect(old), "new": collect(REPO)}
        if not args.no_vectors:
            vo, vn = os.path.join(tmp, "vo"), os.path.join(tmp, "vn")
            vprocs = {"old": (vectors(old, vo), vo), "new": (vectors(REPO, vn), vn)}

        # Test ids, per layer.
        (o_ids, o_err), (n_ids, n_err) = collected(procs["old"]), collected(procs["new"])
        if n_ids is None:
            failures.append("pytest cannot collect the tests of this change:\n" + n_err)
        elif o_ids is not None:
            for layer in sorted({layer_of(i) for i in o_ids | n_ids}):
                a = sum(1 for i in o_ids if layer_of(i) == layer)
                b = sum(1 for i in n_ids if layer_of(i) == layer)
                if a != b:
                    (failures if b < a else changes).append(f"pytest {layer}: {a} -> {b} tests")
            gone = sorted(o_ids - n_ids)
            if gone:
                failures.append(f"{len(gone)} pytest ids removed: " + ", ".join(gone[:25]) +
                                (" ..." if len(gone) > 25 else ""))
            new = sorted(n_ids - o_ids)
            if new:
                changes.append(f"{len(new)} pytest ids added")

        # C checks: files, vectors, fuzz corpus.
        for folder, suffix, what in [("harness/ctests", "_test.c", "C check file"),
                                     ("harness/fuzz/corpus", "", "fuzz corpus input")]:
            a, b = files(old, folder, suffix), files(REPO, folder, suffix)
            if a - b:
                failures.append(f"{what}s removed: " + ", ".join(sorted(a - b)[:25]))
            if b - a:
                changes.append(f"{len(b - a)} {what}s added")
        if not args.no_vectors:
            (oc, oerr), (nc, nerr) = (vector_counts(*vprocs["old"]), vector_counts(*vprocs["new"]))
            if nc is None:
                failures.append("harness/vectors/gen.py fails on this change:\n" + nerr)
            elif oc is not None:
                for name in sorted(set(oc) | set(nc)):
                    a, b = oc.get(name, 0), nc.get(name, 0)
                    if b < a:
                        failures.append(f"C check vectors {name}: {a} -> {b}")
                    elif b > a:
                        changes.append(f"C check vectors {name}: {a} -> {b}")

        # Rule coverage ids.
        a, b = covers(old), covers(REPO)
        gone = sorted(a - b)
        moved = {i for _, i in gone} & {i for _, i in b - a}
        really = [(p, i) for p, i in gone if i not in moved]
        if really:
            failures.append("`covers:` ids no longer named by that check: " +
                            ", ".join(f"{i} ({p})" for p, i in really[:25]))
        if moved:
            changes.append("`covers:` ids moved to another check: " + ", ".join(sorted(moved)))

        # Python checks on the core.
        def core_ids(tree):
            path = os.path.join(tree, "harness/build_checks/core_pytests.txt")
            if not os.path.exists(path):
                return set()
            with open(path, encoding="utf-8") as f:
                return {ln.split("#")[0].strip() for ln in f if ln.split("#")[0].strip()}
        a, b = core_ids(old), core_ids(REPO)
        if a - b:
            failures.append("core_pytests.txt no longer runs: " + ", ".join(sorted(a - b)))
        if b - a:
            changes.append("core_pytests.txt now also runs: " + ", ".join(sorted(b - a)))

        # Reviewed lists: an added entry accepts something a check would otherwise refuse.
        for rel in REVIEWED_LISTS:
            a, b = list_entries(old, rel), list_entries(REPO, rel)
            if b - a:
                failures.append(f"{rel}: {len(b - a)} entries added: " +
                                "; ".join(sorted(x[:120] for x in b - a)[:10]))
            if a - b:
                changes.append(f"{rel}: {len(a - b)} entries removed")
        for rel in KNOWN_MISSES:
            a, b = known_misses(old, rel), known_misses(REPO, rel)
            if b - a:
                failures.append(f"{rel}: known misses added: " + ", ".join(sorted(b - a)[:10]))
            if a - b:
                changes.append(f"{rel}: known misses removed: " + ", ".join(sorted(a - b)[:10]))

        # CI jobs.
        (ja, na), (jb, nb) = workflow_jobs(old), workflow_jobs(REPO)
        if ja - jb:
            failures.append("CI jobs removed: " + ", ".join(sorted(ja - jb)))
        if na - nb:
            failures.append("all-green no longer waits for: " + ", ".join(sorted(na - nb)))
        if jb - ja:
            changes.append("CI jobs added: " + ", ".join(sorted(jb - ja)))

        # Changed lines: skips added, budgets lowered, other notable lines.
        lines = diff_lines(base)
        removed_budgets: dict[tuple[str, str], int] = {}
        for path, sign, text in lines:
            if sign == "-":
                for k, v in budgets(text).items():
                    removed_budgets[(path, k)] = v
        for path, sign, text in lines:
            if path.startswith("tools/"):
                continue   # tools are summed up below, not read line by line
            if sign == "+" and WEAKENING_ADDED.search(text) and not ENV_GATES.search(text) and \
                    not path.startswith(LIST_ONLY):
                failures.append(f"{path}: adds `{text.strip()[:120]}`")
            elif sign == "+":
                for k, v in budgets(text).items():
                    was = removed_budgets.get((path, k))
                    if was is not None and v < was:
                        failures.append(f"{path}: {k} lowered from {was} to {v}: `{text.strip()[:120]}`")
            if NOTABLE.search(text):
                changes.append(f"{path}: {sign} `{text.strip()[:140]}`")
        for tool in sorted({p for p, _, _ in lines if p.startswith("tools/")}):
            wo = [x for x in lines if x[0] == tool]
            changes.append(f"{tool}: {sum(1 for x in wo if x[1] == '+')} lines added, "
                           f"{sum(1 for x in wo if x[1] == '-')} removed")
    finally:
        subprocess.run(["git", "worktree", "remove", "--force", old], cwd=REPO, capture_output=True)
        shutil.rmtree(tmp, ignore_errors=True)

    reasons = []
    if args.pr_body and os.path.exists(args.pr_body):
        with open(args.pr_body, encoding="utf-8", errors="replace") as f:
            reasons = [m.group(1).strip() for m in re.finditer(r"^\s*CHECK-CHANGE:\s*(.+)$", f.read(), re.M)
                       if m.group(1).strip()]
    accepted = bool(failures) and bool(reasons)
    result = {"base": base, "failures": failures, "changes": changes, "check_change": reasons,
              "accepted": accepted}

    lines_out = [f"## Check drift against {base[:12]}", ""]
    if failures:
        lines_out.append("**Checks weakened or removed**" + (" (accepted by CHECK-CHANGE)" if accepted else "") + ":")
        lines_out += [f"- {x}" for x in failures]
        if not accepted:
            lines_out += ["", "If each of these is right, add a line `CHECK-CHANGE: <why>` to the PR "
                          "description and run this job again (re-run failed jobs). Never weaken a "
                          "check to get green (STYLE.md TEST-13)."]
    else:
        lines_out.append("No check was removed or weakened.")
    if reasons:
        lines_out += ["", "CHECK-CHANGE:"] + [f"- {r}" for r in reasons]
    if changes:
        lines_out += ["", "Other changes to the checks:"] + [f"- {x}" for x in changes[:200]]
    report = "\n".join(lines_out) + "\n"
    print(report)
    if args.summary:
        with open(args.summary, "a", encoding="utf-8") as f:
            f.write(report)
    if args.json:
        with open(args.json, "w", encoding="utf-8") as f:
            json.dump(result, f, indent=1, sort_keys=True)
            f.write("\n")
    return 1 if failures and not accepted else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
