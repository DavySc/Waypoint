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

from harness.compare import generate, measure, plants, scope
from harness.compare.adapter import Implementation, Reference, reference
from harness.compare.compare import (
    Difference, Reach, check, compare, first_difference, record, regression_source)
from harness.compare.steps import OUTSIDE_THE_CORPUS, VOCABULARY
from harness.compare.world import World
from harness.compare.core_adapter import PRESSES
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
# 300: the corpus of steps on cards (PLAN D-S) with the suggestions of 4.5
# first takes a suggestion back in sequence 279.
for _n in range(300):
    record(generate.sequence(_n), reach=REACHED)

# "disabled": the name of the device is given in the mode of 1.10 too
# (1.15; the device_name step, docs/PLAN.md D-D-6), and no edit is made.
OUTCOMES = {"written", "dropped", "behind", "refused", "failed", "rebuilt", "disabled",
            "last step: written", "last step: failed", "last step: rebuilt",
            "last step: refused"}
# Never reached, and why:
#   "last step: behind", "last step: dropped": the last step of a pass
#     runs right after the pass read the own log, and the rules of 6.3
#     never write a value that is already there.
NOT_REACHED = {"last step: behind", "last step: dropped"}


def test_every_step_and_event_runs():
    assert set(REACHED.steps) == set(VOCABULARY)
    listed = views.__doc__.split("named after the draft core API")[1] \
        .split("An action can have had to wait")[0]
    controls = set(re.findall(r"([a-z_]+)\(", listed))
    # set_day_count: D-V-1; drop_on_todo, drop_on_day: D-O-6; fold_steps, unfold_steps: D-S-4;
    # set_step_icon: D-I-4; suggestions: 3.11, 4.5; the Month view and the add sheet: D-MA-5;
    # tick_step_of, untick_step_of, set_repeat: D-R-12; save_typed_minutes: D-L-4;
    # set_device_name (no control, the name of 1.15): D-D-6
    assert len(controls) == 62 and OUTSIDE_THE_CORPUS <= controls
    assert {"press " + name for name in controls - OUTSIDE_THE_CORPUS} <= set(REACHED.events)
    assert not {"press " + name for name in OUTSIDE_THE_CORPUS} & set(REACHED.events)
    for event in ("field_changed", "field_enter", "read_pass", "thirty", "advance", "jump", "zone",
                  "deliver", "append", "remove", "damage", "restart", "reinstall", "second",
                  "put", "unreadable", "fault_at",
                  "fault fail_append", "fault fail_flush", "fault tear_append",
                  "fault fail_cache", "fault delete_cache", "fault available",
                  "fault read_only", "fault unreadable_own", "fault gone", "fault back"):
        assert REACHED.events[event] > 0, event
    for kind in ("create_task", "title", "length", "create_step", "step_title", "budget",
                 "minutes_spent", "typed_minutes"):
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
    # (5.4, 10.2); the settings view has no cards, so no note opens there,
    # but the glance does open a task view over it (10.8).
    assert "settings + task" in states
    assert not any("panel" in s and ("todo" in s or "task" in s or "note" in s)
                   or "settings" in s and "note" in s for s in states), sorted(states)


def test_every_part_of_the_screen_held_something():
    # covers: 1.9, 1.10, 1.14, 3.10, 5.2, 5.3, 6.5, 7.5, 8.5, 10.4, 10.7
    keys = set(REACHED.keys)
    for key in ("banner", "can_edit = True", "can_edit = False", "deleted.text",
                "day.line.text", "day.line.tappable = True", "day.moved.text",
                "day.parts.cards.title", "day.parts.cards.len_undo",
                "day.parts.cards.timer_display", "day.parts.cards.texts.tappable = True",
                "day.parts.cards.ticked = True", "day.parts.create.enabled = False",
                "todo.groups.cards.title", "todo.moved.text", "todo.groups.create.content",
                "task.title.content", "task.length.content", "task.create_step.content",
                "task.steps.title.content", "task.steps.ticked = True", "task.start",
                "day.parts.cards.fold", "day.parts.cards.steps.title",
                "day.parts.cards.steps.ticked = True", "todo.groups.cards.steps.title",
                "task.steps.icon", "day.parts.cards.steps.icon",
                "note.use", "note.keep", "panel.task", "question.text",
                "question.minutes_spent.content", "settings.budgets.content",
                "settings.damaged", "settings.clock_warning", "settings.folder_error",
                "settings.folder", "settings.this_device", "settings.devices",
                "settings.conflict_copies"):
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


# ---- the M3 scope (scope.py, docs/PLAN.md D-M3-13) -----------------------------------

