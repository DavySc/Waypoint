"""The adapter for the C core (harness/compare/core_adapter.py), as far as
it can be checked without a core: its mirror of the header's structs, the
four interfaces on the fakes, and that the header's `wp_screen` has a
place for everything `screen()` of the reference holds.
"""

import ctypes
import ctypes.util
import datetime
import os
import re
import glob
import shutil
import subprocess

import pytest
from hypothesis import HealthCheck, given, settings

from harness.compare import core_adapter as ca
from harness.compare import generate, plants, scope
from harness.compare.adapter import reference
from harness.compare.compare import check, compare, record
from harness.fakes.interfaces import (
    Died, FakeClock, FakeDisk, FakePrivateStorage, FakeRandom)
from harness.reference import views
from harness.reference.fields import NUMBER, OF_THE_TASK_VIEW
from harness.reference.storage import App
from harness.tests.storage_kit import Device

TASK, STEP = "t" + "0" * 16, "s" + "0" * 16

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HEADERS = os.path.join(REPO, "core", "include")


def header():
    with open(os.path.join(HEADERS, "waypoint.h"), encoding="utf-8") as f:
        return f.read()


def test_structs_are_laid_out_as_the_header_says(tmp_path):
    # The size of every struct and the offset of every member, as gcc
    # sees the header, against the ctypes mirror.
    compiler = shutil.which("cc") or shutil.which("gcc")
    if compiler is None:
        if os.environ.get("CI"):
            pytest.fail("no C compiler")
        pytest.skip("no C compiler")
    lines = ['#include <stdio.h>', '#include <stddef.h>', '#include "waypoint.h"',
             'int main(void) {']
    expected = []
    for name, struct in ca.STRUCTS.items():
        lines.append('printf("%%zu\\n", sizeof(%s));' % name)
        expected.append(ctypes.sizeof(struct))
        for member, _ in struct._fields_:
            lines.append('printf("%%zu\\n", offsetof(%s, %s));' % (name, member))
            expected.append(getattr(struct, member).offset)
    lines += ['return 0;', '}']
    source = tmp_path / "layout.c"
    source.write_text("\n".join(lines))
    program = tmp_path / "layout"
    subprocess.run([compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", HEADERS,
                    str(source), "-o", str(program)], check=True)
    printed = subprocess.run([str(program)], check=True, capture_output=True, text=True)
    assert [int(n) for n in printed.stdout.split()] == expected


def test_every_struct_of_the_header_is_mirrored():
    named = set(re.findall(r"^\} (wp_[a-z_]+);", header(), re.MULTILINE))
    enums = {"wp_status", "wp_field_kind", "wp_view", "wp_undo_field", "wp_colour",
             "wp_timer_control", "wp_fold", "wp_repeat"}
    assert named - enums == set(ca.STRUCTS)
    assert "copy" not in dict(ca.WpFolder._fields_)        # HARNESS.md layer 1
    assert "(*copy)" not in header()


SAMPLE_ARGS = {
    "show_view": ("todo",), "open_task": (TASK,), "open_note": (TASK, True),
    "set_icon": (TASK, "book"), "set_priority": (TASK, 2), "tick": (TASK,),
    "untick": (TASK,), "delete_task": (TASK,), "put_on_todo": (TASK,),
    "put_on_day": (TASK, "2026-12-08", 1), "drop_on_todo": (TASK, None),
    "drop_on_day": (TASK, "2026-12-08", 1, TASK), "set_start": (TASK, 570),
    "clear_start": (TASK,), "tick_step": (STEP,), "untick_step": (STEP,),
    "delete_step": (STEP,), "move_step": (STEP, None), "change_folder": ("/shared/a",),
    "move_to_next_day": (TASK,), "start_timer": (TASK,), "stop_timer": (TASK,),
    "undo": (TASK, "len", [5, 0, "0123456789abcdef"]), "use_usual": (TASK, 30),
    "keep_length": (TASK,), "close_task": (TASK,), "close_note": (TASK,),
    "open_panel": ("2026-12-08",), "set_day_count": (3,), "fold_steps": (TASK,),
    "unfold_steps": (TASK,), "set_step_icon": (STEP, "book"),
    "tick_step_of": (TASK, STEP), "untick_step_of": (TASK, STEP), "set_repeat": (TASK, "week"),
    "add_suggestion": ("Long run", "Usual on Sundays"),
    "take_back_suggestion": ("Long run", "Usual on Sundays"),
    "show_day": ("2026-12-08",), "open_add": ("2026-12-08", 2), "add_set_icon": ("book",),
    "add_set_priority": (3,), "add_put_on_day": ("2026-12-09", 1), "add_set_start": (570,),
    "add_delete_step": (1,), "save_typed_minutes": (TASK, 5),
    "set_device_name": ("Office PC",)}


