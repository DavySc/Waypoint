"""The perf bench's numbers against its budgets (docs/PERF.md), as a Markdown table.

    python -I tools/bench/budget.py BENCH.json FOLDER.json

Always exits 0: the bench is measured, not gated (it is kept out of all-green); a pass over its
budget is marked "over" here and in the gate report.
"""
import json
import os
import sys

PASSES = [
    ("warm", "Warm start: open on a built cache, first screen"),
    ("edit", "Tick a card of today, and the screen after it"),
    ("days14", "Switch to 14 days, and the screen"),
    ("next14", "Next day with 14 days shown, and the screen"),
    ("todo", "Switch to the To-do view, and the screen"),
    ("new100", "100 new lines of another device: read pass and screen"),
    ("cold", "Cold start: empty cache, the read pass of every line, first screen"),
]


def budgets():
    with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "budgets.json")) as f:
        return {k: v for k, v in json.load(f).items() if not k.startswith("_")}


def rows(bench, budget):
    out = []
    for name, what in PASSES:
        r = bench.get(name)
        if r is None:
            continue
        b = budget.get(name)
        verdict = "measured" if b is None else ("ok" if r["median_ms"] <= b else "over")
        out.append({"pass": name, "what": what, "median_ms": r["median_ms"], "min_ms": r["min_ms"],
                    "max_ms": r["max_ms"], "runs": r["runs"], "rss_kb": r["rss_kb"],
                    "budget_ms": b, "verdict": verdict})
    return out


def main(argv):
    with open(argv[0]) as f:
        bench = json.load(f)
    with open(argv[1]) as f:
        folder = json.load(f)
    print("## Perf bench\n")
    print(f"Folder: {folder['tasks']} tasks, {folder['total_lines']} lines in {len(folder['lines'])} logs "
          f"({folder['bytes'] / 1e6:.1f} MB), 3 devices, conflict copies included.\n")
    print("| Pass | Median ms | Range ms | Runs | Peak memory | Budget ms | |")
    print("|---|---:|---:|---:|---:|---:|---|")
    for r in rows(bench, budgets()):
        b = "" if r["budget_ms"] is None else str(r["budget_ms"])
        print(f"| {r['what']} | {r['median_ms']:.1f} | {r['min_ms']:.1f}..{r['max_ms']:.1f} | {r['runs']} "
              f"| {r['rss_kb'] / 1024:.0f} MB | {b} | {r['verdict']} |")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