M3 = scope.M3
M3_CORPUS = measure.Corpus(scope=M3)
M3_HINTS = measure.load_hints(M3)
M3_PLANTS = [(n, cls) for n, cls in EVERY
             if M3.has_plant(n, cls) and n not in plants.KNOWN_MISSES]
M3_MISSES = scope.KNOWN_MISSES

SCOPED = Reach()
for _n in range(400):
    record(generate.sequence(_n, M3), reach=SCOPED, scope=M3)

LATER_KEYS = ("deleted", "panel", "note", "question", "glance")
LATER_CARD_KEYS = ("timer", "timer_display", "len_undo", "len_undo_stamp")


def test_the_scope_names_controls_and_steps_that_exist():
    assert M3.presses <= set(PRESSES) and len(M3.presses) == 18   # set_device_name: D-D-6
    assert M3.fields == {"minutes_spent", "typed_minutes"}
    assert M3.left_out < set(VOCABULARY)
    assert set(M3.vocabulary) == set(VOCABULARY) - M3.left_out
    assert M3.rules >= {"0.7", "2.1", "3.9", "4.4", "10.2"}


def test_a_step_left_out_makes_only_operations_of_later_milestones():
    # Each step of the left-out kinds, with every argument at 0, on an
    # app that has a task shown and open, makes operations the scope does
    # not allow; every other kind of the vocabulary makes one that it does
    # allow somewhere in the corpus.  The glance steps are left out for
    # another reason (scope.GLANCE_STEPS): they press controls of the
    # glance, which the scope projects away; and so is the device_name
    # step (scope.DEVICE_STEPS), whose name is given after a restart and
    # whose lines the scope projects away.
    for kind in sorted(M3.left_out - set(scope.GLANCE_STEPS) - set(scope.DEVICE_STEPS)):
        spec = VOCABULARY[kind][1]
        step = (kind,) + tuple("x" if a in ("t", "u") else 0 for a in spec)
        steps = [("create", 0, 0, "x"), ("open_task", 0, 0), step]
        made = [op for number, op, _ in record(steps) if number == 2]
        assert not any(M3.allows(op) for op in made), (kind, made)
    allowed = set()
    for seed in range(100):
        steps = generate.sequence(seed, M3)
        for number, op, _ in record(steps, scope=M3):
            if op is not None:
                allowed.add(steps[number][0])
    assert allowed == set(M3.vocabulary)


def test_the_filter_keeps_every_operation_of_the_milestone():
    assert M3.allows(("press", 0, "tick", "t" + "0" * 16))
    assert M3.allows(("field_changed", 0, ("length", "t" + "0" * 16), "5"))
    assert M3.allows(("field_enter", 0, ("budget", 2)))
    assert M3.allows(("advance", 5)) and M3.allows(("fault", 0, "fail_append"))
    assert not M3.allows(("press", 0, "undo", "t" + "0" * 16, "len", [0, 0, "x"]))
    assert not M3.allows(("press", 1, "open_panel"))
    assert not M3.allows(("field_changed", 0, ("minutes_spent", None), "5"))
    assert not M3.allows(("field_enter", 1, ("minutes_spent", None)))


def test_the_projection_drops_what_later_milestones_own_and_cuts_texts():
    screen = record([("create", 0, 0, "x")])[-1][2][0][0]
    full = record([("create", 0, 0, "x")])[-1][2][0][0]
    shown = M3.project(screen)
    assert screen == full                           # the projection is a copy
    assert not set(LATER_KEYS) & set(shown)
    assert "line" not in shown["day"] and "moved" not in shown["day"]
    assert "next" not in shown["day"] and screen["day"]["next"]["text"] == "Next: x"
    card = shown["day"]["parts"][0]["cards"][0]
    assert not set(LATER_CARD_KEYS) & set(card) and card["title"] == "x"
    assert "line" in screen["day"] and "timer" in screen["day"]["parts"][0]["cards"][0]
    todo = M3.project(dict(screen, view="todo", day=None,
                           todo={"moved": None, "groups": [{"heading": "High", "cards": [
                               dict(card, timer="start", len_undo="u")]}], "create": {}}))
    assert "moved" not in todo["todo"] and "timer" not in todo["todo"]["groups"][0]["cards"][0]
    # Texts up to the first U+0000, in every part and in the second process's.
    assert M3.project({"exit": "a\x00b"}) == {"exit": "a"}
    cut = M3.project(dict(screen, banner="x\x00y", task=None))
    assert cut["banner"] == "x"
    assert M3.project(None) is None
    assert M3.observe((screen, None, {"f": b"a\x00b"}))[1:] == (None, {"f": b"a\x00b"})


