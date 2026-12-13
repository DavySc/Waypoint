#!/bin/sh
# The folder spike (docs/PLAN.md side task, spec/STACK.md open point 1), on
# a running emulator or device: can Waypoint and a sync tool share a folder
# in shared storage?  The adb shell stands in for the sync tool: it is
# another user id, as Syncthing-Fork is, and it writes files in shared
# storage as Syncthing does (a temporary name, then a rename).
#
#   1. Waypoint gets all-files access (what "Change" in Settings asks for),
#      and its folder is set to /storage/emulated/0/WaypointSync.
#   2. Before the start, "another device" leaves a log with a task for
#      today there: Waypoint must show it, and write its own log there,
#      which the other user id must be able to read.
#   3. While Waypoint runs, a second device's log comes in: Waypoint must
#      show its task well before the 30-second read pass (the folder watch,
#      spec 1.8).
#
# Installs the debug app (real core) from APKS.  Run from shell/android.
set -eu
APKS=${1:-app/build/outputs/apk}
OUT=${2:-spike}
SYNC=/storage/emulated/0/WaypointSync
mkdir -p "$OUT"

fail() {
    adb logcat -d > "$OUT/logcat.txt" 2>/dev/null || true
    grep -E 'AndroidRuntime|[VDIWEF] waypoint' "$OUT/logcat.txt" | tail -80 || true
    echo "folder spike: $*" >&2
    exit 1
}

# One valid log line (spec 1.3) of install DEVICE: a task TITLE (id TASK)
# on DAY's "Anytime" part, stamped now.
line() {
    python3 -I - "$1" "$2" "$3" "$4" <<'EOF'
import json, sys, time, zlib
device, task, title, day = sys.argv[1:]
now = int(time.time() * 1000)
j = json.dumps({"l": now, "c": 0, "d": device, "w": [
    [task, "created", now],
    [task, "title", title],
    [task, "place", {"day": day, "part": 0, "start": None, "at": now}],
]}, separators=(",", ":"), ensure_ascii=False)
sys.stdout.write("%08x %s\n" % (zlib.crc32(j.encode()) & 0xffffffff, j))
EOF
}

# As the sync tool: write NAME in the shared folder from stdin, under a
# temporary name first, then rename it.
deliver() {
    adb shell "cat > $SYNC/.syncthing.$1.tmp && mv $SYNC/.syncthing.$1.tmp $SYNC/$1"
}

shows() {
    adb shell uiautomator dump /sdcard/window.xml >/dev/null 2>&1 || return 1
    adb shell cat /sdcard/window.xml | grep -q "$1"
}

adb uninstall app.waypoint >/dev/null 2>&1 || true
# -g: grant the notification permission, so its question never covers the app.
adb install -r -t -g "$APKS/debug/app-debug.apk"
adb logcat -c || true

# A first start makes the install id (spec 10.1: a first run stores the
# default folder in place of any stored path), so the folder is set after it.
adb shell am start -W -n app.waypoint/.MainActivity >/dev/null
sleep 3
adb shell am force-stop app.waypoint
adb shell appops set app.waypoint MANAGE_EXTERNAL_STORAGE allow
adb shell "rm -rf $SYNC && mkdir -p $SYNC"
adb shell "run-as app.waypoint sh -c 'printf %s $SYNC > files/folder'"

DAY=$(adb shell date +%F | tr -d '\r')
line 00000000000000cc t00000000000000c1 "Spike task from the laptop" "$DAY" | deliver 00000000000000cc.log

adb shell am start -W -n app.waypoint/.MainActivity >/dev/null
sleep 5
adb shell pidof app.waypoint >/dev/null || fail "the app is not running"
adb shell ls -la "$SYNC" | tee "$OUT/folder.txt"
own=$(adb shell ls "$SYNC" | tr -d '\r' | grep -E '^[0-9a-f]{16}\.log$' | grep -v 00000000000000cc || true)
[ -n "$own" ] || fail "Waypoint wrote no log of its own in $SYNC"
adb shell "cat $SYNC/$own" >/dev/null || fail "the sync tool's user id cannot read $own"
shows "Spike task from the laptop" || fail "the task of the log that was there at the start is not shown"
echo "folder spike: Waypoint reads and writes $SYNC ($own)"

line 00000000000000dd t00000000000000d1 "Spike task from the tablet" "$DAY" | deliver 00000000000000dd.log
seen=false
for _ in 1 2 3 4 5 6 7 8; do
    sleep 1
    if shows "Spike task from the tablet"; then seen=true; break; fi
done
$seen || fail "a log that came in while the app ran is not shown within 8 seconds (folder watch)"
echo "folder spike: a log the sync tool brought in showed within seconds"
adb exec-out screencap -p > "$OUT/spike.png" || true
adb logcat -d > "$OUT/logcat.txt" 2>/dev/null || true
echo "folder spike: passed"
