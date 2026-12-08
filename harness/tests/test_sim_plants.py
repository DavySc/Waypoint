"""The simulator must catch planted bugs (STYLE.md TEST-5, HARNESS.md
layer 5): for every plant of sim_plants.py a run within a fixed number of
seeds fails, on an assertion that names one of the guarantees listed for
the plant, and the reference passes that same run.
"""

import inspect

import pytest

from harness.reference.storage import App
from harness.sim.adapter import ReferenceHost
from harness.sim.run import KINDS, SimFailure, run
from harness.tests.sim_plants import PLANTS

BUDGET = 40         # seeds per plant; each seed is tried in every kind listed


def find(plant, kinds, budget=BUDGET):
    """(the first failure, the number of runs it took), or (None, runs)."""
    host = ReferenceHost(plant)
    runs = 0
    for seed in range(budget):
        for kind in kinds:
            runs += 1
            try:
                run(host, KINDS[kind], seed)
            except SimFailure as failure:
                return failure, runs
    return None, runs


@pytest.mark.parametrize("plant, kinds, names", PLANTS, ids=[p[0].__name__ for p in PLANTS])
def test_the_simulator_catches(plant, kinds, names):
    # covers: S1, S2, S3, S4, S5, M1b, M1c, M2, M4, T1, T2, T2b, T3, T4, T5, T6
    # covers: U1, U2, U3, U4, 1.7, 1.10, 1.12, 1.13, 3.10, 6.3, 7.3
    failure, runs = find(plant, kinds)
    assert failure is not None, "%s survived %d runs" % (plant.__name__, runs)
    assert failure.guarantee in names, str(failure)
    # The plant is the cause: the reference passes the same run.
    run(ReferenceHost(), failure.kind, failure.seed)


def test_every_plant_changes_something_the_reference_has():
    # covers: S1
    # A plant overrides methods of App.  If a method is renamed in the
    # reference, the override would change nothing and the plant would
    # "survive" for the wrong reason, or be "caught" by an accident.
    assert len(PLANTS) >= 20 and len({p[0] for p in PLANTS}) == len(PLANTS)
    for plant, kinds, names in PLANTS:
        assert issubclass(plant, App) and plant is not App
        assert kinds and all(kind in KINDS for kind in kinds) and names
        own = [name for cls in plant.__mro__ if cls.__module__ == plant.__module__
               for name, value in vars(cls).items() if inspect.isfunction(value)]
        hooks = [name for name in own if name not in ("_stamp", "_also")]
        assert hooks, plant.__name__
        for name in hooks:
            assert callable(getattr(App, name, None)), "%s.%s" % (plant.__name__, name)


def test_the_plants_are_spread_over_the_rule_book():
    # covers: S1
    caught_by = set()
    for _, _, names in PLANTS:
        caught_by |= names
    for name in ("S1", "S2", "S3", "S5", "M1b", "M1c", "M2", "T1", "T2", "T2b", "T3",
                 "T4", "T5", "U1", "U2", "U3", "U4"):
        assert name in caught_by, name