def test_every_screen_under_the_scope_has_nothing_of_later_milestones():
    for number in range(8):
        for _, _, seen in M3_CORPUS.recording(number):
            for screen, second, _ in seen.values():
                for shown in (screen, second):
                    if shown is None or "exit" in shown:
                        continue
                    assert not set(LATER_KEYS) & set(shown)
                    for card in scope._cards(shown):
                        assert not set(LATER_CARD_KEYS) & set(card)


def test_the_scope_is_a_corpus_of_its_own_and_the_same_every_time():
    assert generate.sequence(7, M3) == generate.sequence(7, M3) != generate.sequence(7)
    assert generate.corpus(3, first=5, scope=M3) == [generate.sequence(n, M3) for n in (5, 6, 7)]
    for steps in generate.corpus(30, scope=M3):
        assert all(generate.well_formed(step, M3) for step in steps)
        assert not {step[0] for step in steps} & M3.left_out
    assert generate.well_formed(("open_panel", 0)) and not generate.well_formed(("open_panel", 0), M3)
    assert generate.well_formed(("tick", 0, 3), M3)


def test_the_reference_equals_itself_under_the_scope():
    for number in range(12):
        assert check(M3_CORPUS.recording(number), reference(M3.app(App)), scope=M3) is None
    assert M3.app(App) is M3.app(App)
    app = M3.app(App)(*(lambda d: (d.clock, d.rng, d.private, d.disk))(
        __import__("harness.compare.world", fromlist=["Device"]).Device(0)))
    assert app.note("t" + "0" * 16) is None and app.running_card() is None
    assert app.took_text("t" + "0" * 16) is None and app.timer_control("t" + "0" * 16) is None
    assert app.timer_display("t" + "0" * 16) is None and app.offers("2026-12-07") == []
    assert app.question() is False


def test_what_is_dropped_or_cut_is_not_compared_but_the_rest_is():
    class Junk(App):
        """Shows later milestones' parts, and a text with U+0000 and more."""
        def screen(self):
            screen = super().screen()
            if "exit" in screen:
                return screen
            screen["note"] = {"task": "t" + "1" * 16, "use": "Use 5 min", "keep": "Keep 1 h",
                              "minutes": 5}
            screen["panel"] = []
            screen["deleted"] = {"task": "x", "text": "y", "stamp": [0, 0, "z"]}
            for card in scope._cards(screen):
                card["timer"], card["len_undo"] = "start", "Changed"
                card["title"] += "\x00more"
            return screen
    steps = [("create", 0, 0, "x"), ("open_task", 0, 0), ("view", 0, 1)]
    recording = record(steps, scope=M3)
    assert check(recording, reference(M3.app(Junk)), steps, M3) is None
    assert check(record(steps), reference(Junk), steps) is not None
    # A bug that shows is still found.
    plant = BY_NAME["compare.LengthNotClamped"]
    steps = [("create", 0, 0, "x"), ("length", 0, 0, "9999")]
    assert check(record(steps, scope=M3), reference(M3.app(plant)), steps, M3) is not None
    with pytest.raises(Difference):
        compare(steps, reference(M3.app(plant)), scope=M3)
    compare(steps, reference(M3.app(App)), scope=M3)


def test_an_implementation_never_gets_an_operation_of_a_later_milestone():
    seen = []

    class Watching(App):
        def press(self, name, *args):
            seen.append(name)
            super().press(name, *args)

        def field_changed(self, field, content, before=None):
            seen.append(field[0])
            super().field_changed(field, content, before)

        def field_enter(self, field):
            seen.append(field[0])
            super().field_enter(field)
    for number in range(20):
        assert check(M3_CORPUS.recording(number), reference(M3.app(Watching)), scope=M3) is None
    assert seen and not set(seen) & (M3.presses | M3.fields)


# What the scope's corpus reaches (the first 400 sequences).

def test_the_scope_reaches_every_event_of_the_milestone():
    pressed = {name[len("press "):] for name in SCOPED.events if name.startswith("press ")}
    assert pressed == set(PRESSES) - M3.presses - OUTSIDE_THE_CORPUS
    # set_day_count: D-V-1; drop_on_todo, drop_on_day: D-O-6; fold_steps, unfold_steps: D-S-4;
    # set_step_icon: D-I-4; tick_step_of, untick_step_of, set_repeat: D-R-12
    assert len(pressed) == 30
    for event in ("field_changed", "field_enter", "read_pass", "thirty", "advance", "jump", "zone",
                  "deliver", "append", "remove", "damage", "restart", "reinstall", "second",
                  "put", "unreadable", "fault_at", "power",
                  "fault fail_append", "fault fail_flush", "fault tear_append",
                  "fault fail_cache", "fault delete_cache", "fault available",
                  "fault read_only", "fault unreadable_own", "fault gone", "fault back"):
        assert SCOPED.events[event] > 0, event
    assert set(SCOPED.steps) == set(M3.vocabulary)


