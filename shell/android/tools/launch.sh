#!/bin/sh
# Installs a release APK on a running emulator or device, starts it and
# checks that it is still running five seconds later (the release build is
# not the one SmokeTest drives).  Run from shell/android.
set -eu
APK=$1
adb uninstall app.waypoint >/dev/null 2>&1 || true
adb install -r -g "$APK"
adb logcat -c || true
adb shell am start -W -n app.waypoint/.MainActivity
sleep 5
if ! adb shell pidof app.waypoint >/dev/null; then
    adb logcat -d | tail -200
    echo "launch: the release build is not running" >&2
    exit 1
fi
echo "launch: the release build runs"
