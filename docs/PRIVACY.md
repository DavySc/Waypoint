# What leaves your device

Waypoint has no account, no server and no cloud. Your plans live in plain
files on your own devices, and nothing about them is sent anywhere by
Waypoint. This page says exactly what the apps do on the network and where
your data is kept, so you can check it yourself.

`harness/tests/test_privacy.py` holds the code to this page: it fails when
any file outside the two update checks below uses a network API, or when
the Android app asks for a permission this page does not list.

## The one network call: the update check

The only thing either app sends over the network is a check for a newer
version of Waypoint, and the download of that version.

| | Windows | Android |
|---|---|---|
| Code | `shell/windows/src/updater.c` (WinHTTP), `update.c` | `shell/android/app/src/main/java/app/waypoint/Updater.kt`, `Updates.kt` |
| When | right at start, then every 24 hours | right at start, then once a day |
| Asks | `GET https://api.github.com/repos/DavySc/Waypoint/releases?per_page=30` | the same |
| Downloads | `Waypoint.exe` and `Waypoint.exe.sha256` of a newer `windows-*` release, from `github.com` | the APK and its `.sha256` of a newer `android-*` release, from `github.com` |
| Sends | the request line, `User-Agent: Waypoint-updater`, `Accept` headers | the request line, `User-Agent: Waypoint-Android`, `Accept` header |

No request carries anything about you: no task, title, time, install id,
device name, folder path, account or token. GitHub sees what any web
server sees: your IP address, the time and the user agent. Builds that are
not published releases (local, pull request and test builds) never check.
On Windows a run with `--data DIR` (the tests) never checks either.

## No telemetry

There is no analytics, crash reporting, advertising, tracking or usage
counting in Waypoint, and no third-party library that does it. The apps
do not open web pages or load fonts, images or anything else from the
network: the fonts are inside the app.

Two things the operating system does on its own are outside Waypoint:
Windows Error Reporting may offer to send a crash report to Microsoft when
any program crashes, and Android shows Waypoint's notifications through
the system. Android's cloud backup is switched off for Waypoint
(`android:allowBackup="false"` and `res/xml/no_backup.xml`), so Google
Drive never gets a copy of your data.

## Where your data is

- **Your plans** are log files (`<install id>.log`, one per device) in the
  folder chosen in Settings. Each line is a JSON text with a checksum
  (spec/SPEC.md 1.3): readable with any text editor, and yours to copy,
  back up or delete.
- **This device's name** (on Windows the computer name, on Android the
  device's model name) is written into your own log after a start when it
  has changed (spec 1.15), so every device that shares the folder shows it
  under "Devices" in Settings. It stays in the log's history after the
  computer is renamed. It never leaves the folder through Waypoint; your
  sync tool copies it like the rest of your plans.
- **App-private storage** holds the install id, the path of the folder,
  the timer snooze, a lock file, a cache rebuilt from the folder, the
  default folder `logs` and, on Windows, the window position (SPEC.md 1.2).
  Windows: `%LOCALAPPDATA%\Waypoint`. Android: the app's own storage, which
  other apps cannot read.
- **Updates** are kept in `%LOCALAPPDATA%\Waypoint\update` (Windows) or the
  app's no-backup folder (Android) until they are installed.

## Sync is yours too

Waypoint does not sync. When you want your plans on two devices, you point
both at one folder and let a sync tool of your choosing copy the files, for
example Syncthing (docs/SYNC.md). Syncthing copies the files straight
between your devices, encrypted; it may use its public discovery and relay
servers to find and reach them, which see device ids and IP addresses but
not your files. You can run without it and copy the folder by hand.

## Taking your data with you

Settings has **Export…**: it writes every visible task and step to one CSV
file (spec/SPEC.md section 12) that opens in any spreadsheet. The log files
themselves are always there in your folder too.

## Permissions (Android)

| Permission | Why |
|---|---|
| `MANAGE_EXTERNAL_STORAGE` | to read and write the log files in the folder you choose (it is shared with your sync tool) |
| `INTERNET` | the update check above, nothing else |
| `REQUEST_INSTALL_PACKAGES` | to install an update you said yes to |
| `POST_NOTIFICATIONS` | reminders, shown on this device only |
| `SCHEDULE_EXACT_ALARM` | reminders at the minute they are due, on this device |
| `USE_EXACT_ALARM` | the same, on Android versions that use this name |
| `RECEIVE_BOOT_COMPLETED` | to set the reminders again after the phone restarts |
| `VIBRATE` | a reminder may vibrate |

Only the update check uses `INTERNET`. The notification and alarm
permissions are listed ahead for reminders; none of them reaches the
network.