def test_the_scope_reaches_every_kind_of_field():
    kinds = ("create_task", "title", "length", "create_step", "step_title", "budget")
    for kind in kinds:
        assert SCOPED.events["field_changed " + kind] > 0, kind
        assert SCOPED.events["field_enter " + kind] > 0, kind
    assert not [e for e in SCOPED.events if "minutes_spent" in e]
    assert {e.split()[1] for e in SCOPED.events if e.startswith("field_") and " " in e} == set(kinds)


def test_the_scope_reaches_every_way_an_edit_ends():
    # covers: 1.10, 1.12
    # Behind, refused, failed and rebuilt (see OUTCOMES above), but none in
    # the last step of a read pass: the only rule of that step is 6.3, the
    # timer ending, and D-M3-10 leaves the timer out of M3 (scope.py: the
    # reference's `end_after_read_pass` does nothing; core/src/store.h:
    # the last step is NULL until M5).  No edit is made there, so none
    # can end there.
    # Nor "disabled": in the mode of 1.10 the controls are disabled and dirty
    # fields are dropped, and the device_name step, which gives the name
    # there, is left out of the scope (scope.DEVICE_STEPS).
    got = {name for name in SCOPED.outcomes if not name.startswith("user action")}
    assert got == {name for name in OUTCOMES
                   if not name.startswith("last step") and name != "disabled"}
    assert {"behind", "refused", "failed", "rebuilt"} <= got


def test_the_scope_reaches_every_view_and_what_is_open_on_it():
    # covers: 1.8, 1.10, 4.1, 4.2, 10.2
    states = set(SCOPED.states)
    for view in ("day", "todo", "settings"):
        assert view in states and view + " + banner" in states, view
    for view in ("day", "todo"):
        assert view + " + task" in states and view + " + task + banner" in states, view
    assert "exit: Cannot open local data" in states
    # What later milestones own is never open.  (A settings view can have a
    # task view: a press of open_task that waited finds the card on the
    # glance, 10.8, whose own steps the scope leaves out.)
    assert not any(w in s for s in states for w in ("panel", "note", "question"))


def test_the_scope_reaches_every_part_of_the_screen_it_compares():
    # covers: 1.9, 1.10, 1.14, 3.10, 10.2
    keys = set(SCOPED.keys)
    for key in ("banner", "can_edit = True", "can_edit = False", "day.parts.cards.title",
                "day.parts.cards.texts.text", "day.parts.cards.ticked = True",
                "day.parts.create.enabled = False", "todo.groups.cards.title",
                "todo.groups.create.content", "task.title.content", "task.length.content",
                "task.create_step.content", "task.steps.title.content", "task.steps.ticked = True",
                "task.start", "settings.budgets.content", "settings.damaged",
                "settings.clock_warning", "settings.folder_error", "settings.folder"):
        assert any(k == key or k.startswith(key + " ") or k.startswith(key + ".")
                   for k in keys), key


# The plants on the rules of M3.

def test_there_are_plants_on_the_rules_of_m3():
    assert len(M3_PLANTS) > 400
    assert {n.split(".")[0] for n, _ in M3_PLANTS} >= {"compare", "test_fields", "test_views",
                                                      "test_lists", "test_steps", "test_tasks"}
    assert set(M3_MISSES) <= {n for n, _ in M3_PLANTS}
    assert all(len(reason) > 20 for reason in M3_MISSES.values())
    assert set(M3_HINTS) <= {n for n, _ in M3_PLANTS}


def test_every_plant_on_the_rules_of_m3_is_found_under_the_scope_within_the_budget():
    # Hints only say where to look first (see the test of the whole
    # comparison).
    missed = [name for name, cls in M3_PLANTS if name not in M3_MISSES
              and M3_CORPUS.found_at(cls, measure.BUDGET, M3_HINTS.get(name))[0] is None]
    assert missed == []


@pytest.mark.slow
@pytest.mark.parametrize("name", sorted(M3_MISSES))
def test_the_misses_under_the_scope_are_still_missed(name):
    assert M3_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] is None, name


@pytest.mark.slow
@pytest.mark.parametrize("name", [n for n, _ in M3_PLANTS if n not in M3_MISSES])
def test_the_hints_under_the_scope_are_the_first_sequence_that_finds(name):
    assert M3_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] == M3_HINTS.get(name), name


@settings(max_examples=25, deadline=None, database=None, derandomize=True,
          suppress_health_check=list(HealthCheck))