def test_every_event_has_a_function_in_the_header():
    # Every control `press` accepts (the list in the docstring of
    # reference/views.py), the two field events, the read pass and the
    # 30-second tick.
    text = header()
    listed = views.__doc__.split("named after the draft core API")[1] \
        .split("An action can have had to wait")[0]
    controls = set(re.findall(r"([a-z_]+)\(", listed))
    assert len(controls) == 62 and controls == set(ca.PRESSES)
    assert views.EDITING <= controls
    app = Device(App).start()
    for name, (function, convert) in ca.PRESSES.items():
        assert "wp_status %s(wp_core *core" % function in text, name
        app.press(name, *SAMPLE_ARGS.get(name, ()))     # the reference knows it
        if callable(convert):
            convert(*SAMPLE_ARGS[name])
    with pytest.raises(ValueError):
        app.press("no_such_control")
    for function in ("wp_status wp_field_changed(", "wp_status wp_field_enter(",
                     "wp_status wp_folder_changed(", "wp_status wp_thirty_seconds_passed(",
                     "wp_status wp_time_passed(",
                     "wp_status wp_open(", "void wp_close(",
                     "const wp_screen *wp_screen_now(", "const char *wp_exit_message("):
        assert function in text
    # Every kind of field has a wp_field_kind, in the order of the header.
    enum = text.split("typedef enum wp_field_kind {")[1].split("}")[0]
    kinds = [k[len("WP_FIELD_"):].lower() for k in re.findall(r"WP_FIELD_[A-Z_]+", enum)]
    assert kinds == list(ca.FIELD_KINDS)
    assert set(NUMBER) | set(OF_THE_TASK_VIEW) | {"budget", "create_task"} \
        <= set(ca.FIELD_KINDS)
    assert ca.field_to_c(("create_task", "todo2")).kind == ca.FIELD_KINDS.index("create_todo")
    assert ca.field_to_c(("create_task", "todo2")).index == 2
    assert ca.field_to_c(("create_task", 3)).index == 3
    assert ca.field_to_c(("create_task", 11)).index == 11     # D-V-4: day 2, part 3
    assert ca.field_to_c(("step_title", STEP)).item.text == STEP.encode("ascii")


def test_every_screen_fits_the_header():
    # Each screen the reference shows in a part of the corpus goes into a
    # wp_screen and comes back unchanged.
    seen = 0
    kinds = set()
    for seed in range(40):
        for _, _, observed in record(generate.sequence(seed)):
            for screen, second, _ in observed.values():
                for shown in (screen, second):
                    if shown is None or "exit" in shown:
                        continue
                    c, keep = ca.screen_to_c(shown)
                    assert ca.screen_from_c(c) == shown
                    seen += 1
                    kinds.add((shown["view"], shown["task"] is not None,
                               shown["panel"] is not None, shown["note"] is not None,
                               shown["question"] is not None))
    assert seen > 2000 and len(kinds) >= 10


