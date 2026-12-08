#!/usr/bin/env python3
"""Run the C checks of an Android build on a device or emulator (H10b).

    android_ctest.py BUILD_DIR

BUILD_DIR is a CMake build made with the NDK's toolchain file.  The
vectors are written on the host (the `vectors` test is Python); every
other test's executable and the vector directory are pushed with adb to
/data/local/tmp/waypoint, and each test runs there with its own
arguments, host paths under BUILD_DIR mapped to the device.  Exit 1 when
any test fails, 2 when the harness itself fails (TEST-7).
"""
import json
import os
import subprocess
import sys

DEVICE = "/data/local/tmp/waypoint"


def run(cmd, **kw):
    print("+ " + " ".join(cmd), flush=True)
    return subprocess.run(cmd, **kw)


def adb(*args, check=True):
    out = run(["adb", *args], capture_output=True, text=True)
    if check and out.returncode != 0:
        print(out.stdout + out.stderr)
        print("HARNESS ERROR: adb %s failed" % args[0])
        sys.exit(2)
    return out


def main(argv):
    if len(argv) != 2:
        raise SystemExit(__doc__)
    build = os.path.realpath(argv[1])
    shown = run(["ctest", "--test-dir", build, "--show-only=json-v1"],
                capture_output=True, text=True, check=True)
    tests = json.loads(shown.stdout)["tests"]
    if run(["ctest", "--test-dir", build, "-R", "^vectors$", "--output-on-failure"]).returncode:
        print("HARNESS ERROR: the vectors could not be written")
        return 2

    def on_device(arg):
        path = os.path.realpath(arg) if os.path.isabs(arg) else None
        if path and (path == build or path.startswith(build + os.sep)):
            return DEVICE + "/" + os.path.relpath(path, build).replace(os.sep, "/")
        return arg

    adb("wait-for-device")
    adb("shell", "rm -rf %s && mkdir -p %s" % (DEVICE, DEVICE))
    adb("push", os.path.join(build, "vectors"), DEVICE + "/vectors")
    failed, ran = [], 0
    for t in tests:
        if t["name"] == "vectors":
            continue
        exe, *args = t["command"]
        remote = on_device(exe)
        if remote == exe:
            print("HARNESS ERROR: test %s does not run a program of the build: %s" % (t["name"], exe))
            return 2
        adb("shell", "mkdir -p " + os.path.dirname(remote))
        adb("push", exe, remote)
        adb("shell", "chmod 755 " + remote)
        line = " ".join([remote] + [on_device(a) for a in args])
        out = adb("shell", "cd %s && %s; echo \"exit=$?\"" % (DEVICE, line), check=False)
        text = out.stdout.rstrip()
        status = text.rsplit("exit=", 1)[-1] if "exit=" in text else "?"
        print(text)
        ran += 1
        if status != "0":
            failed.append("%s (exit %s)" % (t["name"], status))
    print("android: %d tests, %d failed%s" % (ran, len(failed),
                                              ": " + ", ".join(failed) if failed else ""))
    if ran == 0:
        print("HARNESS ERROR: no test ran")
        return 2
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
