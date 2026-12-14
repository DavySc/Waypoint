#!/bin/sh
# The perf bench end to end (docs/PERF.md): a Release build of the core and the bench, the
# 5-year folder of gen.py, the passes, and the budget table.  Writes OUT/bench.json,
# OUT/folder.json and OUT/summary.md.  Usage: tools/bench/run.sh OUT [RUNS] [COLD_RUNS]
set -eu
out=${1:?usage: tools/bench/run.sh OUT [RUNS] [COLD_RUNS]}
runs=${2:-9}
cold=${3:-3}
mkdir -p "$out"
cmake -S . -B build/bench -DCMAKE_BUILD_TYPE=Release -DWAYPOINT_BENCH=ON >/dev/null
cmake --build build/bench -j 4 --target bench
python3 -I tools/bench/gen.py build/bench-data
build/bench/tools/bench/bench build/bench-data build/bench-work --runs "$runs" --cold-runs "$cold" \
  --out "$out/bench.json"
cp build/bench-data/folder.json "$out/folder.json"
python3 -I tools/bench/budget.py "$out/bench.json" "$out/folder.json" > "$out/summary.md"
cat "$out/summary.md"