def test_a_screen_the_header_cannot_hold_is_noticed():
    # The round trip can fail: a fifth text on a card has no place.
    screen = record([("create", 0, 0, "x")])[-1][2][0][0]
    card = screen["day"]["parts"][0]["cards"][0]
    card["texts"] = [{"text": "t", "colour": "plain", "tappable": False}] * 5
    with pytest.raises(IndexError):
        ca.screen_to_c(screen)
    # And a note without its task comes back different.
    screen = record([("create", 0, 0, "x")])[-1][2][0][0]
    c, keep = ca.screen_to_c(dict(screen, note={"task": "t" + "1" * 16, "use": "Use 5 min",
                                                "keep": "Keep 1 h", "minutes": 5,
                                                "lines": []}))
    c.note_task = ca.WpId()
    assert ca.screen_from_c(c)["note"]["task"] == ""


def test_interfaces_on_the_fakes():
    clock, rng = FakeClock(now_ms=5), FakeRandom(1)
    private, disk = FakePrivateStorage(), FakeDisk()
    host, keep = ca.make_host(clock, rng, private, disk, "/tmp/cache")
    assert host.clock.now_ms(None) == 5
    y, m, d = ctypes.c_int(), ctypes.c_int(), ctypes.c_int()
    host.clock.local_date(None, ctypes.byref(y), ctypes.byref(m), ctypes.byref(d))
    assert (y.value, m.value, d.value) == (1970, 1, 1)
    out = (ctypes.c_uint8 * 8)()
    host.random.bytes(None, out, 8)
    assert bytes(out) == FakeRandom(1).bytes(8)

    folder = host.folder
    assert not folder.can_write(None, b"/x")            # no such folder
    assert folder.create(None, b"/x") and folder.can_write(None, b"/x")
    data = (ctypes.c_uint8 * 4)(*b"one\n")
    assert folder.append(None, b"/x", b"a.log", data, 4)
    assert folder.append(None, b"/x", b"a.log", data, 0)
    assert folder.flush(None, b"/x", b"a.log")
    assert bytes(disk.folders["/x"].files["a.log"]) == b"one\n"
    size = ctypes.c_uint64()
    assert folder.size(None, b"/x", b"a.log", ctypes.byref(size)) and size.value == 4
    assert not folder.size(None, b"/x", b"b.log", ctypes.byref(size))
    got = ctypes.c_size_t()
    assert folder.read(None, b"/x", b"a.log", 1, out, 8, ctypes.byref(got))
    assert got.value == 3 and bytes(out[:3]) == b"ne\n"
    names = []
    each = ca.EACH(lambda arg, name: names.append(name))
    assert folder.list(None, b"/x", each, None) and names == [b"a.log"]
    disk.folders["/x"].fail_append = 1
    assert not folder.append(None, b"/x", b"a.log", data, 4)
    disk.folders["/x"].available = False
    assert not folder.list(None, b"/x", each, None)

    store = host.private_storage
    length = ctypes.c_size_t(9)
    assert store.get(None, b"install id", out, 8, ctypes.byref(length)) and length.value == 0
    assert store.put(None, b"install id", data, 4) and private.get("install id") == b"one\n"
    assert store.get(None, b"install id", out, 8, ctypes.byref(length))
    assert bytes(out[:length.value]) == b"one\n"
    assert not store.get(None, b"install id", out, 3, ctypes.byref(length))
    assert store.take_lock(None) and not store.take_lock(None)
    assert store.default_folder == b"/private/logs" and store.cache_path == b"/tmp/cache"


def host_on_fakes(plant=None):
    """(host, keep, private, disk, trouble); `plant` changes the host."""
    clock, rng = FakeClock(now_ms=5), FakeRandom(1)
    private, disk = FakePrivateStorage(), FakeDisk()
    trouble = plant.Trouble() if plant and hasattr(plant, "Trouble") else ca.Trouble()
    host, keep = ca.make_host(clock, rng, private, disk, "/tmp/cache", trouble)
    if plant and hasattr(plant, "change"):
        plant.change(host, keep, private, disk, trouble)
    return host, keep, private, disk, trouble


