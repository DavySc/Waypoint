"""The random comparison (harness/compare, HARNESS.md layer 3), tried on
planted bugs: the core does not exist yet, so what is under test here is
the comparison itself (STYLE.md TEST-5).

- every planted bug of harness/tests, and those of compare/plants.py, is
  told from the reference within `measure.BUDGET` sequences of the
  corpus, or is listed in `plants.KNOWN_MISSES` with the reason;
- the corpus reaches every kind of step and event, every way an edit can
  end, every view with everything that can be open on it;
- a failure is a `Difference` whose text holds the sequence, which can be
  made small and pasted as a file of harness/tests/regressions/.
"""

import glob
import os
import re

import pytest
from hypothesis import HealthCheck, given, settings

from harness.compare import generate, measure, plants
from harness.compare.adapter import Implementation, Reference, reference
from harness.compare.compare import (
    Difference, Reach, check, compare, first_difference, record, regression_source)
from harness.compare.steps import VOCABULARY
from harness.compare.world import World
from harness.reference import views
from harness.reference.storage import App

EVERY = plants.everything()
BY_NAME = dict(EVERY)
HINTS = measure.load_hints()
CORPUS = measure.Corpus()
REGRESSIONS = sorted(glob.glob(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                            "regressions", "*.py")))


# ---- the planted bugs ---------------------------------------------------------

def test_there_are_plants_for_every_part_of_the_rule_book():
    assert len(plants.NEW) >= 30 and len(EVERY) > 700
    assert len(BY_NAME) == len(EVERY)
    documented = " ".join(cls.__doc__ or "" for cls in plants.NEW)
    for section in ("0.7", "1.", "3.", "4.", "5.", "6.", "7.", "8.", "10."):
        assert section in documented, section
    assert set(plants.KNOWN_MISSES) <= set(BY_NAME)
    assert all(len(reason) > 20 for reason in plants.KNOWN_MISSES.values())
    assert set(HINTS) <= set(BY_NAME)


def test_every_planted_bug_is_found_within_the_budget():
    # hints.json only says where to look first; a stale hint costs time,
    # not the result.
    missed = []
    for name, cls in EVERY:
        if name in plants.KNOWN_MISSES:
            continue
        number, difference = CORPUS.found_at(cls, measure.BUDGET, HINTS.get(name))
        if number is None:
            missed.append(name)
    assert missed == []


# The two larger runs take one test per plant, so that pytest-xdist can
# spread them over every core (docs/CI.md); what is checked is unchanged.

@pytest.mark.slow
@pytest.mark.parametrize("name", sorted(plants.KNOWN_MISSES))
def test_the_known_misses_are_still_missed(name):
    # A plant on this list that the corpus now finds must come off it.
    assert CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] is None, name


@pytest.mark.slow
@pytest.mark.parametrize("name", [n for n, _ in EVERY if n not in plants.KNOWN_MISSES])
def test_hints_are_the_first_sequence_that_finds(name):
    # The larger run: every plant against the corpus from its start.
    assert CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] == HINTS.get(name), name


def test_a_stale_hint_costs_only_time():
    cls = BY_NAME["compare.TickLeavesTheTimerRunning"]
    right = CORPUS.found_at(cls, 40)[0]
    assert right is not None
    wrong = (right + 1) % 40
    number, difference = CORPUS.found_at(cls, 40, hint=wrong)
    assert number in (right, wrong) and isinstance(difference, Difference)
    assert CORPUS.found_at(App, 5) == (None, None)       # the reference itself


# ---- what the corpus reaches --------------------------------------------------

REACHED = Reach()
for _n in range(120):
    record(generate.sequence(_n), reach=REACHED)

OUTCOMES = {"written", "dropped", "behind", "refused", "failed", "rebuilt",
            "last step: written", "last step: failed", "last step: rebuilt",
            "last step: refused"}
# Never reached, and why:
#   "disabled": in the mode of 1.10 the controls are disabled and dirty
#     fields are dropped, so no event gets as far as an edit;
#   "last step: behind", "last step: dropped": the last step of a pass
#     runs right after the pass read the own log, and the rules of 6.3
#     never write a value that is already there.
NOT_REACHED = {"disabled", "last step: behind", "last step: dropped"}


def test_every_step_and_event_runs():
    assert set(REACHED.steps) == set(VOCABULARY)
    listed = views.__doc__.split("named after the draft core API")[1] \
        .split("An action can have had to wait")[0]
    controls = set(re.findall(r"([a-z_]+)\(", listed))
    assert len(controls) == 34
    assert {"press " + name for name in controls} <= set(REACHED.events)
    for event in ("field_changed", "field_enter", "read_pass", "thirty", "advance", "jump", "zone",
                  "deliver", "append", "remove", "damage", "restart", "reinstall", "second",
                  "put", "unreadable", "fault_at",
                  "fault fail_append", "fault fail_flush", "fault tear_append",
                  "fault fail_cache", "fault delete_cache", "fault available",
                  "fault read_only", "fault unreadable_own", "fault gone", "fault back"):
        assert REACHED.events[event] > 0, event
    for kind in ("create_task", "title", "length", "create_step", "step_title", "budget",
                 "minutes_spent"):
        assert REACHED.events["field_changed " + kind] > 0, kind
        assert REACHED.events["field_enter " + kind] > 0, kind