@given(generate.sequences(scope=M3))
def test_the_reference_equals_itself_under_the_scope_on_hypothesis_sequences(steps):
    assert all(generate.well_formed(step, M3) for step in steps)
    compare(steps, reference(M3.app(App)), scope=M3)


def test_the_regressions_the_scope_admits_hold_under_it():
    admitted = 0
    for path in REGRESSIONS:
        steps = load(path)["SEQUENCE"]
        if all(generate.well_formed(step, M3) for step in steps):
            admitted += 1
            compare(steps, reference(M3.app(App)), scope=M3)
    assert admitted > 0


# ---- the M4 scope (scope.py, docs/PLAN.md H13c) -----------------------------------

M4 = scope.M4
M4_CORPUS = measure.Corpus(scope=M4)
M4_HINTS = measure.load_hints(M4)
M4_PLANTS = [(n, cls) for n, cls in EVERY
             if M4.has_plant(n, cls) and n not in plants.KNOWN_MISSES]
M4_MISSES = scope.M4_KNOWN_MISSES
# Sequences of the M4 corpus the reach tests look at: 600 since repeating
# tasks changed the corpus (its first Move on a blue offer is sequence 554).
M4_REACHED = 600
M4_LATER_KEYS = ("note", "question", "glance")
M4_LATER_CARD_KEYS = ("timer", "timer_display")


class _M4Reach:
    """What the M4 corpus reaches that no screen alone says: recorded with
    a reference that notes it (Move on a blue or an outlined offer, Undo
    with a stamp that is no longer its slot's, the local date changing
    while the panel is open or while a slot is filled)."""

    def __init__(self):
        self.seen = set()
        self.screens = []
        notes = self.seen

        class Noting(App):
            def press(self, name, *args):
                if name == "move_to_next_day":
                    for offer in self.panel_offers():
                        if offer["task"] == args[0]:
                            notes.add("move, blue" if offer["blue"] else "move, outlined")
                if name == "undo":
                    slot = self._slot.get((args[0], args[1]))
                    if slot is None or list(slot[2]) != list(args[2] or []):
                        notes.add("undo with a stale stamp")
                return super().press(name, *args)

            def refresh(self):
                if self.exit is None and self._slot_day not in (None, self.today()):
                    if self.ui.panel:
                        notes.add("date change with the panel open")
                    if self._slot:
                        notes.add("date change empties filled slots")
                super().refresh()
        for number in range(M4_REACHED):
            for _, _, seen in record(generate.sequence(number, M4),
                                     reference(M4.app(Noting)), scope=M4):
                self.screens += [s for observed in seen.values() for s in observed[:2]
                                 if s is not None and "exit" not in s]


_M4_REACH = None


def m4_reach():
    global _M4_REACH
    if _M4_REACH is None:
        _M4_REACH = _M4Reach()
    return _M4_REACH


def test_the_m4_scope_adds_move_undo_and_the_panel_to_m3():
    assert M4.presses == M3.presses - {"move_to_next_day", "undo", "open_panel", "close_panel"}
    assert {"start_timer", "use_usual", "open_note", "save_minutes_spent"} <= M4.presses
    assert M4.fields == {"minutes_spent", "typed_minutes"}
    assert M4.left_out == M3.left_out - {"open_panel", "close_panel", "move", "undo"}
    assert M4.rules == M3.rules | {"5.1", "5.2", "5.3", "5.4", "5.5", "5.6", "7.1", "7.2",
                                   "7.3", "7.4", "7.5", "9.1"}
    assert M4.allows(("press", 0, "undo", "t" + "0" * 16, "len", [0, 0, "x"]))
    assert M4.allows(("press", 1, "open_panel")) and M4.allows(("press", 1, "close_panel"))
    assert M4.allows(("press", 0, "move_to_next_day", "t" + "0" * 16))
    assert not M4.allows(("press", 0, "start_timer", "t" + "0" * 16))
    assert not M4.allows(("field_changed", 0, ("minutes_spent", None), "5"))
    assert set(M4_MISSES) <= {n for n, _ in M4_PLANTS}


def test_the_m4_projection_keeps_the_lines_and_the_panel():
    screen = record([("create", 0, 0, "x")])[-1][2][0][0]
    shown = M4.project(screen)
    assert not set(M4_LATER_KEYS) & set(shown)
    assert {"deleted", "panel"} <= set(shown)
    assert "line" in shown["day"] and "moved" in shown["day"]
    card = shown["day"]["parts"][0]["cards"][0]
    assert not set(M4_LATER_CARD_KEYS) & set(card)
    assert {"len_undo", "len_undo_stamp"} <= set(card)