def _replace(host, keep, struct, part, name, trouble, function, failed=False):
    made = dict(struct._fields_)[name](trouble.guard(function, failed))
    keep.append(made)
    setattr(getattr(host, part), name, made)


class CreatesAnExistingFolder:
    def change(host, keep, private, disk, trouble):
        _replace(host, keep, ca.WpFolder, "folder", "create", trouble,
                 lambda ctx, folder: disk.create(folder.decode()) or True)


class AppendsNoBytes:
    def change(host, keep, private, disk, trouble):
        def append(ctx, folder, name, data, length):
            disk.folder(folder.decode()).append(name.decode(), bytes(data[:length]))
            return True
        _replace(host, keep, ca.WpFolder, "folder", "append", trouble, append)


class NoLengthWhenItDoesNotFit:
    def change(host, keep, private, disk, trouble):
        def get(ctx, key, out, cap, length):
            value = private.get(key.decode()) or b""
            if len(value) > cap:
                return False
            out[:len(value)] = value
            length[0] = len(value)
            return True
        _replace(host, keep, ca.WpPrivate, "private_storage", "get", trouble, get)


class SwallowsErrors:
    class Trouble(ca.Trouble):
        def check(self):
            self.error = None
            super().check()


class GoesOnAfterDying:
    class Trouble(ca.Trouble):
        def guard(self, body, failed=False):
            def call(*args):
                try:
                    return body(*args)
                except ca.FolderError:
                    return failed
                except Died as died:
                    self.died = died
                return failed
            return call


class ForgetsTheDeath:
    class Trouble(ca.Trouble):
        def check(self):
            self.died = None
            super().check()


def test_the_fakes_mean_what_the_header_means(plant=None):
    # covers: 1.1, 1.8, 1.12
    host, keep, private, disk, trouble = host_on_fakes(plant)
    folder, store = host.folder, host.private_storage
    data = (ctypes.c_uint8 * 4)(*b"one\n")
    # "Create the folder if it does not exist": an existing folder is not
    # created again, so a fault of creating does not meet it.
    disk.create("/x")
    disk.fail_create = True
    assert folder.create(None, b"/x") and not folder.create(None, b"/y")
    # "`len` 0 only creates": no fault of appending is used up by it.
    disk.folders["/x"].fail_append = 1
    assert folder.append(None, b"/x", b"a.log", data, 0)
    assert bytes(disk.folders["/x"].files["a.log"]) == b""
    assert not folder.append(None, b"/x", b"a.log", data, 4)
    assert disk.folders["/x"].fail_append == 0
    # A value that does not fit: false, and the length it needs.
    assert store.put(None, b"install id", data, 4)
    length, out = ctypes.c_size_t(), (ctypes.c_uint8 * 8)()
    assert not store.get(None, b"install id", out, 3, ctypes.byref(length))
    assert length.value == 4
    trouble.check()                                     # nothing went wrong
    # An exception that is not a fault cannot cross C: it fails the test.
    assert not folder.flush(None, b"/x", b"no such file")
    with pytest.raises(ca.HarnessError):
        trouble.check()


def test_the_app_dies_inside_a_callback(plant=None):
    # covers: 1.8, 1.12, S3
    # ctypes cannot carry Died through C.  The process is gone from that
    # point: no later callback reaches the fakes, and Died is raised when
    # the core returns.
    host, keep, private, disk, trouble = host_on_fakes(plant)
    folder = host.folder
    disk.create("/x")
    data = (ctypes.c_uint8 * 4)(*b"one\n")
    disk.folders["/x"].die_in_append = 2
    assert not folder.append(None, b"/x", b"a.log", data, 4)
    assert bytes(disk.folders["/x"].files["a.log"]) == b"on"
    assert not folder.append(None, b"/x", b"a.log", data, 4)
    assert not folder.flush(None, b"/x", b"a.log")
    assert not host.private_storage.put(None, b"folder", data, 4)
    assert bytes(disk.folders["/x"].files["a.log"]) == b"on"
    assert private.get("folder") is None and "a.log" not in disk.folders["/x"].flushed
    with pytest.raises(Died):
        trouble.check()


