Waypoint for Windows
====================

An early test build: tasks, the To-do list, days and their parts, steps,
lengths, priorities, icons and Settings.  Moving tasks between days
(the panel), Undo, the timer and "usually" come in later builds.

Unzip anywhere and run Waypoint.exe.  To keep it, install it: open a
Command Prompt in the unzipped folder and run

    Waypoint.exe --install

It copies itself to %LOCALAPPDATA%\Programs\Waypoint, adds Waypoint to the
Start Menu and starts it when you sign in.  To update, run the same
command from a newer zip (also while Waypoint is open; restart it after).
"Waypoint.exe --uninstall" removes it again and keeps your data.

Your data lives in %LOCALAPPDATA%\Waypoint; the folder that syncs is
chosen in Settings.

Windows SmartScreen warns on the first start because the build is not
signed: choose "More info", then "Run anyway".

Licences
--------
The fonts Figtree and Fraunces are bundled under the SIL Open Font
License 1.1 (FIGTREE-OFL.txt, FRAUNCES-OFL.txt).
