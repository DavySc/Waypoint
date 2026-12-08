"""What the random comparison needs of "an implementation under test"
(HARNESS.md layer 3).

An `Implementation` object is one process of one install.  It is started
on the four fake interfaces (harness/fakes/interfaces.py), is given the
events a shell reports, and says what it shows.  Nothing else is asked of
it: the bytes of the folders are read from the fakes directly.

    start(clock, rng, private, disk)    start-up (SPEC.md 1.8, 10.1)
    close()                             the process ends
    press(name, *args)                  a user action (reference/views.py
                                        lists the controls)
    field_changed(field, content, before=None)
                                        0.7; `field` is (kind, which) as
    field_enter(field)                  in reference/fields.py; `before`,
                                        the field's text when the user made
                                        input that had to wait (0.1)

Every press names what the user used as the screen showed it (STACK.md):
the item, and for "Undo" the slot stamp; a press can name a control of
an earlier screen (0.1).
    read_pass()                         a file in the folder has changed
    thirty_seconds_passed()             1.8, 1.10
    time_passed()                       the clock reached the screen's
                                        `next_change`, or the local date,
                                        the time zone or the clock changed
                                        (6.5, 9.1, 1.14)
    screen()                            everything shown, as plain data
                                        (the shape is in reference/screen.py);
                                        {"exit": reason} once the app has
                                        ended (1.9, 1.13, 3.10)

The lock of 1.13 is released by whoever ends the process (the world of
world.py), as a shell's operating system does.

Two names say where the implementation keeps the install id (16 hex
digits in ASCII) and the path of the folder (UTF-8) in app-private
storage (1.2).  The comparison needs them to plant lines in the own log,
to deliver files into the folder in use, and to take the install id away
(10.1, "a start that finds no install id").
"""

from harness.reference.storage import App


class Implementation:
    """The interface.  One object is one process."""

    INSTALL_ID_KEY = "install id"
    FOLDER_KEY = "folder"

    def start(self, clock, rng, private, disk):
        raise NotImplementedError

    def close(self):
        raise NotImplementedError

    def press(self, name, *args):
        raise NotImplementedError

    def field_changed(self, field, content, before=None):
        raise NotImplementedError

    def field_enter(self, field):
        raise NotImplementedError

    def read_pass(self):
        raise NotImplementedError

    def thirty_seconds_passed(self):
        raise NotImplementedError

    def time_passed(self):
        raise NotImplementedError

    def screen(self):
        raise NotImplementedError


class Reference(Implementation):
    """The Python reference, or a planted-bug variant of it: any class
    with the constructor and the events of `storage.App`."""

    def __init__(self, new_app=App):
        self.new_app = new_app
        self.app = None

    def start(self, clock, rng, private, disk):
        self.app = self.new_app(clock, rng, private, disk)

    def close(self):
        self.app = None

    def press(self, name, *args):
        self.app.press(name, *args)

    def field_changed(self, field, content, before=None):
        self.app.field_changed(field, content, before)

    def field_enter(self, field):
        self.app.field_enter(field)

    def read_pass(self):
        self.app.read_pass()

    def thirty_seconds_passed(self):
        self.app.thirty_seconds_passed()

    def time_passed(self):
        self.app.time_passed()

    def screen(self):
        return self.app.screen()


def reference(new_app=App):
    """A factory of processes of the reference (or of a variant of it),
    as `World` wants it."""
    return lambda: Reference(new_app)
