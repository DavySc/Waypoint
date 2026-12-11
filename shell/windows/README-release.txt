Waypoint for Windows
====================

An early test build: tasks, the To-do list, days and their parts, steps,
lengths, priorities, icons and Settings.  Moving tasks between days
(the panel), Undo, the timer and "usually" come in later builds.

Unzip anywhere and run Waypoint.exe.  To keep it, install it: open a
Command Prompt in the unzipped folder and run

    Waypoint.exe --install

It copies itself to %LOCALAPPDATA%\Programs\Waypoint, adds Waypoint to the
Start Menu and starts it when you sign in.
"Waypoint.exe --uninstall" removes it again and keeps your data.

Updates
-------
Waypoint updates itself.  A minute after it starts, and then once a day,
it looks for a newer build on github.com/DavySc/Waypoint/releases and
downloads it in the background.  It keeps the download only when its
SHA-256 matches the one published with it.  Then a note at the bottom of
the window offers "Restart"; otherwise the new build goes in the next time
Waypoint starts.  Your data is never touched.  What the last check did is
in %LOCALAPPDATA%\Waypoint\update\update.log.

Running --install from a newer zip still works, also while Waypoint is
open (restart it after).

Your data lives in %LOCALAPPDATA%\Waypoint; the folder that syncs is
chosen in Settings.

Windows SmartScreen warns on the first start because the build is not
signed: choose "More info", then "Run anyway".

Licences
--------
The fonts Figtree and Fraunces are bundled under the SIL Open Font
License 1.1 (FIGTREE-OFL.txt, FRAUNCES-OFL.txt).
