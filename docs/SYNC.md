# Sync between devices

Waypoint has no server and no account. Each device writes its own log file
(`<install id>.log`) into one folder, and never writes to another
device's log. A sync tool copies that folder between devices, and each app
reads every device's log and merges them (spec 1.1, 1.5, 1.7). Two devices
that have read the same files show the same thing (spec S1). The sync tool
is Syncthing (spec/STACK.md). It is free, runs on your own devices, and
needs no cloud account.

## Setting it up (once)

1. **Windows:** install Syncthing (<https://syncthing.net/downloads/>; the
   "Syncthing Windows Setup" installer runs it in the background). Make a
   folder for it, for example `C:\Users\<you>\Sync\Waypoint`.
2. **Android:** install Syncthing-Fork (F-Droid:
   `com.github.catfriend1.syncthingfork`; maintained at
   <https://github.com/researchxxl/syncthing-android>). Give it the
   all-files access it asks for.
3. Pair the two devices in Syncthing (scan the QR code of one device's ID
   on the other), then share the Windows folder with the phone. On the
   phone, put it in shared storage, for example `Waypoint` (that is
   `/storage/emulated/0/Waypoint`).
4. **Waypoint on Windows:** Settings › Folder › Change, and pick the
   Syncthing folder.
5. **Waypoint on Android:** Settings › Folder › Change. Android first asks
   to allow Waypoint "access to all files" (Syncthing-Fork needs the same
   permission to share the folder); after you allow it, the folder picker
   opens. Pick the same folder as in step 3.

Changing the folder copies what the device already has into the new one
(spec 3.10), so tasks made before the setup are kept and spread to the
other device.

## Making it quick

Waypoint itself shows a synced change within a second or two of the file
arriving (it watches the folder). Almost all of the waiting is Syncthing's,
and its defaults favour battery over speed:

1. **Both devices, the Waypoint folder in Syncthing:** Edit › Advanced:
   keep "Watch for Changes" on, and set the "Full Rescan Interval" to `60`
   (the default is 3600 s: when the phone's change watching misses a file,
   that is up to an hour). In Actions › Advanced › Folders › Waypoint, set
   `fsWatcherDelayS` to `1` (default 10 s of collecting changes before it
   looks; Waypoint's files are tiny, so there is nothing to batch).
2. **Android, Syncthing-Fork:** it only syncs while it runs. In its
   Settings › Run conditions, turn off the limits you don't need (for
   example "only while charging", or Wi-Fi only if you want sync on mobile
   data too). In Android's Settings › Apps › Syncthing-Fork › Battery,
   choose "Unrestricted", so Android does not stop it in the background.
3. **Pair over the same network when you can:** at home both devices find
   each other directly (local discovery); elsewhere Syncthing may go
   through a relay, which is slower to connect.

With these, a change typically shows on the other device in a few seconds
while both are on and Syncthing is running. When the phone has been asleep,
Syncthing-Fork syncs when it is next allowed to run, and Waypoint on the
phone reads the folder as soon as it is opened.

## What you can expect

- An edit shows on the other device as soon as Syncthing has copied the
  file: both apps watch the folder for changes (Windows:
  `FindFirstChangeNotification`; Android: `FileObserver`). They also read
  it every 30 seconds and when the app comes back to the front.
- Devices that were offline catch up when they meet. Both can work while
  apart; nothing is lost.
- When both devices change the same field of the same task while apart
  (for example both rename it), the later change wins on both devices
  (spec 1.5). A device whose clock is far ahead makes its changes win; the
  app warns with "A device clock looks wrong" in Settings (spec 1.14).
- Settings › Devices lists every device that has written to the folder,
  with "last change today / yesterday / N days ago": a device whose last
  change is older than you expect has not synced.
- A conflict copy Syncthing makes (`….sync-conflict-….log`) is read like
  any log; it does no harm and can be deleted once both devices have read
  it.
- Never copy the app's private data to another device (no backup restore
  onto a new phone): each install needs its own id (spec 1.2).

## How it is checked

| What | Where |
|---|---|
| Merge rule, order of reading, clock skew, conflict copies, faults | TLA+ model `spec/WaypointStore.tla`; simulator kind `store-shared` (`harness/sim`) on the C core |
| Two devices end to end through the public API (add, tick, rename on both, work apart, 30-second pass, conflict copy) | `harness/ctests/sync_test.c` |
| Android shares a folder in shared storage with another app's user id, and shows a log that arrives while it runs within seconds | `shell/android/tools/folder_spike.sh`, on the API 34 emulator in CI (`android-shell.yml`) |
| Windows watches the folder | `shell/windows/src/watch.c`, `test_core_thread` |

Not checked in CI: Syncthing itself, and a real phone (a check by eye on a
device once Davy has set it up).
