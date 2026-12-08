"""The world a sequence runs in: two devices, each with its own four fakes
and one install of the implementation under test.

Every implementation that is compared gets a world of its own, and every
world is given exactly the same **operations**.  An operation is a plain
tuple; its first entry is its kind:

    ("press", dev, name, *args)          the events of adapter.py
    ("field_changed", dev, field, content)    with `before` added: input
                                         that had to wait (0.1, 0.7)
    ("field_enter", dev, field)
    ("read_pass", dev)
    ("thirty", dev)
    ("advance", ms)                      every clock goes forward; on the
                                         way each shell calls time_passed at
                                         each local midnight and at the
                                         screen's `next_change` (9.1, 6.5)
    ("jump", dev, now_ms)                one clock is set; its shell calls
                                         time_passed
    ("zone", dev, offset_min)            the device's time zone changes; its
                                         shell calls time_passed
    ("deliver", dev, name, data)         the sync tool puts this content in
                                         place of a file in the folder in use
    ("append", dev, name, data)          bytes are added to a file behind
                                         the app
    ("remove", dev, name)                a file vanishes from the folder
    ("damage", dev, name, offset)        one byte of a file is changed on disk
    ("fault", dev, what, *args)          a fault of the fakes is set
    ("restart", dev)                     the app is closed and started
    ("power", dev)                       the power goes off: the app ends
                                         without closing, what it appended
                                         and did not flush is lost; started
    ("reinstall", dev, key)              closed; "install id" or "folder" is
                                         taken out of app-private storage;
                                         started (10.1)
    ("second", dev)                      a second process is started while
                                         the first runs (1.13)

After an operation `observe()` gives what the comparison looks at: what
each install shows and the bytes of every file in every folder.  An app
that has ended with "restart" (3.10 step 3) is started again there, as
its shell would.
"""

import datetime

DAY_MS = 86_400_000

from harness.fakes.interfaces import (
    FakeClock, FakeDisk, FakePrivateStorage, FakeRandom)

DEVICES = 2
START = (datetime.date(2026, 12, 7) - datetime.date(1970, 1, 1)).days \
    * 86_400_000 + 9 * 3_600_000        # a Monday, nine in the morning
SKEW = 90_000                           # the second device's clock is ahead
OFFSETS = (0, -600)                     # minutes from UTC: there it is still Sunday

# The folders of a device, for 3.10.  The first is the default folder,
# which the app creates; the last does not exist.
PATHS = ("/private/logs", "/shared/a", "/shared/b", "/shared/read-only",
         "/missing")

FAULTS = ("fail_append", "fail_flush", "tear_append", "fail_cache",
          "delete_cache", "available", "read_only", "unreadable_own",
          "fail_create")


class Device:
    def __init__(self, index):
        self.index = index
        self.clock = FakeClock(now_ms=START + index * SKEW,
                               utc_offset_min=OFFSETS[index])
        self.rng = FakeRandom(1000 + index)
        self.private = FakePrivateStorage()
        self.disk = FakeDisk()
        for path in PATHS[1:-1]:
            self.disk.create(path)
        self.disk.folders["/shared/read-only"].read_only = True
        self.app = None                 # the running process
        self.second = None              # what a second process showed


