"""The suggested tasks on the reference: SPEC.md 4.5 and 3.11.

Every test takes the class of the reference, so that it also runs on the
reference with a folder (storage.py).  The C core is held to the same
rules by harness/ctests/api_ui_test.c (api_ui_sug.tsv).
"""

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.storage import App
from harness.tests.lists_kit import install, later, step, task, tid

FRIDAY = "2027-01-15"
CLASSES = [Install, App]


def back(day, n):
    return items.to_day(items.to_date(day).fromordinal(items.to_date(day).toordinal() - n))


def done_on(a, n, title, day, part=0):
    """A task done on `day` in `part` (history when `day` is a recent day)."""
    t = task(a, n, title, day, part)
    later(a, a.tick, t)
    return t


def shown(a):
    return [(s["title"], s["reason"], s["added"]) for s in a.screen()["todo"]["suggested"]]


@pytest.mark.parametrize("new", CLASSES)
def test_usual_on_a_weekday(new):
    # covers: 4.5
    a = install(new, FRIDAY)
    for k, n in enumerate((7, 14)):
        done_on(a, 10 + k, "Long run", back(FRIDAY, n))
    assert shown(a) == []                       # two Fridays: not yet
    done_on(a, 12, "long  RUN", back(FRIDAY, 28))
    # The latest of them gives the title (4.5: greatest day).
    assert shown(a) == [("Long run", "Usual on Fridays", False)]
    # A day 29 days back is not a recent day; one Saturday more counts for tomorrow.
    for k, n in enumerate((6, 13, 27)):
        done_on(a, 20 + k, "Stretch", back(FRIDAY, n))
    assert shown(a) == [("Long run", "Usual on Fridays", False),
                        ("Stretch", "Usual on Saturdays", False)]


@pytest.mark.parametrize("new", CLASSES)
def test_usual_in_a_part_and_taken_keys(new):
    # covers: 4.5
    a = install(new, FRIDAY)
    for k, n in enumerate((1, 2, 3, 4)):
        done_on(a, 10 + k, "Plan tomorrow", back(FRIDAY, n), part=3)
    assert shown(a) == [("Plan tomorrow", "Usual in the evening", False)]
    # Taken: a task like it on the To-do list, or on today or later.
    t = task(a, 30, "plan tomorrow")
    assert shown(a) == []
    later(a, a.put_on_day, t, back(FRIDAY, 5), 1)
    assert shown(a) == [("Plan tomorrow", "Usual in the evening", False)]
    later(a, a.put_on_day, t, FRIDAY, 1)
    assert shown(a) == []


@pytest.mark.parametrize("new", CLASSES)
def test_next_step_add_take_back(new):
    # covers: 4.5, 3.11
    a = install(new, FRIDAY)
    x = task(a, 1, "Frames", FRIDAY, 2)
    later(a, a.set_icon, x, "code")
    s1 = step(a, 2, x, "outline")
    step(a, 3, x, "Run the frame tests")
    assert shown(a) == []                       # no step done yet
    later(a, a.tick_step, s1)
    assert shown(a) == [("Run the frame tests", "Next step of Frames", False)]
    a.press("show_view", "todo")
    a.clock.advance(1)
    a.rng.force((40).to_bytes(8, "big"))
    a.press("add_suggestion", "RUN the frame tests", "Next step of Frames")
    assert shown(a) == [("Run the frame tests", "Next step of Frames", True)]
    added = tid(40)
    assert a.value(added, "title") == "Run the frame tests" and a.value(added, "icon") == "code"
    assert a.value(added, "place") is None and a.value(added, "len") == 0
    assert a.screen()["deleted"] is None        # 7.1: adding fills no slot
    # The check takes it back: the added task is deleted (Undo offered, 7.5).
    a.clock.advance(1)
    a.press("take_back_suggestion", "Run the frame tests", "Next step of Frames")
    assert not a.visible(added)
    assert shown(a) == [("Run the frame tests", "Next step of Frames", False)]
    assert a.screen()["deleted"]["task"] == added
    # Undo brings it back as added (the list keeps the id).
    a.press("undo", added, "deleted")
    assert shown(a) == [("Run the frame tests", "Next step of Frames", True)]
    # "Show other suggestions" forgets the added tasks: the key is then taken.
    a.press("show_other_suggestions")
    assert shown(a) == []


@pytest.mark.parametrize("new", CLASSES)
def test_pages_and_the_date(new):
    # covers: 4.5, 9.1
    a = install(new, FRIDAY)
    titles = ["T%d" % k for k in range(5)]
    n = 100
    for title in titles:
        for d in (1, 2, 3, 4):
            n += 1
            done_on(a, n, title, back(FRIDAY, d), part=1)
    first = shown(a)
    assert [t for t, _, _ in first] == titles[:3]
    a.press("show_other_suggestions")
    assert [t for t, _, _ in shown(a)] == titles[3:]
    a.press("show_other_suggestions")
    assert [t for t, _, _ in shown(a)] == titles[:3]
    a.press("show_other_suggestions")
    a.clock.advance(86_400_000)                 # 9.1: a new day, page 0
    a.time_passed()
    assert a.ui.suggest_page == 0


@pytest.mark.parametrize("new", CLASSES)
def test_controls_name_what_is_shown(new):
    # covers: 0.1, 3.11
    a = install(new, FRIDAY)
    for d in (1, 2, 3, 4):
        done_on(a, 10 + d, "Walk", back(FRIDAY, d), part=2)
    before = len(a.task_ids())
    a.press("add_suggestion", "Walk", "Usual in the morning")     # another reason
    a.press("take_back_suggestion", "Walk", "Usual in the afternoon")  # not added
    assert len(a.task_ids()) == before
    a.press("show_view", "settings")
    a.press("add_suggestion", "Walk", "Usual in the afternoon")   # not shown in Settings
    assert len(a.task_ids()) == before
