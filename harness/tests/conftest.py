"""Tests marked `slow` take minutes.  They run in CI, and locally with
WAYPOINT_SLOW=1."""

import os

import pytest


def pytest_configure(config):
    config.addinivalue_line("markers", "slow: takes minutes; runs in CI or with WAYPOINT_SLOW=1")


def pytest_collection_modifyitems(config, items):
    if os.environ.get("CI") or os.environ.get("WAYPOINT_SLOW"):
        return
    skip = pytest.mark.skip(reason="slow; set WAYPOINT_SLOW=1 to run")
    for item in items:
        if "slow" in item.keywords:
            item.add_marker(skip)
