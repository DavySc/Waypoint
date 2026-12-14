#!/usr/bin/env python3
"""The network check of docs/PRIVACY.md.

    python3 -I harness/build_checks/privacy_check.py

docs/PRIVACY.md promises that the only thing the apps send over the
network is the update check.  This holds that promise to the code:

- No source file of the core or the shells uses a network API, except the
  files of the update check (ALLOWED).  The core uses none at all.
- Every permission the Android manifest asks for is in the permissions
  table of docs/PRIVACY.md.

Exits 1 with the reasons when either fails.  Runs in the core job of
harness.yml, on every pull request.
"""
from __future__ import annotations

import os
import re
import sys
import xml.etree.ElementTree as ET

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PRIVACY = os.path.join(REPO, "docs", "PRIVACY.md")
MANIFEST = os.path.join(REPO, "shell", "android", "app", "src", "main", "AndroidManifest.xml")

# Source folders the apps are built from.  Tests are left out: they never
# ship.
ROOTS = ("core/src", "core/include", "shell/windows/src", "shell/android/src",
         "shell/android/app/src/main")
SUFFIXES = (".c", ".cpp", ".h", ".kt", ".java")

# The update check (docs/PRIVACY.md), the only files that may reach the network.
ALLOWED = {
    "shell/windows/src/updater.c",
    "shell/android/app/src/main/java/app/waypoint/Updater.kt",
}

# What a network call looks like in C on Windows or POSIX, in Kotlin or Java.
NETWORK = re.compile(
    r"\b(?:WinHttp\w+|InternetOpen\w*|InternetConnect\w*|HttpOpenRequest\w*|URLDownloadToFile\w*"
    r"|WSAStartup|getaddrinfo|gethostbyname|socket\s*\(|curl_easy_\w+"
    r"|HttpURLConnection|HttpsURLConnection|URLConnection|openConnection|java\.net\.Socket"
    r"|OkHttp\w*|okhttp3|Retrofit|ktor|WebView|DownloadManager|Firebase\w*|Analytics\w*"
    r"|Crashlytics|Sentry|ShellExecute\w*|ACTION_VIEW)\b"
    r"|#\s*include\s*<(?:winhttp|wininet|winsock2?|ws2tcpip|sys/socket|netdb|curl/curl)\.h>"
    r"|pragma\s+comment\s*\(\s*lib\s*,\s*\"(?:winhttp|wininet|ws2_32)")
COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)

ANDROID_NS = "{http://schemas.android.com/apk/res/android}"
PERMISSION_ROW = re.compile(r"^\|\s*`([A-Z_]+)`\s*\|", re.M)


def network_uses(root: str = REPO) -> list[str]:
    """Each use of a network API outside ALLOWED, as "path:line: text"."""
    found = []
    for top in ROOTS:
        for folder, _, files in os.walk(os.path.join(root, top)):
            for name in sorted(files):
                if not name.endswith(SUFFIXES):
                    continue
                path = os.path.join(folder, name)
                rel = os.path.relpath(path, root).replace(os.sep, "/")
                if rel in ALLOWED:
                    continue
                with open(path, encoding="utf-8", errors="replace") as f:
                    text = f.read()
                # Comments may name what is not used; keep the line numbers.
                code = COMMENT.sub(lambda m: "\n" * m.group(0).count("\n"), text)
                for n, line in enumerate(code.splitlines(), 1):
                    m = NETWORK.search(line)
                    if m:
                        found.append(f"{rel}:{n}: {m.group(0)}")
    return found


def manifest_permissions(path: str = MANIFEST) -> list[str]:
    tree = ET.parse(path)
    out = []
    for el in tree.getroot().iter():
        if el.tag in ("uses-permission", "uses-permission-sdk-23"):
            name = el.get(ANDROID_NS + "name", "")
            out.append(name.rsplit(".", 1)[-1])
    return out


def listed_permissions(path: str = PRIVACY) -> set[str]:
    with open(path, encoding="utf-8") as f:
        text = f.read()
    part = text.split("## Permissions (Android)", 1)
    return set(PERMISSION_ROW.findall(part[1])) if len(part) == 2 else set()


def problems(root: str = REPO) -> list[str]:
    out = [f"network API outside the update check (docs/PRIVACY.md): {u}"
           for u in network_uses(root)]
    listed = listed_permissions(os.path.join(root, "docs", "PRIVACY.md"))
    manifest = os.path.join(root, os.path.relpath(MANIFEST, REPO))
    for p in manifest_permissions(manifest):
        if p not in listed:
            out.append(f"Android permission {p} is not in the table of docs/PRIVACY.md")
    for rel in ALLOWED:
        if not os.path.exists(os.path.join(root, rel)):
            out.append(f"{rel} is gone: update ALLOWED and docs/PRIVACY.md")
    return out


def main() -> int:
    found = problems()
    for line in found:
        print(line)
    if not found:
        print("privacy: only the update check reaches the network")
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main())