def test_the_m4_reference_offers_and_has_no_timer():
    # covers: 5.3
    app = M4.app(App)(*(lambda d: (d.clock, d.rng, d.private, d.disk))(
        __import__("harness.compare.world", fromlist=["Device"]).Device(0)))
    assert M4.app(App) is M4.app(App)
    assert app.note("t" + "0" * 16) is None and app.running_card() is None
    assert app.timer_control("t" + "0" * 16) is None and app.question() is False
    assert app.own_run() is None
    # This install's run, as a line of another device can give it, is
    # still not offered (5.3): offers() asks the real own_run.
    asked = []

    class Run(App):
        def own_run(self):
            asked.append(True)
            return {"task": "t" + "1" * 16, "start": 0}

        def free(self, day):            # an over day, so that 5.3 asks for the run
            return -10
    run_app = M4.app(Run)(*(lambda d: (d.clock, d.rng, d.private, d.disk))(
        __import__("harness.compare.world", fromlist=["Device"]).Device(0)))
    assert run_app.own_run() is None and not asked
    run_app.offers("2030-01-01")
    assert asked


def test_the_reference_equals_itself_under_the_m4_scope():
    for number in range(12):
        assert check(M4_CORPUS.recording(number), reference(M4.app(App)), scope=M4) is None
    for number in range(8):
        for _, _, seen in M4_CORPUS.recording(number):
            for screen, second, _ in seen.values():
                for shown in (screen, second):
                    if shown is None or "exit" in shown:
                        continue
                    assert not set(M4_LATER_KEYS) & set(shown)
                    for card in scope._cards(shown):
                        assert not set(M4_LATER_CARD_KEYS) & set(card)


@settings(max_examples=15, deadline=None, database=None, derandomize=True,
          suppress_health_check=list(HealthCheck))
@given(generate.sequences(scope=M4))
def test_the_reference_equals_itself_under_the_m4_scope_on_hypothesis_sequences(steps):
    assert all(generate.well_formed(step, M4) for step in steps)
    compare(steps, reference(M4.app(App)), scope=M4)


def test_the_m4_scope_reaches_every_offer_form():
    # covers: 5.2, 5.3, 5.4, 5.5
    forms = set()
    for screen in m4_reach().screens:
        line = (screen.get("day") or {}).get("line")
        if line:
            forms.add("line " + ("over" if line["text"].endswith(" over") else
                                 "exactly" if line["text"] == "Fits exactly" else "free"))
            if line["tappable"]:
                forms.add("tappable")
        for offer in screen.get("panel") or []:
            forms.add("primary" if offer["primary"] else "outlined")
            first = offer["lines"][0]["text"]
            forms.add("first: " + ("free" if " then has " in first else
                                   "exactly" if first.endswith(" then fits exactly") else
                                   "still over" if " is still " in first else first))
            forms.add("second line" if len(offer["lines"]) == 2 else "one line")
    assert forms >= {"line over", "line exactly", "line free", "tappable", "primary",
                     "outlined", "first: free", "first: exactly", "first: still over",
                     "second line", "one line"}, forms


def test_the_m4_scope_reaches_move_undo_and_every_undo_line():
    # covers: 5.6, 7.1, 7.3, 7.4, 7.5, 9.1
    reach = m4_reach()
    lines = set()
    for screen in reach.screens:
        if (screen.get("day") or {}).get("moved"):
            lines.add("moved on a day")
        if (screen.get("todo") or {}).get("moved"):
            lines.add("moved on the To-do list")
        if screen.get("deleted"):
            lines.add("deleted")
        if any(card.get("len_undo") for card in scope._cards(screen)):
            lines.add("len")
    assert lines == {"moved on a day", "moved on the To-do list", "deleted", "len"}, lines
    assert reach.seen >= {"move, blue", "move, outlined", "undo with a stale stamp",
                          "date change with the panel open",
                          "date change empties filled slots"}, reach.seen


def test_there_are_plants_on_the_rules_of_m4():
    assert len(M4_PLANTS) > len(M3_PLANTS)
    assert set(M4_HINTS) <= {n for n, _ in M4_PLANTS}
    assert all(len(reason) > 20 for reason in M4_MISSES.values())
    # The plants of rules 5 and 7 written for the comparison and the views.
    on_5_and_7 = [n for n, cls in M4_PLANTS if n.startswith("compare.") and re.search(
        r"\b[57]\.\d\b", (cls.__doc__ or "").split(":")[0])]
    assert len(on_5_and_7) >= 3


