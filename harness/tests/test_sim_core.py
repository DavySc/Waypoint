"""The simulator on the C core (HARNESS.md layer 4, docs/PLAN.md H15 and
H15b), through its shared library: run when WAYPOINT_CORE_LIB names it.
The store-only runs from WO-2.14 on; the M4 runs (no timer) from WO-4.08
on, which adds the test entry points they need.  Each is listed in
harness/build_checks/core_pytests.txt from then on.
"""
# covers: S1, S2, S3, S4, S5, 1.7, 1.8, 1.9, 1.10, 1.12, 1.13, 3.10

import os

import pytest

from harness.sim.run import KINDS, run

LIBRARY = os.environ.get("WAYPOINT_CORE_LIB")
SEEDS = range(int(os.environ.get("WAYPOINT_SIM_SEEDS", "40")))

pytestmark = pytest.mark.skipif(not LIBRARY, reason="WAYPOINT_CORE_LIB is not set")


@pytest.mark.parametrize("kind", ["store", "store-rough", "store-shared"])
@pytest.mark.parametrize("seed", SEEDS)
def test_store_runs_on_the_core(kind, seed):
    # covers: S1, S2, S3, S4, S5
    from harness.sim.core import CoreHost
    run(CoreHost(LIBRARY), KINDS[kind], seed)


@pytest.mark.parametrize("kind", ["m4", "m4-rough", "m4-shared"])
@pytest.mark.parametrize("seed", SEEDS)
def test_m4_runs_on_the_core(kind, seed):
    # covers: S1, S2, S3, S4, S5, M1, M1b, M1c, M2, M3, M4, U1, U2, U3, U4
    from harness.sim.core import CoreHost
    run(CoreHost(LIBRARY), KINDS[kind], seed)
