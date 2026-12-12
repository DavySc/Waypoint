#!/bin/sh
# harness/coverage/local.sh [--c-only] [FILE_TEXT...]: the coverage of core/src on this machine, as
# the gate report measures it (H16), and the outcomes no check reaches that have no entry in
# harness/coverage/uncovered.tsv.  Builds build/cov (clang 18+ and its profile runtime, for
# example libclang-rt-18-dev), runs the C checks and, without --c-only, the golden, comparison and
# simulator checks on the instrumented core (the replays add nothing they miss, and take hours).
# FILE_TEXT limits the list to files whose path contains it (for example api_ui.c).
# The list is in build/cov/uncovered.tsv: line, then uncovered.tsv's columns.  CHECKS=regex runs only
# the C checks whose ctest names match (ctest -R), for a quick look while writing checks: the list
# then also holds what the other checks reach.
set -eu
cd "$(dirname "$0")/../.."
py=1
if [ "${1:-}" = --c-only ]; then py=0; shift; fi
cc=${CC:-clang}
cov=$(command -v llvm-cov-18 || command -v llvm-cov)
profdata=$(command -v llvm-profdata-18 || command -v llvm-profdata)
cmake -S . -B build/cov -DCMAKE_C_COMPILER="$cc" -DWAYPOINT_COVERAGE=ON -DWAYPOINT_SHARED=ON >/dev/null
cmake --build build/cov -j "$(nproc)" >/dev/null
rm -rf build/cov/prof && mkdir -p build/cov/prof
LLVM_PROFILE_FILE=$PWD/build/cov/prof/%p-%m.profraw ctest --test-dir build/cov -j "$(nproc)" ${CHECKS:+-R "$CHECKS"} | tail -3
if [ $py = 1 ]; then
    ids=$(sed -e 's/#.*//' harness/build_checks/core_pytests.txt | xargs -n1 | grep -v -E 'test_(replay|timer)' | xargs)
    [ -z "$ids" ] || LLVM_PROFILE_FILE=$PWD/build/cov/prof/%p-%m.profraw \
        WAYPOINT_CORE_LIB=$PWD/build/cov/core/libwaypoint.so python -m pytest -q -n "$(nproc)" $ids | tail -1
fi
"$profdata" merge -sparse -o build/cov/all.profdata build/cov/prof/*.profraw
LLVM_COV=$cov python3 tools/evidence/evidence.py coverage --layer all --profdata build/cov/all.profdata \
    --out build/cov/all.json.gz build/cov/core/libwaypoint.so build/cov/harness/ctests/*_test
args=""
for f in "$@"; do args="$args --file $f"; done
python3 tools/evidence/evidence.py uncovered --unlisted $args build/cov/all.json.gz > build/cov/uncovered.tsv
echo "list: build/cov/uncovered.tsv ($(wc -l < build/cov/uncovered.tsv) lines)"