def test_every_storage_has_its_own_cache_file():
    # covers: 1.9
    # Kept on the storage object: an id() is used again by later objects.
    first, second = FakePrivateStorage(), FakePrivateStorage()
    path = ca.cache_file(first)
    assert ca.cache_file(first) == path and ca.cache_file(second) != path
    wrapped = first.delete_cache
    ca.cache_file(first)
    assert first.delete_cache is wrapped                # wrapped once
    with open(path, "wb") as f:
        f.write(b"x")
    first.delete_cache()
    assert not os.path.exists(path) and first.cache is None


PLANTED = [
    (CreatesAnExistingFolder, test_the_fakes_mean_what_the_header_means),
    (AppendsNoBytes, test_the_fakes_mean_what_the_header_means),
    (NoLengthWhenItDoesNotFit, test_the_fakes_mean_what_the_header_means),
    (SwallowsErrors, test_the_fakes_mean_what_the_header_means),
    (GoesOnAfterDying, test_the_app_dies_inside_a_callback),
    (ForgetsTheDeath, test_the_app_dies_inside_a_callback),
]


@pytest.mark.parametrize("plant, test", PLANTED, ids=[p.__name__ for p, _ in PLANTED])
def test_planted_adapter_bugs_are_caught(plant, test):
    # covers: 1.1, 1.8, 1.12
    with pytest.raises((AssertionError, pytest.fail.Exception)):
        test(plant)


# ---- layers 2 and 4 against the core ---------------------------------------------

USER_ACTIONS = ("create_task", "set_title", "set_icon", "set_priority", "set_length",
                "tick", "untick", "delete", "put_on_todo", "put_on_day", "set_start",
                "change_budget", "create_step", "rename_step", "tick_step", "untick_step",
                "delete_step", "move_step", "move", "start_timer", "stop_timer",
                "still_working", "stop_now", "save_minutes", "undo")

# What each call the replays (harness/replay) and the simulator's Host and
# Install (harness/sim/adapter.py) make on an implementation is on the
# core: a function of the headers, a part of `wp_screen`, or the fakes.
ENTRY_POINTS = dict({
    "edit": "wp_test_edit",
    "start": "wp_open", "exit": "wp_status", "call": "wp_status",
    "cache_token": "wp_test_read_cache_file", "positions": "wp_test_read_cache_file",
    "read_pass": "wp_folder_changed", "thirty_seconds": "wp_thirty_seconds_passed",
    "time_passed": "wp_time_passed", "change_folder": "wp_change_folder",
    "install_id": "WP_KEY_INSTALL_ID", "entries": "wp_test_each_entry",
    "entry": "wp_test_entry", "newest_lc": "wp_test_newest_lc",
    "next_stamp": "wp_test_next_stamp", "value": "wp_test_value",
    "unavailable": "banner", "question_shown": "question", "todo_list": "groups",
    "start_shown": "timer", "own_run": "wp_test_own_run",
    "undo_offered": "wp_test_undo_offered", "day_line": "wp_test_day", "free": "wp_test_day",
    "offers": "wp_test_offers", "clone": "wp_test_clone", "apply_line": "wp_test_apply_line",
    "after_read_pass": "wp_test_after_read_pass",
    "measured_minutes": "wp_test_measured_minutes",
    "clock": "the fakes", "log": "the fakes",
}, **{name: "wp_test_user_action" for name in USER_ACTIONS})


def calls_of_layers_2_and_4():
    """The names of every method or attribute the replays and the
    simulator's adapter use on an implementation."""
    from harness.replay import move, store, timer_driver, undo
    from harness.sim import adapter
    names = {n for cls in (adapter.Host, adapter.Install) for n in vars(cls)
             if not n.startswith("_")}
    listed = timer_driver.__doc__.split("The driver calls exactly these on it:")[1] \
        .split("The actions")[0]
    names |= set(re.findall(r"^    ([a-z_]+)", listed, re.M))
    for module in (move, store, undo):
        with open(module.__file__, encoding="utf-8") as f:
            names |= set(re.findall(r"\bimpl(?:\[[^]]*\])?\.([a-z_]+)", f.read()))
    return names - {"names"}            # the adapters' own note of the task ids