class World:
    def __init__(self, new_process):
        """`new_process()` gives an `Implementation` that is not started."""
        self.new_process = new_process
        self.devices = [Device(i) for i in range(DEVICES)]
        for device in self.devices:
            self._start(device)

    # ---- processes ---------------------------------------------------------

    def _start(self, device):
        device.private.release_lock()
        device.app = self.new_process()
        device.app.start(device.clock, device.rng, device.private, device.disk)

    def _close(self, device):
        device.app.close()
        device.app = None

    def _key(self, name):
        proto = self.new_process()
        return {"install id": proto.INSTALL_ID_KEY, "folder": proto.FOLDER_KEY}[name]

    def install_id(self, dev):
        """The install id of a device, as text; None before a first run."""
        raw = self.devices[dev].private.get(self._key("install id"))
        return None if raw is None else raw.decode("ascii")

    def folder(self, dev):
        """The fake folder a device has in use, or None when it does not
        exist."""
        device = self.devices[dev]
        raw = device.private.get(self._key("folder"))
        if raw is None:
            return None
        return device.disk.folders.get(raw.decode("utf-8"))

    # ---- one operation -----------------------------------------------------

    @staticmethod
    def touched(op):
        """The devices an operation can change anything on."""
        return range(DEVICES) if op[0] == "advance" else (op[1],)

    def _time_passes(self, device, until):
        """The shell of a device while its clock goes on to `until`: it
        calls time_passed when the local date changes and when the clock
        reaches the `next_change` of the screen."""
        clock = device.clock
        while True:
            local = clock.now() + clock.utc_offset_min * 60_000
            due = (local // DAY_MS + 1) * DAY_MS - clock.utc_offset_min * 60_000
            shown = device.app.screen()
            if "exit" not in shown and shown["next_change"] is not None \
                    and shown["next_change"] > clock.now():
                # (one that is not ahead is a difference the comparison
                # shows; it must not hold the clock here)
                due = min(due, shown["next_change"])
            if due > until:
                break
            clock.jump_to(due)
            if "exit" not in shown:
                device.app.time_passed()
        clock.jump_to(until)

    def apply(self, op):
        kind = op[0]
        if kind == "advance":
            for device in self.devices:
                self._time_passes(device, device.clock.now() + op[1])
            return
        device = self.devices[op[1]]
        device.second = None
        app = device.app
        if kind == "press":
            app.press(op[2], *op[3:])
        elif kind == "field_changed":
            app.field_changed(tuple(op[2]), *op[3:])
        elif kind == "field_enter":
            app.field_enter(tuple(op[2]))
        elif kind == "read_pass":
            app.read_pass()
        elif kind == "thirty":
            app.thirty_seconds_passed()
        elif kind in ("jump", "zone"):
            if kind == "jump":
                device.clock.jump_to(op[2])
            else:
                device.clock.utc_offset_min = op[2]
            if "exit" not in app.screen():
                app.time_passed()
        elif kind in ("deliver", "append", "remove", "damage"):
            folder = self.folder(op[1])
            if folder is None:
                return
            if kind == "damage":
                if op[3] < len(folder.files.get(op[2], b"")):
                    folder.damage(op[2], op[3], folder.files[op[2]][op[3]] ^ 1)
                return
            if kind == "deliver":
                folder.deliver(op[2], op[3])
            elif kind == "append":
                folder.files.setdefault(op[2], bytearray()).extend(op[3])
            else:
                folder.remove(op[2])
        elif kind == "fault":
            self._fault(device, op[1], op[2], op[3:])
        elif kind in ("fault_at", "put", "unreadable"):
            # A folder by its path (None: the one in use): a fault there,
            # a file put there, a file that cannot be read from an offset
            # on (None: it can be read again).
            folder = self.folder(op[1]) if op[2] is None else device.disk.folders.get(op[2])
            if folder is None:
                return
            if kind == "fault_at":
                setattr(folder, op[3], op[4])
            elif kind == "put":
                folder.files[op[3]] = bytearray(op[4])
            elif op[4] is None:
                folder.unreadable.discard(op[3])
                folder.unreadable_from.pop(op[3], None)
            elif op[4] == 0:
                folder.unreadable.add(op[3])
            else:
                folder.unreadable_from[op[3]] = op[4]
        elif kind == "restart":
            self._close(device)
            self._start(device)
        elif kind == "power":
            # The process ends at once, without closing; what it appended
            # and did not flush is not on disk (1.12 step 5).
            device.app = None
            for folder in device.disk.folders.values():
                folder.power_cut()
            self._start(device)
        elif kind == "reinstall":
            self._close(device)
            device.private.delete(self._key(op[2]))
            self._start(device)
        elif kind == "second":
            second = self.new_process()
            second.start(device.clock, device.rng, device.private, device.disk)
            device.second = second.screen()
            second.close()
        else:
            raise ValueError("no such operation: %r" % (op,))

    def _fault(self, device, dev, what, args):
        folder = self.folder(dev)
        private = device.private
        if what == "fail_cache":
            private.fail_cache, private.fail_cache_after = args
        elif what == "delete_cache":
            private.delete_cache()
        elif what == "fail_create":
            device.disk.fail_create = args[0]
        elif what in ("gone", "back"):
            # The folder in use is deleted with all it holds; later a
            # folder of that path is there again, empty.
            raw = private.get(self._key("folder"))
            if raw is not None:
                path = raw.decode("utf-8")
                if what == "gone":
                    device.disk.folders.pop(path, None)
                elif path not in device.disk.folders and path != PATHS[-1]:
                    device.disk.create(path)
        elif folder is None:
            pass
        elif what in ("fail_append", "fail_flush", "tear_append"):
            setattr(folder, what, args[0])
        elif what in ("available", "read_only"):
            setattr(folder, what, args[0])
        elif what == "unreadable_own":
            own = self.install_id(dev) + ".log"
            (folder.unreadable.add if args[0] else folder.unreadable.discard)(own)
        else:
            raise ValueError("no such fault: %r" % (what,))

    # ---- what is compared --------------------------------------------------

    def observe(self, dev):
        """What one device shows and holds: (screen, second process's
        screen or None, {folder path: {file name: bytes}})."""
        device = self.devices[dev]
        screen = device.app.screen()
        if screen == {"exit": "restart"}:
            # 3.10 step 3: the app closes and starts again.
            self._close(device)
            self._start(device)
            screen = device.app.screen()
        files = {path: {name: bytes(data) for name, data in folder.files.items()}
                 for path, folder in device.disk.folders.items()}
        return screen, device.second, files