def test_every_way_an_edit_ends_is_reached():
    # covers: 1.10, 1.12
    got = {name for name in REACHED.outcomes if not name.startswith("user action")}
    assert got == OUTCOMES
    assert not got & NOT_REACHED


def test_every_view_and_what_is_open_on_it_is_reached():
    # covers: 1.8, 1.10, 5.3, 5.4, 6.5, 8.5, 10.2
    states = set(REACHED.states)
    for view in ("day", "todo", "settings"):
        assert view in states and view + " + question" in states
        assert any(s.startswith(view) and "banner" in s for s in states), view
    for view in ("day", "todo"):
        for top in ("task", "note", "task + note", "task + question"):
            assert "%s + %s" % (view, top) in states, (view, top)
    assert "day + panel" in states
    assert "exit: Cannot open local data" in states
    # The panel is of the day view, and a note or a task view closes it
    # (5.4, 10.2); the settings view has no cards.
    assert not any("panel" in s and ("todo" in s or "task" in s or "note" in s)
                   or "settings" in s and ("task" in s or "note" in s) for s in states)


def test_every_part_of_the_screen_held_something():
    # covers: 1.9, 1.10, 1.14, 3.10, 5.2, 5.3, 6.5, 7.5, 8.5, 10.4, 10.7
    keys = set(REACHED.keys)
    for key in ("banner", "can_edit = True", "can_edit = False", "deleted.text",
                "day.line.text", "day.line.tappable = True", "day.moved.text",
                "day.parts.cards.title", "day.parts.cards.len_undo",
                "day.parts.cards.timer_display", "day.parts.cards.texts.tappable = True",
                "day.parts.cards.ticked = True", "day.parts.create.enabled = False",
                "todo.groups.cards.title", "todo.moved.text", "todo.create.content",
                "task.title.content", "task.length.content", "task.create_step.content",
                "task.steps.title.content", "task.steps.ticked = True", "task.start",
                "note.use", "note.keep", "panel.task", "question.text",
                "question.minutes_spent.content", "settings.budgets.content",
                "settings.damaged", "settings.clock_warning", "settings.folder_error",
                "settings.folder"):
        assert any(k == key or k.startswith(key + " ") or k.startswith(key + ".")
                   for k in keys), key


# ---- the comparison -----------------------------------------------------------

def test_the_reference_equals_itself_on_the_corpus():
    for number in range(12):
        assert check(CORPUS.recording(number), reference()) is None


@settings(max_examples=25, deadline=None, database=None, derandomize=True,
          suppress_health_check=list(HealthCheck))
@given(generate.sequences())
def test_the_reference_equals_itself(steps):
    assert all(generate.well_formed(step) for step in steps)
    compare(steps, reference())


def test_the_corpus_is_well_formed_and_the_same_every_time():
    assert generate.sequence(7) == generate.sequence(7) != generate.sequence(8)
    assert generate.corpus(3, first=5) == [generate.sequence(n) for n in (5, 6, 7)]
    for steps in generate.corpus(30):
        assert generate.SHORTEST <= len(steps) <= generate.LONGEST
        assert all(generate.well_formed(step) for step in steps)
    assert not generate.well_formed(("tick",))
    assert not generate.well_formed(("tick", 0, 8))
    assert not generate.well_formed(("no such step", 0))
    assert not generate.well_formed(("create", 0, 0, 5))
    with pytest.raises(ValueError):
        record([("no such step", 0)])


def test_a_difference_is_reported_with_its_sequence():
    plant = BY_NAME["compare.LengthNotClamped"]
    steps = [("create", 0, 0, "x"), ("length", 0, 0, "9999")]
    assert check(record(steps), reference()) is None
    difference = check(record(steps), reference(plant), steps)
    assert isinstance(difference, Difference) and difference.step == 1
    assert difference.op[:2] == ("field_enter", 0) and "['files']" in difference.where
    shows = check(record([steps[0], ("length", 0, 0, "30")]),
                  reference(BY_NAME["compare.LenUndoLineSaysZeroMinutes"]))
    assert "['screen']" in shows.where and "len_undo" in shows.where
    with pytest.raises(Difference) as caught:
        compare(steps, reference(plant))
    text = str(caught.value)
    assert "SEQUENCE = [" in text and "('length', 0, 0, '9999')," in text


def test_a_difference_in_the_bytes_only():
    # The screens are equal after the append; the files are not.
    class SpaceAfterTheLine(App):
        def _folder(self):
            real = super()._folder()

            class Spaced:
                def __getattr__(self, name):
                    return getattr(real, name)

                def flush(self, name):
                    real.files[name].extend(b"\n")
                    real.flush(name)
            return Spaced()
    steps = [("create", 0, 0, "x")]
    difference = check(record(steps), reference(SpaceAfterTheLine), steps)
    assert difference is not None and "['files']" in difference.where
    assert "['screen']" not in difference.where