# Entry points a work order adds to waypoint_test.h, with its name: until
# then the header may lack them (docs/PLAN.md, WO-2.14 adds wp_test_edit
# for the store-only runs of the simulator, H15).
PLANNED = {"edit": "WO-2.14"}


def missing_entry_points(text):
    """The calls of layers 2 and 4 the headers `text` have no place for."""
    screen = text.split("typedef struct wp_screen {")[1].split("} wp_screen;")[0]
    missing = []
    for name in sorted(calls_of_layers_2_and_4()):
        where = ENTRY_POINTS.get(name)
        if name in PLANNED and where is not None and where not in text:
            continue
        if where is None:
            missing.append(name)
        elif where.startswith("wp_") and where not in ("wp_status",):
            if not re.search(r"\b%s\(" % where, text) and where not in text:
                missing.append(name)
        elif where in ("banner", "question", "groups", "timer"):
            if where not in screen:
                missing.append(name)
    return missing


def both_headers():
    with open(os.path.join(HEADERS, "waypoint_test.h"), encoding="utf-8") as f:
        return header() + f.read()


def test_every_call_of_layers_2_and_4_has_an_entry_point(text=None):
    # covers: S1, S4, M1, U1, T5
    assert {"apply_line", "clone", "entries", "positions", "offers", "set_length",
            "after_read_pass"} <= calls_of_layers_2_and_4()
    assert missing_entry_points(text or both_headers()) == []


def test_a_missing_entry_point_is_noticed():
    # covers: S1
    text = both_headers()
    for cut in ("wp_test_clone(", "wp_test_each_entry(", "wp_test_read_cache_file(",
                "wp_test_user_action("):
        with pytest.raises(AssertionError):
            test_every_call_of_layers_2_and_4_has_an_entry_point(text.replace(cut, "x("))


def test_text_and_dates_for_the_core():
    assert ca.to_c_text("a\x00b") == b"a\xc0\x80b"
    assert ca.to_c_text("\ud800") == b"\xed\xa0\x80"
    assert ca.to_c_text("\ud83d\ude00") == b"\xed\xa0\xbd\xed\xb8\x80"   # modified UTF-8
    assert ca.to_c_text("café") == "café".encode("utf-8")
    first = datetime.date(1970, 1, 1)
    for days in (0, 1, 58, 59, 60, 365, 20_000, 2_932_896, -1, -719_162):
        date = first + datetime.timedelta(days=days)
        assert ca.civil(days) == (date.year, date.month, date.day)
    assert ca.civil(2_932_897) == (10000, 1, 1)
    assert ca.civil((2 ** 53) // 86_400_000)[0] > 280_000


def test_the_keys_of_private_storage_are_the_headers():
    text = header()
    assert '#define WP_KEY_INSTALL_ID "%s"' % ca.Core.INSTALL_ID_KEY in text
    assert '#define WP_KEY_FOLDER "%s"' % ca.Core.FOLDER_KEY in text


# ---- layer 3 under the M3 scope, on the core --------------------------------------

LIBRARY = os.environ.get("WAYPOINT_CORE_LIB")
REGRESSIONS = sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                            "regressions", "*.py")))
CORPUS_SIZE = 200               # sequences of the corpus (generate.sequence(n, scope.M3))
HYPOTHESIS_BUDGET = 100         # sequences Hypothesis draws


def entry_points_of(a_scope):
    """The functions of the core a comparison under the scope calls: the
    control of every press the scope makes, the two field events, the read
    pass, the clocks, the screen, and the faults of the fakes."""
    names = {function for press, (function, _) in ca.PRESSES.items()
             if press not in a_scope.presses}
    return names | {"wp_open", "wp_close", "wp_field_changed", "wp_field_enter",
                    "wp_folder_changed", "wp_thirty_seconds_passed", "wp_time_passed",
                    "wp_screen_now", "wp_test_fail_cache", "wp_test_cache_faults_left"}


