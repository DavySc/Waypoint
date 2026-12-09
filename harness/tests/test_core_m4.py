"""The M4 calls of the core adapter (docs/PLAN.md H12b) across ctypes.

harness/compare/core_adapter.py calls wp_test_day, wp_test_offers,
wp_test_undo_offered and wp_test_user_action as waypoint_test.h declares
them.  Until the core has them (WO-4.08), a C stub compiled against the
header stands behind the library: the compiler holds its definitions to
the header's declarations, and the stub reports what crossed, so the
adapter's struct passing, out-parameters, callback and JSON text are
checked now.  (The replays and the simulator over the same Python calls
are checked on the reference in test_replay.py and test_sim*.py.)
"""

import ctypes
import json
import os
import shutil
import subprocess

import pytest

from harness.compare import core_adapter as ca
from harness.fakes.interfaces import FakePrivateStorage

HEADERS = os.path.join(os.path.dirname(__file__), "..", "..", "core", "include")

# The header's wp_test_user_action gains `result_json` in WO-4.08 (D-M4-7);
# the stub renames the declaration it finds and declares that one.
STUB = r"""
#define wp_test_user_action wp_test_user_action_as_declared
#include "waypoint_test.h"
#undef wp_test_user_action
#include <stdio.h>
#include <string.h>

wp_status wp_test_user_action(wp_core *core, const char *name, const char *args_json,
                              const char **result_json);

static char got[512];           /* what the last call was given */
static char line[64];

const char *stub_got(void) { return got; }

void wp_test_fail_cache(wp_core *core, size_t good, size_t failing)
{
    (void)core; (void)good; (void)failing;
}

void wp_test_cache_faults_left(const wp_core *core, size_t *good, size_t *failing)
{
    (void)core;
    *good = 7;
    *failing = 1;
}

wp_status wp_test_day(wp_core *core, wp_day day, int64_t *free_minutes, const char **line_out,
                      bool *amber)
{
    (void)core;
    snprintf(got, sizeof got, "day %s", day.text);
    *free_minutes = -90 - ((int64_t)1 << 40);
    snprintf(line, sizeof line, "1 h 30 over %s", day.text);
    *line_out = line;
    *amber = true;
    return WP_OK;
}

wp_status wp_test_offers(wp_core *core, wp_day day, void (*each)(void *arg, wp_id task, bool blue),
                         void *arg)
{
    wp_id one = {"t00000000000000a1"}, two = {"t00000000000000b2"};
    (void)core;
    snprintf(got, sizeof got, "offers %s", day.text);
    each(arg, one, true);
    each(arg, two, false);
    return WP_OK;
}

wp_status wp_test_undo_offered(wp_core *core, wp_id task, wp_undo_field field, bool *offered)
{
    (void)core;
    snprintf(got, sizeof got, "undo_offered %s %d", task.text, (int)field);
    *offered = field == WP_UNDO_LENGTH;
    return WP_OK;
}

wp_status wp_test_user_action(wp_core *core, const char *name, const char *args_json,
                              const char **result_json)
{
    (void)core;
    if (strcmp(name, "start_timer") == 0)
        return WP_INVALID_ARGUMENT;
    snprintf(got, sizeof got, "%s %s", name, args_json);
    if (strcmp(name, "create_task") == 0) {
        *result_json = "\"t0123456789abcdef\"";
    } else {
        *result_json = "null";
    }
    return WP_OK;
}
"""


@pytest.fixture(scope="module")
def stub(tmp_path_factory):
    compiler = shutil.which("cc") or shutil.which("gcc")
    if compiler is None:
        if os.environ.get("CI"):
            pytest.fail("no C compiler")
        pytest.skip("no C compiler")
    where = tmp_path_factory.mktemp("stub")
    source = where / "stub.c"
    source.write_text(STUB)
    library = where / "libstub.so"
    subprocess.run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-shared", "-fPIC",
                    "-I", HEADERS, str(source), "-o", str(library)], check=True)
    core = ca.Core(str(library))
    core.core = ctypes.c_void_p(1)      # never followed by the stub
    core.private = FakePrivateStorage()
    core.lib.stub_got.restype = ctypes.c_char_p
    return core


def got(core):
    return core.lib.stub_got().decode("utf-8")


def test_the_day_crosses(stub):
    # covers: 5.1, 5.2
    assert stub.day("2030-01-31") == (-90 - (1 << 40), "1 h 30 over 2030-01-31", True)
    assert got(stub) == "day 2030-01-31"


def test_the_offers_cross_in_order(stub):
    # covers: 5.3, 5.5
    assert stub.offers("9999-12-30") == [{"task": "t00000000000000a1", "blue": True},
                                         {"task": "t00000000000000b2", "blue": False}]
    assert got(stub) == "offers 9999-12-30"


def test_undo_on_offer_crosses(stub):
    # covers: 7.2
    assert stub.undo_offered("t00000000000000a1", "len") is True
    assert got(stub) == "undo_offered t00000000000000a1 1"
    assert stub.undo_offered("t00000000000000a1", "deleted") is False
    assert got(stub) == "undo_offered t00000000000000a1 2"


def test_a_user_action_crosses_with_its_result(stub):
    # covers: 3.2, 5.6, 7.3
    calls = stub.calls
    assert stub.user_action("create_task", "a\x00ü") == "t0123456789abcdef"
    assert got(stub) == 'create_task ["a\\u0000\\u00fc",null,null]'
    assert stub.calls == calls + 1                  # what is shown may have changed
    assert stub.user_action("move", "t00000000000000a1", "2030-01-31") is None
    assert got(stub) == 'move ["t00000000000000a1","2030-01-31"]'
    assert stub.user_action("undo", "t00000000000000a1", "place") is None
    assert got(stub) == 'undo ["t00000000000000a1","place"]'
    assert stub.user_action("set_start", "t00000000000000a1", None) is None
    assert got(stub) == 'set_start ["t00000000000000a1",null]'
    # The fakes get back what the core has left of the cache faults.
    assert (stub.private.fail_cache_after, stub.private.fail_cache) == (7, 1)


def test_a_refused_user_action_is_a_value_error(stub):
    # covers: 0.1
    with pytest.raises(ValueError):
        stub.user_action("start_timer", "t00000000000000a1")


def test_the_arguments_of_a_user_action():
    # covers: 3.2
    assert ca.action_args_json("create_task", ("x", "2030-01-01", 3)) == '["x","2030-01-01",3]'
    assert json.loads(ca.action_args_json("change_budget", (6, 1440))) == [6, 1440]
    for name, args in (("tick", ("t1", "t2")), ("not_an_action", ()), ("tick", (True,)),
                       ("set_length", ("t1", 2 ** 53)), ("set_length", ("t1", 1.5))):
        with pytest.raises(ca.HarnessError):
            ca.action_args_json(name, args)


def test_every_user_action_of_the_simulator_reaches_the_core():
    # covers: 3.2
    from harness.sim import adapter, core
    actions = {name for name in vars(adapter.Install)
               if not name.startswith("_") and name not in (
                   "exit", "read_pass", "thirty_seconds", "time_passed", "change_folder",
                   "edit", "install_id", "entries", "newest_lc", "unavailable", "own_run",
                   "question_shown", "undo_offered", "day_line", "offers", "todo_list",
                   "start_shown")}
    assert actions == set(ca.USER_ACTIONS)
    for name in ca.USER_ACTIONS:
        assert getattr(core.CoreInstall, name) is not getattr(adapter.Install, name), name
        assert hasattr(ca.CoreReplayInstall, name), name
