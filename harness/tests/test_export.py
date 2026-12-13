"""The export on the reference: SPEC.md section 12.

Every test takes the class of the reference, so that it also runs on the
reference with a folder (storage.py).  The C core is held to the same
rules by harness/ctests/export_test.c (export.tsv).
"""

import pytest

from harness.reference.export import HEADER, quote, utc_text
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import install, later, raw, step, task

CLASSES = [Install, App]
HEAD = "﻿" + ",".join(HEADER) + "\r\n"


def rows(a):
    text = a.export_text()
    assert text.startswith(HEAD)
    body = text[len(HEAD):]
    assert body == "" or body.endswith("\r\n")
    return body.split("\r\n")[:-1]


@pytest.mark.parametrize("new", CLASSES)
def test_empty(new):
    # covers: 12.2
    a = install(new)
    assert a.export_text() == HEAD


@pytest.mark.parametrize("new", CLASSES)
def test_order_and_fields(new):
    # covers: 12.2, 12.3
    a = install(new)
    day = a.today()
    t1 = task(a, 1, "Walk", day, 1)
    t2 = task(a, 2, "Buy milk, eggs")
    t3 = task(a, 3, "Write", day, 0)
    s1 = step(a, 10, t3, "outline")
    s2 = step(a, 11, t3, 'say "hi"')
    later(a, a.tick_step, s2)
    later(a, a.set_length, t1, 45)
    later(a, a.set_start, t1, 545)
    later(a, a.tick, t3)
    created = a.value(t3, "created")
    done = a.value(t3, "done")
    assert rows(a) == [
        # Anytime before Morning (4.2); the steps right after their task (4.3).
        f"task,{t3},,Write,task,none,{day},Anytime,,,0,yes,{utc_text(done)},{utc_text(created)}",
        f"step,{s1},{t3},outline,task,,,,,,,,,",
        f'step,{s2},{t3},"say ""hi""",task,,,,,,,yes,,',
        f"task,{t1},,Walk,task,none,{day},Morning,09:05,45,0,,,"
        f"{utc_text(a.value(t1, 'created'))}",
        # The To-do list last.
        f'task,{t2},,"Buy milk, eggs",task,none,,,,,0,,,{utc_text(a.value(t2, "created"))}',
    ]


@pytest.mark.parametrize("new", CLASSES)
def test_hidden_items_and_measured(new):
    # covers: 12.2, 12.3
    a = install(new)
    t1 = task(a, 1, "Kept")
    t2 = task(a, 2, "Gone")
    later(a, a.delete, t2)
    step(a, 10, t2, "lost with its task")
    raw(a, "g0000000000000001", "seg",
        {"task": t1, "by": "0123456789abcdef", "start": 0, "end": 150_000})
    raw(a, "settings", "budget", [0] * 7)
    out = rows(a)
    assert len(out) == 1 and out[0].startswith(f"task,{t1},,Kept,")
    assert out[0].split(",")[10] == "2"          # 2.5 minutes, rounded down (6.4)


@pytest.mark.parametrize("new", CLASSES)
def test_export_changes_nothing(new):
    # covers: 12.1
    a = install(new)
    task(a, 1, "x")
    before = a.screen()
    a.export_text()
    assert a.screen() == before


def test_quote():
    # covers: 12.4
    assert quote("") == ""
    assert quote("plain text") == "plain text"
    assert quote("=1+2") == "=1+2"
    assert quote("a,b") == '"a,b"'
    assert quote('x"y') == '"x""y"'
    assert quote("a\r\nb") == '"a\r\nb"'


def test_utc_text():
    # covers: 12.3
    assert utc_text(0) == "1970-01-01 00:00:00"
    assert utc_text(999) == "1970-01-01 00:00:00"
    assert utc_text(951_782_400_000) == "2000-02-29 00:00:00"
    assert utc_text(253_402_300_799_999) == "9999-12-31 23:59:59"
    assert utc_text(253_402_300_800_000) == "10000-01-01 00:00:00"
    assert utc_text(2 ** 53 - 1) == "287396-10-12 08:59:00"