def lacking(library_path, names):
    """The names the shared library has no symbol for (what the core of
    an earlier work order leaves out: WO-3.12 adds the controls)."""
    lib = ctypes.CDLL(library_path)
    return sorted(name for name in names if not hasattr(lib, name))


def test_the_m3_scope_calls_only_what_the_header_declares():
    # The skip of test_m3_on_the_core must not hide a name the header
    # never had: every entry point it waits for is declared, and none of
    # a later milestone's controls is among them.
    names = entry_points_of(scope.M3)
    declared = header() + open(os.path.join(HEADERS, "waypoint_test.h"), encoding="utf-8").read()
    assert [n for n in sorted(names) if not re.search(r"\b%s\(" % n, declared)] == []
    for later in ("wp_undo", "wp_start_timer", "wp_open_panel", "wp_open_note", "wp_use_usual",
                  "wp_move_to_next_day"):
        assert later not in names
    assert {"wp_tick", "wp_put_on_day", "wp_show_view", "wp_screen_now"} <= names


def test_a_core_without_the_entry_points_is_noticed():
    # `lacking` is what makes test_m3_on_the_core skip: a library with
    # only some of the functions is told from one with all of them.
    libc = ctypes.util.find_library("c") or "libc.so.6"
    assert lacking(libc, ["strlen"]) == []
    assert lacking(libc, ["strlen", "wp_screen_now", "wp_tick"]) == ["wp_screen_now", "wp_tick"]


def compare_m3(new_process, corpus_size=CORPUS_SIZE, budget=HYPOTHESIS_BUDGET, a_scope=None):
    """Layer 3 under the M3 scope (or `a_scope`) on `new_process`: the
    corpus, the regressions the scope admits, then Hypothesis.  Raises
    the first `Difference`."""
    a_scope = a_scope or scope.M3
    for number in range(corpus_size):
        steps = generate.sequence(number, a_scope)
        difference = check(record(steps, scope=a_scope), new_process, steps, a_scope)
        if difference is not None:
            raise difference

    admitted = 0
    for path in REGRESSIONS:
        loaded = {}
        with open(path, encoding="utf-8") as f:
            exec(compile(f.read(), path, "exec"), loaded)
        steps = loaded["SEQUENCE"]
        if all(generate.well_formed(step, a_scope) for step in steps):
            admitted += 1
            compare(steps, new_process, scope=a_scope)
    assert admitted > 0

    @settings(max_examples=budget, deadline=None, database=None, derandomize=True,
              suppress_health_check=list(HealthCheck))
    @given(generate.sequences(scope=a_scope))
    def run(steps):
        compare(steps, new_process, scope=a_scope)
    run()


def test_the_m3_comparison_runs_and_finds_a_bug():
    # What test_m3_on_the_core runs, on the reference with the later
    # features off (it passes) and on a plant (it fails).
    compare_m3(reference(scope.M3.app(App)), corpus_size=6, budget=5)
    plant = scope.M3.app(dict(plants.everything())["compare.LengthNotClamped"])
    with pytest.raises(AssertionError):
        compare_m3(reference(plant), corpus_size=20, budget=5)


# test_m3_on_the_core and test_m4_on_the_core ran here until M5 (docs/PLAN.md
# D-M5-12): the references of those scopes have no timer, and the core has
# one from M5 on (a run that another device's line gives this install is
# ended by 6.3, which those references leave alone), so the core is compared
# under the widest scope it fills, test_m5_on_the_core below.  The M3 and M4
# scopes stay, with their own tests on the reference (test_compare.py).


# ---- layer 3 under the M4 scope, on the core (docs/PLAN.md H13c) -------------------

