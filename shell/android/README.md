# Waypoint for Android (the shell)

Kotlin and Jetpack Compose, calling the core through JNI (`spec/STACK.md`).
The shell draws the `wp_screen` the core returns and passes user actions
in; no rule of `spec/SPEC.md` lives here. docs/PLAN.md: M9.

```
cd shell/android
./gradlew assembleDebug testDebugUnitTest      # the app (NDK r27c) and the Kotlin unit tests
./tools/smoke.sh OUT                           # on an emulator or device: taps through every view, PNGs in OUT
cmake -S . -B ../../build/android-shell && ctest --test-dir ../../build/android-shell   # native checks on Linux
```

CI: `.github/workflows/android-shell.yml` (native checks under ASan/UBSan
and TSan; the Gradle build and unit tests; the smoke test on an API 34
emulator, its six PNGs and the debug APK as artifacts). Its
`android-green` job is the one status of that workflow. No release
builds yet.

## Which core

`WPA_CORE=stub` (the default; Gradle: `-Pwaypoint.core=core` to switch)
links the Windows shell's `shell/windows/stub/stub_core.c`: every function
of `core/include/waypoint.h` over a few sample tasks in memory. It is not
the rule book and saves nothing. `core` links the real core once it
implements the API. The debug APK of CI runs on the stub: for
development only, not for Davy (no sample-data builds, 2026-12-08).

## Layers

| Part | Thread | What |
|---|---|---|
| `src/jni.c` | UI | The JNI glue, one thin file (STYLE.md CONV-10): start, post, take the newest screen |
| `src/screen_codec.c` | UI | A taken screen as one byte array for Kotlin (format in its header) |
| `src/host_posix.c` | core | The four interfaces of `waypoint.h` on POSIX files |
| `shell/windows/src/core_thread.c`, `bridge.c`, `snapshot.c`, `plat_thread.c` | both | The Windows shell's core thread and queues, built here unchanged on pthreads |
| `app/.../CoreBridge.kt` | UI | Natives, the action codes, the newest screen as Compose state |
| `app/.../ScreenCodec.kt`, `Screen.kt` | UI | The bytes back into immutable Kotlin values |
| `app/.../ui/*.kt` | UI | Compose: the three views, the task view, panel, note and question; tokens and icons |
| `app/.../WaypointApp.kt`, `MainActivity.kt` | UI | Starts the core once per process; date and time broadcasts; the folder picker; ending the app |

## The core thread: the ARCH-3 contract (CONV-12)

The core thread, its two queues and the screen copy are the Windows
shell's own files (`shell/windows/README.md` has the six items), compiled
for Android unchanged: the same code, so the same TLA+ model
(`shell/windows/model/ShellQueues.tla`), thread-separation check and
ThreadSanitizer tests cover both apps. What is Android's own:

- *Alive only while needed.* The core thread is started once per process
  (`WaypointApp`), not per activity, so turning the phone does not reopen
  the core or retake the lock (1.13). It lives as long as the process.
- *No memory both sides can write.* The UI thread takes a snapshot, encodes
  it to bytes and frees it in one JNI call; Kotlin decodes the bytes into
  immutable values. Action texts are copied out of Java strings into the
  action, which the queue moves.
- *The core thread wakes the UI through the event loop.* Its only call
  into Kotlin is `CoreBridge.onWake`, which posts to the main looper.
  `jni.c` refuses `post` and `take` from any thread but the one that
  started it.
- `tests/test_native.c` runs the POSIX host, the core thread on the stub,
  the bridge and the codec end to end under ASan and TSan, including JNI's
  form of text past U+FFFF (CONV-11).

## The format between C and Kotlin

`src/screen_codec.h` defines it. `tests/test_codec.c` checks the encoder's
bytes for a screen that uses every field against `tests/golden/screen.bin`
(and an exit snapshot against `exit.bin`); `ScreenCodecTest.kt` decodes
the same files and checks every value. Change both sides and regenerate
with `test_codec tests/golden --write`.

## Decisions taken here

- **One byte array per screen** across JNI rather than building Kotlin
  objects in C: `jni.c` stays thin, both ends are tested against one golden
  file, and Kotlin decodes real UTF-8 (JNI's `NewStringUTF` takes modified
  UTF-8). Text into the core goes as JNI's modified UTF-8, which the core
  accepts (waypoint.h, CONV-11).
- **Action codes are jni.c's own list** (`KINDS`), mirrored by `Act` in
  Kotlin, so a new kind in `shell/windows/src/action.h` cannot shift them.
- **Views:** To-do, Day and Settings in a bar at the bottom, as the phone
  canvas places To-do and Today; the canvas's Focus tab and week strip are
  not in the rule book (10.2), so the Day view has previous, Today and next
  controls. The task view, the panel, a note and the question are sheets
  from the bottom; Back closes the one on top as its close control would.
- **Fields** are Compose text fields. Every change is reported as input,
  with `before` while an action is waiting (as the Windows shell); the
  field takes the screen's content whenever nothing is waiting.
- **Start time** uses the system's time picker; **put on a day** steps a
  day picker the shell holds (ISO dates, as the core names days).
- **Fonts** are the Windows shell's `Figtree.ttf` and `Fraunces.ttf`
  (variable fonts), shipped as assets from `shell/windows/fonts`.
- **Folder** (3.10): the default folder is `files/logs` in the app's own
  storage. "Change" asks for all-files access (Android 11+), then shows
  the system's folder picker and passes the chosen folder as a path; the
  core opens it with plain file calls. Whether Syncthing-Fork and Waypoint
  can share such a folder is STACK.md's open point 1 (PLAN's folder spike).
- **No backup**: the install id (1.2) must not be restored onto another
  device; the cache is rebuilt from the folder.
- **Reads:** the core thread's 30-second read pass, and one when the app
  comes back to the front. A `FileObserver` comes with the real core.

## Not done yet

Dragging cards (3.6) and steps (3.8) (the task view has the controls);
design tokens generated from one file (STACK.md); the real core; a
release build and signing; a check by eye on a real phone.
