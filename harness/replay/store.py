"""Adapter from WaypointStore.tla to the merge (SPEC.md 1.5, 1.11, 1.12).

As HARNESS.md layer 2 says, the model's Take reads single lines in any
order, so this adapter hands each line to "apply one line" directly and
compares the cache with the model's `db`.  On the model's Edit it also
checks the stamp the implementation would give a new edit.

A model device is one implementation.  A model key is a field of one
task; a model value is that number; a torn line is a line cut short.
"""
# covers: 1.5, 1.11, 1.12, S1, S2, S3, S4

from harness.reference.line import write_line

ITEM = "t0000000000000000"


def install_id(model_id):
    return "%016x" % model_id


class StoreAdapter:
    def __init__(self, new_install):
        """`new_install(device)` makes one implementation with: clone(),
        apply_line(bytes), entry(item, field) -> (l, c, d, value) or None,
        next_stamp(now, install_id) -> (l, c, d)."""
        self.new_install = new_install

    def start(self, state):
        # TLC prints a function over 1..n as a sequence: device d is entry d - 1.
        return [self.new_install(d + 1) for d in range(len(state["db"]))]

    def clone(self, impl):
        return [one.clone() for one in impl]

    @staticmethod
    def _line(op):
        if op == {"torn": True}:
            whole = write_line(0, 0, install_id(0), [(ITEM, "torn", 0)])
            return whole[:-9] + b"\n"
        return write_line(op["l"], op["c"], install_id(op["id"]), [(ITEM, op["k"], op["v"])])

    def step(self, impl, name, args, before, after):
        if name == "Edit":
            d = args[0]
            new = after["log"][d - 1][-1]
            got = impl[d - 1].next_stamp(before["wall"][d - 1], install_id(new["id"]))
            assert got == (new["l"], new["c"], install_id(new["id"])), \
                "stamp %r, the model has %r" % (got, new)
        elif name == "Take":
            d, e, i = args
            impl[d - 1].apply_line(self._line(before["log"][e - 1][i - 1]))
        elif name not in ("Tick", "Torn"):
            raise ValueError("unknown model action " + name)

    def check(self, impl, state):
        for d, db in enumerate(state["db"]):
            for key, op in db.items():
                got = impl[d].entry(ITEM, key)
                want = None if (op["l"], op["c"], op["id"]) == (0, 0, 0) else \
                    (op["l"], op["c"], install_id(op["id"]), op["v"])
                assert got == want, "device %d %s: %r, the model has %r" % (d + 1, key, got, want)
            assert impl[d].entry(ITEM, "torn") is None, "a torn line was applied"