def test_the_m4_scope_calls_only_what_the_header_declares():
    names = entry_points_of(scope.M4)
    declared = header() + open(os.path.join(HEADERS, "waypoint_test.h"), encoding="utf-8").read()
    assert [n for n in sorted(names) if not re.search(r"\b%s\(" % n, declared)] == []
    assert {"wp_undo", "wp_open_panel", "wp_close_panel", "wp_move_to_next_day"} <= names
    for later in ("wp_start_timer", "wp_open_note", "wp_use_usual", "wp_save_minutes_spent"):
        assert later not in names


def test_the_m4_comparison_runs_and_finds_a_bug():
    # What test_m4_on_the_core runs, on the reference with the timer, the
    # note and the question off (it passes) and on a plant of 5.6 (it fails).
    compare_m3(reference(scope.M4.app(App)), corpus_size=6, budget=5, a_scope=scope.M4)
    plant = scope.M4.app(dict(plants.everything())["test_views.MoveWithoutThePanel"])
    with pytest.raises(AssertionError):
        compare_m3(reference(plant), corpus_size=60, budget=5, a_scope=scope.M4)


# ---- layer 3 under the M5 scope, on the core (docs/PLAN.md H13d) -------------------

def test_the_m5_scope_calls_only_what_the_header_declares():
    names = entry_points_of(scope.M5)
    declared = header() + open(os.path.join(HEADERS, "waypoint_test.h"), encoding="utf-8").read()
    assert [n for n in sorted(names) if not re.search(r"\b%s\(" % n, declared)] == []
    assert {"wp_start_timer", "wp_stop_timer", "wp_still_working", "wp_stop_now",
            "wp_save_minutes_spent", "wp_undo", "wp_move_to_next_day"} <= names
    for later in ("wp_open_note", "wp_use_usual", "wp_keep_length"):
        assert later not in names


def test_the_m5_comparison_runs_and_finds_a_bug():
    # What test_m5_on_the_core runs, on the reference with the note off
    # (it passes) and on a plant of the timer rule of 3.4 (it fails).
    compare_m3(reference(scope.M5.app(App)), corpus_size=6, budget=5, a_scope=scope.M5)
    plant = scope.M5.app(dict(plants.everything())["compare.TickLeavesTheTimerRunning"])
    with pytest.raises(AssertionError):
        compare_m3(reference(plant), corpus_size=60, budget=5, a_scope=scope.M5)


@pytest.mark.skipif(not LIBRARY, reason="WAYPOINT_CORE_LIB is not set")
def test_m5_on_the_core():
    # covers: 0.7, 2.1, 2.2, 2.3, 2.4, 2.5, 2.6, 3.1, 3.2, 3.3, 3.4, 3.5, 3.6, 3.7, 3.8, 3.9
    # covers: 4.1, 4.2, 4.3, 4.4, 10.2
    # covers: 5.1, 5.2, 5.3, 5.4, 5.5, 5.6, 7.1, 7.2, 7.3, 7.4, 7.5, 9.1
    # covers: 6.1, 6.2, 6.3, 6.4, 6.5, 10.3, 10.4, 10.5, 10.8, 10.10
    # Layer 3 under the M5 scope (scope.py, H13d) on the core: everything
    # but the note of 8.4-8.6 and the suggestions.
    compare_m3(ca.core(LIBRARY), a_scope=scope.M5)


def test_every_function_of_the_header_is_in_the_library():
    # covers: 0.1
    # Every function waypoint.h declares is defined in the shared library
    # (PLAN M3 harness item 6; the symbol table, as nm shows it).
    if not LIBRARY:
        pytest.skip("WAYPOINT_CORE_LIB is not set")
    # A declaration, not a mention in a comment: the return type, then the name.
    code = re.sub(r"/\*.*?\*/", " ", header(), flags=re.S)
    declared = sorted(set(re.findall(r"^\s*[a-z_][a-z0-9_ ]*[ *]\s*(wp_[a-z0-9_]+)\s*\(", code,
                                     re.M)))
    assert declared, "no function found in waypoint.h"
    assert lacking(LIBRARY, declared) == []
