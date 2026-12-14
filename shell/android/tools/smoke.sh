#!/bin/sh
# The smoke test on a running emulator or device (README.md): installs a
# debug app and its tests from APKS (default: Gradle's output), runs
# SmokeTest, and copies the PNGs it wrote into OUT.  Run from shell/android.
# Fails when the test fails or a PNG is missing (03-panel only where the
# core offers the panel).
set -eu
OUT=${1:-smoke}
APKS=${2:-app/build/outputs/apk}
mkdir -p "$OUT"
adb uninstall app.waypoint >/dev/null 2>&1 || true
adb uninstall app.waypoint.test >/dev/null 2>&1 || true
# -g: grant the notification permission, so its question never covers the app.
adb install -r -t -g "$APKS/debug/app-debug.apk"
adb install -r -t "$APKS/androidTest/debug/app-debug-androidTest.apk"
adb logcat -c || true
# Not through Gradle: connectedAndroidTest uninstalls the app, and its files with it.
adb shell am instrument -w -e class app.waypoint.SmokeTest \
    app.waypoint.test/androidx.test.runner.AndroidJUnitRunner | tee "$OUT/instrument.txt"
adb logcat -d > "$OUT/logcat.txt" || true
ok=true
grep -q '^OK (1 test)' "$OUT/instrument.txt" || ok=false
# The PNGs are copied also when the test failed: the last ones show where.
for n in 01-day 02-task 03-panel 04-todo 05-settings 06-focus 07-day-dark 08-drag 09-task-menu 10-deleted-toast 11-suggested 12-unfolded 13-add-sheet 14-month 15-timer 99-failed; do
    adb exec-out run-as app.waypoint cat "files/smoke/$n.png" > "$OUT/$n.png" 2>/dev/null || true
    # run-as writes its error to stdout when the file is not there.
    head -c 4 "$OUT/$n.png" | grep -q PNG || rm -f "$OUT/$n.png"
    if [ ! -s "$OUT/$n.png" ]; then
        rm -f "$OUT/$n.png"
        [ "$n" = 03-panel ] || [ "$n" = 11-suggested ] || [ "$n" = 12-unfolded ] || [ "$n" = 15-timer ] || [ "$n" = 99-failed ] && continue
        $ok || continue
        echo "smoke: $n.png missing" >&2
        exit 1
    fi
done
if ! $ok; then
    grep -E 'AndroidRuntime|[VDIWEF] waypoint' "$OUT/logcat.txt" | tail -150 || true
    echo "smoke: the test failed" >&2
    exit 1
fi
echo "smoke: PNGs in $OUT"
