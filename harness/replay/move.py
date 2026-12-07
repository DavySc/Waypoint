"""Adapter from WaypointMove.tla to an install (SPEC.md section 5).

Model days 0..MaxDay are the last calendar days, ending on 9999-12-31, so
that the model's "no move from the last day" is rule 5.3's "no task is
offered on 9999-12-31".  Today is model day 0.  Model minutes are minutes.
A model task with `fixed` has a start time.
"""
# covers: 3.3, 3.4, 3.6, 3.7, 5.1, 5.3, 5.4, 5.6, M1, M1b, M1c, M2, M3, M4

import datetime

from harness.fakes.interfaces import FakeClock, FakeRandom
from harness.reference import items

INSTALL_ID = "00000000000000aa"


class MoveAdapter:
    def __init__(self, new_install, budgets):
        """`new_install(install_id, clock, rng)` makes the implementation,
        which has the methods of harness.reference.install.Install used here.
        `budgets` is the model's Budget constant, one entry per model day."""
        self.new_install = new_install
        self.budgets = budgets
        last = items.LAST_DAY
        self.days = [items.to_day(last - datetime.timedelta(days=len(budgets) - 1 - d))
                     for d in range(len(budgets))]
        self.no_day = len(budgets)

    # ---- the model's definitions, on a model state ----------------------

    def _free(self, state, d):
        return self.budgets[d] - sum(t["min"] for t in state["task"].values()
                                     if t["day"] == d)

    def _movable(self, state, name):
        t = state["task"][name]
        return (t["day"] < self.no_day - 1 and self._free(state, t["day"]) < 0
                and not t["done"] and not t["fixed"] and t["min"] > 0)

    def _blue(self, state, name):
        t = state["task"][name]
        return (self._free(state, t["day"]) + t["min"] >= 0
                and self._free(state, t["day"] + 1) - t["min"] >= 0)

    # ---- adapter ---------------------------------------------------------

    def start(self, state):
        first = items.to_date(self.days[0])
        clock = FakeClock(now_ms=(first - items.FIRST_DAY).days * 86_400_000)
        impl = self.new_install(INSTALL_ID, clock, FakeRandom(1))
        for d, minutes in enumerate(self.budgets):
            self._act(impl).change_budget(items.to_date(self.days[d]).weekday(), minutes)
        impl.names = {name: self._act(impl).create_task(name)
                      for name in sorted(state["task"])}
        return impl

    def clone(self, impl):
        other = impl.clone()
        other.names = impl.names
        return other

    def _act(self, impl):
        impl.clock.advance(1)
        return impl

    def step(self, impl, name, args, before, after):
        task = impl.names[args[0]]
        if name == "Place":
            _, d, fixed = args
            if d == self.no_day:
                self._act(impl).put_on_todo(task)
            elif fixed:
                self._act(impl).put_on_day(task, self.days[d], 1)
                if impl.value(task, "place")["start"] is None:
                    self._act(impl).set_start(task, 0)
            else:
                self._act(impl).put_on_day(task, self.days[d], 0)
        elif name == "SetMin":
            self._act(impl).set_length(task, args[1])
        elif name == "Toggle":
            if before["task"][args[0]]["done"]:
                self._act(impl).untick(task)
            else:
                self._act(impl).tick(task)
        elif name == "Move":
            day = self.days[before["task"][args[0]]["day"]]
            was_free = impl.free(day)
            blue = [o["blue"] for o in impl.offers(day) if o["task"] == task]
            self._act(impl).move(task, day)
            assert impl.free(day) > was_free, "M3: the over day is not less over"
            if blue == [True]:
                assert impl.free(day) >= 0, "M4: source day over after a blue move"
                assert impl.free(items.day_after(day)) >= 0, \
                    "M4: next day over after a blue move"
        else:
            raise ValueError("unknown model action " + name)

    def check(self, impl, state):
        for name, want in state["task"].items():
            task = impl.names[name]
            place = impl.value(task, "place")
            got = {
                "day": self.no_day if place is None else self.days.index(place["day"]),
                "fixed": place is not None and place["start"] is not None,
                "done": impl.value(task, "done") is not None,
                "min": impl.value(task, "len"),
            }
            assert got == want, "%s is %r, the model has %r" % (name, got, want)
        for d, day in enumerate(self.days):
            assert impl.free(day) == self._free(state, d), "free of day %d" % d
            offers = {o["task"]: o["blue"] for o in impl.offers(day)}
            for name, t in state["task"].items():
                if t["day"] != d:
                    continue
                task = impl.names[name]
                movable = self._movable(state, name)
                assert (task in offers) == movable, "%s offered: %r" % (name, task in offers)
                if movable:
                    assert offers[task] == self._blue(state, name), "%s blue" % name
                else:
                    # 5.6: a tap on Move for a task that is not offered does nothing.
                    other = self.clone(impl)
                    self._act(other).move(task, day)
                    assert other.value(task, "place") == impl.value(task, "place"), \
                        "%s moved without being offered" % name
