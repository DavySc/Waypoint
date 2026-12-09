"""Tests marked `slow` take minutes.  They run in CI, and locally with
WAYPOINT_SLOW=1.

WAYPOINT_SHARD=i/n keeps the i-th of n parts of the tests (0 <= i < n),
so that n CI runners together run each test exactly once (docs/CI.md).
The parts are balanced by the times in durations.json (seconds per test
in CI; a test not listed counts as one second): longest first, each to
the part with the least so far.  Refresh that file from the
`--durations` lines of a CI run when the long poles move."""

import json
import os

import pytest


def pytest_configure(config):
    config.addinivalue_line("markers", "slow: takes minutes; runs in CI or with WAYPOINT_SLOW=1")


def _seconds():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "durations.json")
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except OSError:
        return {}


# After -m and -k have chosen (trylast), so the parts share what runs.
@pytest.hookimpl(trylast=True)
def pytest_collection_modifyitems(config, items):
    shard = os.environ.get("WAYPOINT_SHARD")
    if shard:
        i, n = (int(x) for x in shard.split("/"))
        if not 0 <= i < n:
            raise pytest.UsageError(f"WAYPOINT_SHARD={shard}: need 0 <= i < n")
        seconds = _seconds()
        load = [0.0] * n
        part = {}
        for item in sorted(items, key=lambda it: (-seconds.get(it.nodeid, 1.0), it.nodeid)):
            k = min(range(n), key=lambda k: (load[k], k))
            part[item.nodeid] = k
            load[k] += seconds.get(item.nodeid, 1.0)
        keep = [item for item in items if part[item.nodeid] == i]
        config.hook.pytest_deselected(items=[x for x in items if part[x.nodeid] != i])
        items[:] = keep
    if os.environ.get("CI") or os.environ.get("WAYPOINT_SLOW"):
        return
    skip = pytest.mark.skip(reason="slow; set WAYPOINT_SLOW=1 to run")
    for item in items:
        if "slow" in item.keywords:
            item.add_marker(skip)