def test_an_implementation_that_raises_has_failed():
    class Raises(App):
        def press(self, name, *args):
            raise RuntimeError("no")

    class NeverStarts(App):
        def __init__(self, *args):
            raise RuntimeError("no")
    steps = [("view", 0, 1)]
    difference = check(record(steps), reference(Raises))
    assert difference.step == 0 and difference.got.startswith("raised RuntimeError")
    assert check(record(steps), reference(NeverStarts)).step == -1
    # An error while the reference runs is an error of the harness.
    with pytest.raises(RuntimeError):
        record(steps, reference(Raises))


def test_first_difference():
    assert first_difference({"a": [1, {"b": 2}]}, {"a": [1, {"b": 2}]}) is None
    assert first_difference({"a": [1, {"b": 2}]}, {"a": [1, {"b": 3}]}) == ("['a'][1]['b']", 2, 3)
    assert first_difference([1], [1, 2]) == (".length", 1, 2)
    assert first_difference({"a": 1}, {"b": 1})[0] == "['a']"
    assert first_difference(1, True) == ("", 1, True)       # a type is part of plain data
    assert first_difference((1,), [1]) == ("", (1,), [1])
    assert first_difference(b"a", b"b") == ("", b"a", b"b")


def test_the_interface_is_all_the_comparison_uses():
    # An implementation that is not a subclass of the reference: it hands
    # everything on, through the nine calls of the interface.
    calls = set()

    class Wrapped(Implementation):
        def __init__(self):
            self.inner = Reference()

    def hand_on(name):
        def call(self, *args):
            calls.add(name)
            return getattr(self.inner, name)(*args)
        return call
    names = ("start", "close", "press", "field_changed", "field_enter", "read_pass",
             "thirty_seconds_passed", "time_passed", "screen")
    for name in names:
        setattr(Wrapped, name, hand_on(name))
    for number in range(6):
        assert check(CORPUS.recording(number), Wrapped) is None
    assert calls == set(names)
    assert {n for n in vars(Implementation) if not n.startswith("_")} \
        == set(names) | {"INSTALL_ID_KEY", "FOLDER_KEY"}
    with pytest.raises(NotImplementedError):
        World(Implementation)


# ---- small failing sequences, kept as regression tests ------------------------

def fails_with(cls):
    return lambda steps: check(record(steps), reference(cls)) is not None


def test_a_failing_sequence_is_made_small():
    name = "compare.TickLeavesTheTimerRunning"
    number = CORPUS.found_at(BY_NAME[name], measure.BUDGET, HINTS.get(name))[0]
    steps = CORPUS.steps(number)
    small = generate.shrink(steps, fails_with(BY_NAME[name]))
    assert len(small) <= 4 < len(steps) and fails_with(BY_NAME[name])(small)
    assert all(generate.well_formed(step) for step in small)
    assert not fails_with(App)(small)
    # What is printed can be pasted.
    scope = {}
    exec(regression_source(small, "About.", found=name), scope)
    assert scope["SEQUENCE"] == small and scope["FOUND"] == name
    with pytest.raises(AssertionError):
        generate.shrink(small, fails_with(App))         # it has to fail first


def test_hypothesis_finds_and_shrinks():
    # A plant that any task created shows: Hypothesis finds a sequence
    # and makes it one step.
    cls = BY_NAME["test_tasks.CreateWithAShortId"]
    seen = []

    @settings(max_examples=200, deadline=None, database=None, derandomize=True,
              suppress_health_check=list(HealthCheck))
    @given(generate.sequences(longest=12))
    def run(steps):
        seen.append(len(steps))
        compare(steps, reference(cls))
    with pytest.raises(Difference) as caught:
        run()
    found = caught.value.steps
    assert len(found) == 1 < max(seen) and found[0][0] == "create"
    assert "SEQUENCE = [" in str(caught.value)


def load(path):
    scope = {}
    with open(path, encoding="utf-8") as f:
        exec(compile(f.read(), path, "exec"), scope)
    return scope


def test_there_are_regressions():
    assert len(REGRESSIONS) >= 3


@pytest.mark.parametrize("path", REGRESSIONS, ids=[os.path.basename(p) for p in REGRESSIONS])
def test_regressions(path):
    # Each file: SEQUENCE, a list of steps; FOUND, when the sequence was
    # found with a planted bug, its name.  Against the core this runs the
    # sequence on the core; until then, on the reference and the plant.
    scope = load(path)
    steps = scope["SEQUENCE"]
    assert scope["__doc__"] and all(generate.well_formed(step) for step in steps)
    recording = record(steps)
    assert check(recording, reference()) is None
    if scope.get("FOUND"):
        assert check(recording, reference(BY_NAME[scope["FOUND"]])) is not None
