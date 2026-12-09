#!/bin/sh
# The smoke test on a running emulator or device (README.md): installs the
# debug app and its tests, runs SmokeTest, and copies the PNGs it wrote
# into OUT.  Run from shell/android after ./gradlew assembleDebug
# assembleDebugAndroidTest.  Fails when the test fails or a PNG is missing.
set -eu
OUT=${1:-smoke}
mkdir -p "$OUT"
adb install -r -t app/build/outputs/apk/debug/app-debug.apk
adb install -r -t app/build/outputs/apk/androidTest/debug/app-debug-androidTest.apk
adb logcat -c || true
# Not through Gradle: connectedAndroidTest uninstalls the app, and its files with it.
adb shell am instrument -w -e class app.waypoint.SmokeTest \
    app.waypoint.test/androidx.test.runner.AndroidJUnitRunner | tee "$OUT/instrument.txt"
adb logcat -d > "$OUT/logcat.txt" || true
grep -q '^OK (1 test)' "$OUT/instrument.txt"
for n in 01-day 02-task 03-panel 04-todo 05-settings 06-day-dark; do
    adb exec-out run-as app.waypoint cat "files/smoke/$n.png" > "$OUT/$n.png"
    test -s "$OUT/$n.png"
done
echo "smoke: all six PNGs in $OUT"
