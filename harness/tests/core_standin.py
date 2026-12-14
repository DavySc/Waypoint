"""The reference behind the Python face of the core adapter, for the
harness's own tests of what H12b and H15b add (docs/PLAN.md).

harness/compare/core_adapter.py `Core` is one process of the C core,
called through ctypes.  The replays (CoreReplayInstall) and the
simulator (harness/sim/core.py CoreInstall) use only its Python methods.
`ReplayStandIn` and `SimStandIn` have those methods, answered by the
reference the way waypoint_test.h says the core answers them: values as
JSON text, the arguments of a user action through the JSON array the
core is given, the new id only for create_task and create_step.  So the
replays and the simulator runs that will take the core can be run, and
shown to pass and to catch planted bugs, before the core has M4.  The
ctypes layer under these methods is checked against a C stub in
test_core_m4.py.
"""

import json

from harness.compare import core_adapter as ca
from harness.compare.adapter import Reference
from harness.reference.install import Install
from harness.reference.line import value_text
from harness.reference.storage import App
from harness.sim.adapter import ReferenceHost
from harness.sim.core import CoreHost

RESULT = ("create_task", "create_step")     # the actions whose result is returned


class _M4:
    """The calls of waypoint_test.h that M4 adds, over `self.app`."""

    calls = 0

    def value(self, item, field):
        return value_text(self.app.value(item, field))

    def day(self, day):
        text, amber = self.app.day_line(day)
        return self.app.free(day), text, amber

    def offers(self, day):
        return [{"task": o["task"], "blue": o["blue"]} for o in self.app.offers(day)]

    def undo_offered(self, task, field):
        if field not in ca.UNDO_FIELDS:
            raise ValueError("the core refused an argument as invalid")
        return self.app.undo_offered(task, field)

    def user_action(self, name, *args):
        self.calls += 1
        args = json.loads(ca.action_args_json(name, args))
        if self.exit is not None:
            return None
        result = getattr(self.app, name)(*args)
        return result if name in RESULT else None

    def newest_lc(self):
        return self.app.newest_lc()


class ReplayStandIn(_M4):
    """For CoreReplayInstall: the reference Install (no folder: lines
    reach it with apply_line, as wp_test_apply_line), started with the
    install id of the first random draw, as wp_open takes it."""

    exit = None

    def __init__(self, new_install=Install):
        self.new_install = new_install

    def start(self, clock, rng, private, disk):
        self.app = self.new_install(rng.bytes(8).hex(), clock, rng)

    def clone(self, clock, rng, private, disk):
        other = ReplayStandIn(self.new_install)
        other.app = self.app.clone()
        other.app.clock, other.app.rng = clock, rng
        return other

    def entry(self, item, field):
        stamp = self.app.entry(item, field)
        return None if stamp is None else tuple(stamp) + (b"",)

    def apply_line(self, line):
        return self.app.apply_line(line)

    # What the timer driver asks besides (H12c): wp_test_after_read_pass,
    # wp_test_own_run, wp_test_measured_minutes, and the question on the
    # screen.  The reference Install has no folder: its log is its own.

    def after_read_pass(self, now):
        self.app.after_read_pass(now)

    def own_run(self):
        return self.app.own_run()

    def measured_minutes(self, task):
        return self.app.measured_minutes(task)

    def screen(self):
        return {"question": {} if self.app.question_shown() else None}

    def own_log(self):
        return bytes(self.app.log)


class SimStandIn(_M4, Reference):
    """For harness/sim/core.py CoreInstall: storage.App (or a planted
    variant), with the press and screen of the comparison's Reference."""

    def __init__(self, new_app=App):
        Reference.__init__(self, new_app)
        self.lib = self                 # CoreInstall looks for these two
        self.wp_time_passed = self.wp_show_view = True

    @property
    def exit(self):
        return self.app.exit

    def press(self, name, *args):
        self.calls += 1
        return self.app.press(name, *args)

    def read_pass(self):
        self.calls += 1
        self.app.read_pass()

    def thirty_seconds_passed(self):
        self.calls += 1
        self.app.thirty_seconds_passed()

    def time_passed(self):
        self.calls += 1
        self.app.time_passed()

    def edit(self, writes):
        self.calls += 1
        return self.app.edit(self.app.now(), writes)[0]

    def each_entry(self):
        return {key: tuple(edit.stamp) + (write.value_bytes,)
                for key, (edit, write) in self.app.cache().items()}

    def store_shown(self):
        return (self.app.banner() is not None, None, None, None)


class StandInHost(CoreHost):
    """CoreHost with SimStandIn processes; the cache is looked into as
    ReferenceHost does (the C core's is read with
    wp_test_read_cache_file)."""

    def __init__(self, new_app=App):
        super().__init__(None, lambda: SimStandIn(new_app))

    def cache_token(self, private):
        return ReferenceHost.cache_token(self, private)

    def positions(self, private):
        return ReferenceHost.positions(self, private)


def standin_install(new_install=Install):
    """`new_install` for MoveAdapter and UndoAdapter: CoreReplayInstall on
    ReplayStandIn (on the reference Install, or a planted variant)."""
    return ca.core_install(None, lambda: ReplayStandIn(new_install))