def test_every_plant_on_the_rules_of_m4_is_found_under_the_scope_within_the_budget():
    # covers: 5.1, 5.2, 5.3, 5.4, 5.5, 5.6, 7.1, 7.2, 7.3, 7.4, 7.5, 9.1
    missed = [name for name, cls in M4_PLANTS if name not in M4_MISSES
              and M4_CORPUS.found_at(cls, measure.BUDGET, M4_HINTS.get(name))[0] is None]
    assert missed == []


@pytest.mark.slow
@pytest.mark.parametrize("name", sorted(M4_MISSES))
def test_the_misses_under_the_m4_scope_are_still_missed(name):
    assert M4_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] is None, name


@pytest.mark.slow
@pytest.mark.parametrize("name", [n for n, _ in M4_PLANTS if n not in M4_MISSES])
def test_the_hints_under_the_m4_scope_are_the_first_sequence_that_finds(name):
    assert M4_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] == M4_HINTS.get(name), name


def test_the_regressions_the_m4_scope_admits_hold_under_it():
    admitted = 0
    for path in REGRESSIONS:
        steps = load(path)["SEQUENCE"]
        if all(generate.well_formed(step, M4) for step in steps):
            admitted += 1
            compare(steps, reference(M4.app(App)), scope=M4)
    assert admitted > 0


# ---- the M5 scope (scope.py, docs/PLAN.md H13d) -----------------------------------

M5 = scope.M5
M5_CORPUS = measure.Corpus(scope=M5)
M5_HINTS = measure.load_hints(M5)
M5_PLANTS = [(n, cls) for n, cls in EVERY
             if M5.has_plant(n, cls) and n not in plants.KNOWN_MISSES]
M5_MISSES = scope.M5_KNOWN_MISSES
M5_REACHED = 400                        # sequences of the M5 corpus the reach test looks at
M5_ADDED_PRESSES = {"start_timer", "stop_timer", "still_working", "stop_now", "save_typed_minutes",
                    "save_minutes_spent"}


def test_the_m5_scope_adds_the_timer_and_the_question_to_m4():
    assert M5.presses == M4.presses - M5_ADDED_PRESSES
    assert {"use_usual", "keep_length", "open_note", "add_suggestion"} <= M5.presses
    assert M5.fields == frozenset()
    assert M5.left_out == M4.left_out - {"minutes", "start", "stop", "still", "stop_now", "save",
                                         "glance_tick", "start_next", "typed", "typed_undo"}
    assert M5.rules == M4.rules | {"6.1", "6.2", "6.3", "6.4", "6.5", "10.3", "10.4", "10.5",
                                   "10.8", "10.10", "6.6"}
    assert M5.allows(("press", 0, "start_timer", "t" + "0" * 16))
    assert M5.allows(("press", 0, "stop_now"))
    assert M5.allows(("field_changed", 0, ("minutes_spent", None), "5"))
    assert not M5.allows(("press", 0, "open_note", "t" + "0" * 16, True))
    assert not M5.allows(("press", 0, "use_usual", "t" + "0" * 16, 30))
    assert set(M5_MISSES) <= {n for n, _ in M5_PLANTS}


def test_the_m5_projection_keeps_the_timer_and_the_question():
    screen = record([("create", 0, 0, "x")])[-1][2][0][0]
    shown = M5.project(screen)
    assert "note" not in shown and "question" in shown
    assert {"deleted", "panel"} <= set(shown)
    card = shown["day"]["parts"][0]["cards"][0]
    assert {"timer", "timer_display", "len_undo", "len_undo_stamp"} <= set(card)
    # 10.8, 10.10: the glance and the next line are compared, the note of a
    # glance card is not (M6), as on every other card.
    assert shown["glance"]["next"] == card["task"] and shown["day"]["next"] is not None
    assert shown["glance"]["days"][0]["cards"][0]["card"] == card
    guess = {"text": "guess", "colour": "grey", "tappable": False}
    glance = dict(screen["glance"], running=dict(card, texts=[guess]))
    assert M5.project(dict(screen, glance=glance))["glance"]["running"]["texts"] == []


def test_the_glance_steps_press_the_controls_of_the_glance():
    # covers: 10.8, 10.10
    steps = [("create", 0, 0, "x"), ("view", 0, 2), ("glance_tick", 0, 0, 3),
             ("close_task", 0), ("glance_tick", 0, 0, 0), ("glance_tick", 0, 0, 0),
             ("start_next", 0), ("view", 0, 1), ("glance_tick", 0, 0, 2)]
    made = [op[2] for _, op, _ in record(steps) if op is not None and op[0] == "press"]
    assert made == ["show_view", "open_task", "close_task", "tick", "untick", "start_timer",
                    "show_view", "stop_timer"], made


