"""The adapter for the C core (harness/compare/core_adapter.py), as far as
it can be checked without a core: its mirror of the header's structs, the
four interfaces on the fakes, and that the header's `wp_screen` has a
place for everything `screen()` of the reference holds.
"""

import ctypes
import datetime
import os
import re
import shutil
import subprocess

import pytest

from harness.compare import core_adapter as ca
from harness.compare import generate
from harness.compare.compare import record
from harness.fakes.interfaces import (
    FakeClock, FakeDisk, FakePrivateStorage, FakeRandom)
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
             "wp_timer_control"}
    assert named - enums == set(ca.STRUCTS)
    assert "copy" not in dict(ca.WpFolder._fields_)        # HARNESS.md layer 1
    assert "(*copy)" not in header()


SAMPLE_ARGS = {
    "show_view": ("todo",), "open_task": (TASK,), "open_note": (TASK, True),
    "set_icon": (TASK, "book"), "set_priority": (TASK, 2), "tick": (TASK,),
    "untick": (TASK,), "delete_task": (TASK,), "put_on_todo": (TASK,),
    "put_on_day": (TASK, "2026-12-08", 1), "set_start": (TASK, 570),
    "clear_start": (TASK,), "tick_step": (STEP,), "untick_step": (STEP,),
    "delete_step": (STEP,), "move_step": (STEP, None), "change_folder": ("/shared/a",),
    "move_to_next_day": (TASK,), "start_timer": (TASK,), "stop_timer": (TASK,),
    "undo": (TASK, "len", [5, 0, "0123456789abcdef"]), "use_usual": (TASK, 30),
    "keep_length": (TASK,), "close_task": (TASK,), "close_note": (TASK,)}


def test_every_event_has_a_function_in_the_header():
    # Every control `press` accepts (the list in the docstring of
    # reference/views.py), the two field events, the read pass and the
    # 30-second tick.
    text = header()
    listed = views.__doc__.split("named after the draft core API")[1] \
        .split("An action can have had to wait")[0]
    controls = set(re.findall(r"([a-z_]+)\(", listed))
    assert len(controls) == 33 and controls == set(ca.PRESSES)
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
    assert ca.field_to_c(("create_task", "todo")).kind == ca.FIELD_KINDS.index("create_todo")
    assert ca.field_to_c(("create_task", 3)).index == 3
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
                                                "keep": "Keep 1 h", "minutes": 5}))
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


def test_text_and_dates_for_the_core():
    assert ca.to_c_text("a\x00b") == b"a\xc0\x80b"
    assert ca.to_c_text("\ud800") == b"\xed\xa0\x80"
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
