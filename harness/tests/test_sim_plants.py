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
from harness.tests.sim_plants import PLANTS, CardShowsNoStart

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


# ---- the store-only runs (docs/PLAN.md H15) --------------------------------------

STORE_KINDS = ("store", "store-rough", "store-shared")
# Plants of section 1 that a store-only run cannot meet, and why.
NOT_IN_STORE_RUNS = {
    "TickEndsTheTimerInASecondEdit": "a timer and a tick; store runs have neither",
}
STORE_PLANTS = [p for p in PLANTS
                if all(n.startswith(("S", "1.", "3.10")) for n in p[2])
                and p[0].__name__ not in NOT_IN_STORE_RUNS]


@pytest.mark.parametrize("plant, kinds, names", STORE_PLANTS,
                         ids=[p[0].__name__ for p in STORE_PLANTS])
def test_the_store_runs_catch(plant, kinds, names):
    # covers: S1, S2, S3, S5, 1.7, 1.10, 1.12, 1.13, 3.10
    # The runs a core with only the store (M2) can take find every plant
    # of section 1 too.
    failure, runs = find(plant, STORE_KINDS)
    assert failure is not None, "%s survived %d store runs" % (plant.__name__, runs)
    assert failure.guarantee in names, str(failure)
    run(ReferenceHost(), failure.kind, failure.seed)


def test_the_store_plants_are_the_plants_of_section_1():
    # covers: S1
    assert len(STORE_PLANTS) >= 20
    assert all(any(p[0].__name__ == name for p in PLANTS) for name in NOT_IN_STORE_RUNS)


# ---- the M4 runs (docs/PLAN.md H15b) ---------------------------------------------

M4_KINDS = ("m4", "m4-rough", "m4-shared")
# Plants of sections 1, 3, 5 and 7 that a run without the timer cannot
# meet, and why.
NOT_IN_M4_RUNS = {
    "TickEndsTheTimerInASecondEdit": "a timer and a tick; m4 runs have no timer",
    "OffersTheTimedTask": "the task of this install's run; m4 runs have no timer",
}
# A power cut right after the repair of 1.8 is rare in runs whose edits
# are the user actions: more seeds for that plant.
M4_BUDGET = {"RepairWithoutFlush": 60}
M4_PLANTS = [p for p in PLANTS
             if all(n.startswith(("S", "1.", "3.10", "M", "U", "7.")) for n in p[2])
             and p[0].__name__ not in NOT_IN_M4_RUNS] + [
    (CardShowsNoStart, ("equal",), {"M1"})]


def find_on(host, kinds, budget=BUDGET):
    runs = 0
    for seed in range(budget):
        for kind in kinds:
            runs += 1
            try:
                run(host, KINDS[kind], seed)
            except SimFailure as failure:
                return failure, runs
    return None, runs


@pytest.mark.parametrize("plant, kinds, names", M4_PLANTS,
                         ids=[p[0].__name__ for p in M4_PLANTS])
def test_the_m4_runs_catch(plant, kinds, names):
    # covers: S1, S2, S3, S5, M1, M1b, M1c, M2, M4, U1, U2, U3, U4, 1.7, 1.10, 1.12
    # covers: 1.13, 3.10, 7.3
    # The runs a core with M4 and no timer can take find every plant of
    # sections 1, 3, 5 and 7, through the core's Install
    # (harness/sim/core.py, on the reference: core_standin.py) as through
    # the reference's own.
    from harness.tests.core_standin import StandInHost
    failure, runs = find_on(ReferenceHost(plant), M4_KINDS,
                            M4_BUDGET.get(plant.__name__, BUDGET))
    assert failure is not None, "%s survived %d m4 runs" % (plant.__name__, runs)
    assert failure.guarantee in names, str(failure)
    run(ReferenceHost(), failure.kind, failure.seed)
    through_core, _ = find_on(StandInHost(plant), [failure.kind.name], failure.seed + 1)
    assert through_core is not None and through_core.guarantee in names, \
        "%s: the core's Install does not see what the reference's does" % plant.__name__


def test_the_m4_plants_are_the_plants_of_sections_1_3_5_and_7():
    # covers: S1
    assert len(M4_PLANTS) >= 35
    assert all(any(p[0].__name__ == name for p in PLANTS) for name in NOT_IN_M4_RUNS)
    caught_by = set().union(*(names for _, _, names in M4_PLANTS))
    for name in ("M1", "M1b", "M1c", "M2", "M4", "U1", "U2", "U3", "U4", "7.3"):
        assert name in caught_by, name
