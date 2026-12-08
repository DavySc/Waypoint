#!/usr/bin/env python3
"""HARNESS.md layer 1: the core calls nothing outside this list.

    core_symbols.py LIBWAYPOINT_CORE.a

Reads the undefined symbols of the core library (nm -u) and fails if one
is not allowed: the core has no file, clock, random or platform call of
its own; those reach it through the four host interfaces.  SQLite and
utf8proc are allowed by prefix; SQLite is the one thing that opens a file
(the cache).  stderr output is allowed for WP_ASSERT only.
"""
import re
import subprocess
import sys

ALLOWED = {
    # memory and strings
    "malloc", "calloc", "realloc", "free", "memcpy", "memmove", "memset", "memcmp", "memchr",
    "strlen", "strcmp", "strncmp", "strchr", "strrchr", "qsort", "bsearch",
    # WP_ASSERT
    "abort", "fprintf", "fputs", "fflush", "stderr", "__assert_fail",
    # compiler support
    "__stack_chk_fail", "__stack_chk_guard", "_GLOBAL_OFFSET_TABLE_", "__udivti3", "__umodti3",
    "__divti3", "__modti3", "__muloti4", "__mulodi4",
}
PREFIXES = ("wp_", "sqlite3", "__start_asan", "__stop_asan", "__start___sancov", "__stop___sancov", "utf8proc_", "__asan", "__ubsan", "__sanitizer", "__msan",
            "__tsan", "__llvm", "__gcov", "__sancov")


def main(argv):
    if len(argv) != 2:
        raise SystemExit(__doc__)
    out = subprocess.run(["nm", "-u", argv[1]], capture_output=True, text=True)
    if out.returncode != 0:
        print("HARNESS ERROR: nm failed: " + out.stderr.strip())
        return 2
    bad = set()
    for line in out.stdout.splitlines():
        parts = line.split()
        if len(parts) < 2 or parts[-2] not in ("U", "w"):
            continue
        name = re.sub(r"@.*$", "", parts[-1])
        if name in ALLOWED or name.startswith(PREFIXES):
            continue
        bad.add(name)
    if bad:
        print("FAIL [layer 1]: the core calls symbols outside the allowed list: " + ", ".join(sorted(bad)))
        print("  The core has no file, clock, random or platform call of its own (HARNESS.md layer 1).")
        return 1
    print("core symbols: ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
