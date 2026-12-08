"""Tests marked `slow` take minutes.  They run in CI, and locally with
WAYPOINT_SLOW=1.

WAYPOINT_SHARD=i/n keeps every n-th test from the i-th (0 <= i < n), so
that n CI runners together run each test exactly once (docs/CI.md)."""

import os

import pytest


def pytest_configure(config):
    config.addinivalue_line("markers", "slow: takes minutes; runs in CI or with WAYPOINT_SLOW=1")


def pytest_collection_modifyitems(config, items):
    shard = os.environ.get("WAYPOINT_SHARD")
    if shard:
        i, n = (int(x) for x in shard.split("/"))
        if not 0 <= i < n:
            raise pytest.UsageError(f"WAYPOINT_SHARD={shard}: need 0 <= i < n")
        keep = [item for k, item in enumerate(items) if k % n == i]
        config.hook.pytest_deselected(items=[x for x in items if x not in keep])
        items[:] = keep
    if os.environ.get("CI") or os.environ.get("WAYPOINT_SLOW"):
        return
    skip = pytest.mark.skip(reason="slow; set WAYPOINT_SLOW=1 to run")
    for item in items:
        if "slow" in item.keywords:
            item.add_marker(skip)
