#!/usr/bin/env python3
"""ARCH-3 item 5 for the Windows shell: the UI thread's code and the core
thread's code do not call each other, checked in both directions.

Reads the object files of a MinGW build of shell/windows with nm and
fails when an object of one side refers to a symbol that an object of
the other side defines.  The queues (bridge.c), the screen copy
(snapshot.c), the lock (plat_thread.c) and the WTF-8 encoder (wtf8.c) are
the shared code both sides may call.

    python3 shell/windows/tools/thread_check.py BUILD_DIR [NM]

A plant of each direction is checked by tests: tools/thread_check_plants.sh.
"""
import pathlib
import subprocess
import sys

# Source file stem -> side.
UI = {"main", "ui", "drag", "fit", "render", "icons", "watch", "instance", "placement", "install",
      "updater", "update"}
CORE = {"core_thread", "host_win", "stub_core"}
SHARED = {"bridge", "snapshot", "plat_thread", "wtf8"}

# What the UI thread may call of the core side: starting and ending the
# thread, and setting up the host before the thread starts and freeing it
# after it ended.  wpw_host_win_ms_to_next_date, wpw_host_win_watch_folder
# and wpw_host_win_write_file are only handed to the core thread as pointers.
UI_MAY_USE = {
    "wpw_core_thread_start",
    "wpw_core_thread_join",
    "wpw_host_win_init",
    "wpw_host_win_free",
    "wpw_host_win_ms_to_next_date",
    "wpw_host_win_watch_folder",
    "wpw_host_win_write_file",
}

# update.c reads GitHub's list of releases with the core library's JSON
# parser (ARCH-1): pure functions over their own arena that touch no
# wp_core, called only in the update-check process (updater.c), never on
# the UI thread of the app.
UPDATE_MAY_USE = {"wp_json_parse", "wp_arena_new", "wp_arena_free"}


def symbols(nm, obj, flags):
    out = subprocess.run([nm, *flags, str(obj)], check=True, capture_output=True, text=True)
    names = set()
    for line in out.stdout.splitlines():
        parts = line.split()
        if parts:
            names.add(parts[-1])
    return names


def main():
    build = pathlib.Path(sys.argv[1])
    nm = sys.argv[2] if len(sys.argv) > 2 else "x86_64-w64-mingw32-nm"
    objs = {}
    for obj in build.rglob("*.obj"):
        stem = obj.name.split(".")[0]
        # The core library's own objects (core/src/ui.c is the core's frame,
        # not the shell's ui.c) are not the shell's.
        if "waypoint_core.dir" in obj.parts:
            continue
        if stem in UI | CORE | SHARED and "test_" not in str(obj):
            objs[stem] = obj
    missing = (UI | CORE | SHARED) - set(objs)
    if missing:
        print(f"thread_check: no object for {sorted(missing)} under {build}")
        return 1
    defined = {s: symbols(nm, o, ["-g", "--defined-only"]) for s, o in objs.items()}
    used = {s: symbols(nm, o, ["-u"]) for s, o in objs.items()}
    side_defs = {
        "ui": set().union(*(defined[s] for s in UI)),
        "core": set().union(*(defined[s] for s in CORE)),
    }
    # The core library itself is core side: every wp_ function of waypoint.h.
    bad = []
    for s in UI:
        for name in sorted(used[s] & side_defs["core"] - UI_MAY_USE):
            bad.append(f"UI {s} calls core-thread {name}")
        allowed = UPDATE_MAY_USE if s == "update" else set()
        for name in sorted(
            n for n in used[s] - allowed if n.startswith("wp_") or n.startswith("_wp_")
        ):
            bad.append(f"UI {s} calls the core: {name}")
    for s in CORE:
        for name in sorted(used[s] & side_defs["ui"]):
            bad.append(f"core-thread {s} calls UI {name}")
    for line in bad:
        print("thread_check:", line)
    if bad:
        return 1
    print(f"thread_check: ok ({len(objs)} objects)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