def test_the_m5_reference_has_the_timer_and_no_note():
    # covers: 6.1, 6.2
    device = __import__("harness.compare.world", fromlist=["Device"]).Device(0)
    app = M5.app(App)(device.clock, device.rng, device.private, device.disk)
    assert M5.app(App) is M5.app(App)
    task = app.create_task("x")
    assert app.note(task) is None and app.timer_control(task) == "start"
    app.start_timer(task)
    assert app.own_run()["task"] == task and app.running_card() == task
    assert app.timer_control(task) == "stop" and app.question() is False
    device.clock.advance(120 * 60_000)
    assert app.question() is True
    app.stop_now()
    assert app.own_run() is None and app.measured_minutes(task) == 120


def test_the_reference_equals_itself_under_the_m5_scope():
    for number in range(12):
        assert check(M5_CORPUS.recording(number), reference(M5.app(App)), scope=M5) is None
    for number in range(8):
        for _, _, seen in M5_CORPUS.recording(number):
            for screen, second, _ in seen.values():
                for shown in (screen, second):
                    if shown is not None and "exit" not in shown:
                        assert "note" not in shown


@settings(max_examples=15, deadline=None, database=None, derandomize=True,
          suppress_health_check=list(HealthCheck))
@given(generate.sequences(scope=M5))
def test_the_reference_equals_itself_under_the_m5_scope_on_hypothesis_sequences(steps):
    assert all(generate.well_formed(step, M5) for step in steps)
    compare(steps, reference(M5.app(App)), scope=M5)


def test_the_m5_scope_reaches_the_timer_and_the_question():
    # covers: 6.1, 6.2, 6.3, 6.5, 10.3, 10.4, 10.5
    reach = Reach()
    forms = set()
    for number in range(M5_REACHED):
        for _, _, seen in record(generate.sequence(number, M5), reach=reach, scope=M5):
            for observed in seen.values():
                for screen in observed[:2]:
                    if screen is None or "exit" in screen:
                        continue
                    if screen["question"]:
                        forms.add("question")
                        if screen["question"]["minutes_spent"]["content"]:
                            forms.add("minutes typed")
                    for card in scope._cards(screen):
                        if card["timer"] == "stop":
                            forms.add("running card")
                            if any(t["colour"] == "amber" for t in card["texts"]):
                                forms.add("running card, amber")
                        assert (card["timer"] is None) == card["ticked"]     # 10.3
                        if any(t["text"].startswith("took ") for t in card["texts"]):
                            forms.add("took")
    assert forms == {"question", "minutes typed", "running card", "running card, amber",
                     "took"}, forms
    for name in sorted(M5_ADDED_PRESSES):
        assert reach.events["press " + name] > 0, name
    assert reach.events["field_changed minutes_spent"] > 0
    assert reach.events["field_enter minutes_spent"] > 0
    assert set(reach.steps) == set(M5.vocabulary)
    # 6.3 after a read pass: the edit in the pass's last step.
    assert reach.outcomes["last step: written"] > 0


def test_there_are_plants_on_the_rules_of_m5():
    assert len(M5_PLANTS) > len(M4_PLANTS)
    assert set(M5_HINTS) <= {n for n, _ in M5_PLANTS}
    assert all(len(reason) > 20 for reason in M5_MISSES.values())
    on_6 = [n for n, cls in M5_PLANTS if n.startswith("compare.") and re.search(
        r"\b6\.\d\b", (cls.__doc__ or "").split(":")[0])]
    assert len(on_6) >= 8


def test_every_plant_on_the_rules_of_m5_is_found_under_the_scope_within_the_budget():
    # covers: 6.1, 6.2, 6.3, 6.4, 6.5, 10.3, 10.4, 10.5
    missed = [name for name, cls in M5_PLANTS if name not in M5_MISSES
              and M5_CORPUS.found_at(cls, measure.BUDGET, M5_HINTS.get(name))[0] is None]
    assert missed == []


@pytest.mark.slow
@pytest.mark.parametrize("name", sorted(M5_MISSES))
def test_the_misses_under_the_m5_scope_are_still_missed(name):
    assert M5_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] is None, name


@pytest.mark.slow
@pytest.mark.parametrize("name", [n for n, _ in M5_PLANTS if n not in M5_MISSES])
def test_the_hints_under_the_m5_scope_are_the_first_sequence_that_finds(name):
    assert M5_CORPUS.found_at(BY_NAME[name], measure.BUDGET)[0] == M5_HINTS.get(name), name


def test_the_regressions_the_m5_scope_admits_hold_under_it():
    admitted = 0
    for path in REGRESSIONS:
        steps = load(path)["SEQUENCE"]
        if all(generate.well_formed(step, M5) for step in steps):
            admitted += 1
            compare(steps, reference(M5.app(App)), scope=M5)
    assert admitted > 0
