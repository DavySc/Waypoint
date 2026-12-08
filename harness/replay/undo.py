"""Adapter from WaypointUndo.tla to an install (SPEC.md section 7).

As HARNESS.md layer 2 says, the model's `place` value 1 is a place on one
day (day A), 2 and 3 are two parts of another day (day B); the model's
"a place on day A (or the To-do list)" is taken as day A.  Its `len` values 1, 2, 3 are 10, 20 and 30 minutes.  "Remote"
is a line from another install with a greater stamp; "RemoteTie" is a
line with the stamp of the winning entry and a greater value, as a second
device with the same install id could write.  "Expire" is the local date
changing.
"""
# covers: 7.1, 7.2, 7.3, 7.4, U1, U2, U3, U4

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference.line import write_line

INSTALL_ID = "00000000000000aa"
OTHER_ID = "00000000000000bb"
DAY_A = "2030-01-01"
DAY_B = "2030-01-02"
DAY_MS = 86_400_000


class UndoAdapter:
    def __init__(self, new_install):
        """`new_install(install_id, clock, rng)` makes the implementation,
        which has the methods of harness.reference.install.Install used
        here, and `entry(item, field)` -> (l, c, d) of the winning write."""
        self.new_install = new_install

    def _place(self, v, at=0):
        if v == 1:
            return {"day": DAY_A, "part": 0, "start": None, "at": at}
        return {"day": DAY_B, "part": v - 2, "start": None, "at": at}

    def _value(self, field, v):
        return self._place(v) if field == "place" else v * 10

    def _model_value(self, impl, task, field):
        if field == "len":
            return impl.value(task, "len") // 10
        place = impl.value(task, "place")
        if place is None:
            return None                 # the To-do list: no model value
        return 1 if place["day"] == DAY_A else place["part"] + 2

    def _act(self, impl):
        impl.clock.advance(1)
        return impl

    def start(self, state):
        impl = self.new_install(INSTALL_ID, FakeClock(now_ms=20_000 * DAY_MS), FakeRandom(2))
        impl.names = {}
        for name, fields in sorted(state["val"].items()):
            task = self._act(impl).create_task(name)
            impl.names[name] = task
            # Give each field an entry holding the model's first value.
            self._act(impl).put_on_day(task, DAY_B, 0)
            self._act(impl).put_on_day(task, DAY_A, 0)
            self._act(impl).set_length(task, 20)
            self._act(impl).set_length(task, 10)
            for field, v in fields.items():
                self._local(impl, task, field, v)
        impl.clock.advance(DAY_MS)          # empties the slots filled above
        return impl

    def clone(self, impl):
        other = impl.clone()
        other.names = impl.names
        return other

    def _local(self, impl, task, field, v):
        if field == "len":
            self._act(impl).set_length(task, v * 10)
        elif v == 1:
            self._act(impl).put_on_day(task, DAY_A, 0)
        else:
            self._act(impl).put_on_day(task, DAY_B, v - 2)

    def step(self, impl, name, args, before, after):
        if name == "Expire":
            impl.clock.advance(DAY_MS)
            return
        task, field = impl.names[args[0]], args[1]
        if name == "Local":
            self._local(impl, task, field, args[2])
        elif name == "Undo":
            self._act(impl).undo(task, field)
        elif name == "Remote":
            l, c, _ = impl.entry(task, field)
            newest = impl.newest_lc()
            impl.apply_line(write_line(newest[0], newest[1] + 1, OTHER_ID,
                                       [(task, field, self._value(field, args[2]))]))
        elif name == "RemoteTie":
            l, c, d = impl.entry(task, field)
            impl.apply_line(write_line(l, c, d, [(task, field, self._value(field, args[2]))]))
        else:
            raise ValueError("unknown model action " + name)

    def check(self, impl, state):
        for name, fields in state["val"].items():
            task = impl.names[name]
            for field, v in fields.items():
                got = self._model_value(impl, task, field)
                assert got == v, "%s.%s is %r, the model has %r" % (name, field, got, v)
                slot = state["slot"][name][field]
                want = (slot != {"none": True} and slot["ver"] == state["ver"][name][field]
                        and slot["after"] == v)
                assert impl.undo_offered(task, field) == want, \
                    "%s.%s undo on offer: %r" % (name, field, not want)
