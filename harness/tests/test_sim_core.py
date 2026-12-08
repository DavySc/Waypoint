"""The store-only runs of the simulator on the C core (HARNESS.md layer 4,
docs/PLAN.md H15), through its shared library: run when WAYPOINT_CORE_LIB
names it (harness/build_checks/core_pytests.txt lists this file once the
core has the store's test entry points, WO-2.14).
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
