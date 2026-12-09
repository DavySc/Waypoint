"""Replay the exported models against the reference (HARNESS.md layer 2).

The same adapters will drive the core.  Each test also plants a bug in
the implementation and expects the replay to fail (STYLE.md TEST-5).
"""

import os

import pytest

from harness.reference import items
from harness.reference.install import Install
from harness.reference.merge import fold, next_stamp
from harness.reference.line import Invalid, parse_line, write_line
from harness.replay.move import MoveAdapter
from harness.replay.replay import parse_action, parse_split, replay, replay_shard, shards_of
from harness.replay.store import StoreAdapter
from harness.replay.undo import UndoAdapter
from harness.tlc.export import export

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
SPEC = os.path.join(ROOT, "spec")


@pytest.fixture(scope="module")
def graphs():
    cache = {}

    def get(module, config):
        if "TLA_JAR" not in os.environ:
            if os.environ.get("CI"):
                pytest.fail("TLA_JAR is not set")
            pytest.skip("TLA_JAR is not set")
        if (module, config) not in cache:
            cache[module, config] = export(SPEC, module, config)
        return cache[module, config]
    return get


def test_parse_action():
    assert parse_action("Place(t1,0,FALSE)") == ("Place", ["t1", 0, False])
    assert parse_action("Next") == ("Next", [])


class Recorder:
    """An adapter whose implementation is its model state; it records each
    step it is asked to take."""

    def __init__(self):
        self.taken = []

    def start(self, state):
        return state

    def clone(self, impl):
        return impl

    def step(self, impl, name, args, before, after):
        self.taken.append((before, name, after))

    def check(self, impl, state):
        pass


def test_split_parts_take_every_step_once_between_them():
    # A graph with many steps into states reached before: 40 states, each
    # with steps to five others.
    states = {str(k): {"x": k} for k in range(40)}
    edges = [(str(k), "Go(%d)" % d, str((k * 7 + d) % 40)) for k in range(40) for d in range(5)]
    graph = {"states": states, "edges": edges, "initial": ["0"]}
    every = Recorder()
    assert replay(graph, every, split=None) == len(edges)
    assert len(every.taken) == len(edges)
    n = 4
    union = []
    for i in range(n):
        part = Recorder()
        assert replay(graph, part, split=(i, n)) == len(edges)
        assert len(part.taken) < len(edges)
        union.extend(part.taken)
    assert sorted(set(map(repr, union))) == sorted(set(map(repr, every.taken)))
    assert parse_split("2/6") == (2, 6) and parse_split("") is None
    with pytest.raises(ValueError):
        parse_split("6/6")


def steps_of_shard(graph, shard, shards):
    owner = shards_of(graph, shards)
    return sum(1 for source, _, _ in graph["edges"] if owner[source] == shard)


# ---- the shards of a replay --------------------------------------------------

def _random_graph(seed, n=300):
    import random
    rnd = random.Random(seed)
    edges = []
    for v in range(n):
        for _ in range(rnd.randint(0, 4)):
            edges.append((v, "A(%d)" % len(edges), rnd.randrange(n)))
    for v in range(1, n):
        edges.append((rnd.randrange(v), "T(%d)" % len(edges), v))
    return {"states": {v: {"v": v} for v in range(n)}, "edges": edges, "initial": [0]}


class _Walk:
    """An implementation that is the path it took; counts every step."""
    def __init__(self):
        self.stepped = {}

    def start(self, state):
        return [state["v"]]

    def clone(self, impl):
        return list(impl)

    def step(self, impl, name, args, before, after):
        assert impl[-1] == before["v"]
        impl.append(after["v"])
        self.stepped[args[0]] = self.stepped.get(args[0], 0) + 1

    def check(self, impl, state):
        assert impl[-1] == state["v"]


@pytest.mark.parametrize("shards", [1, 2, 5, 16])
def test_the_shards_step_every_edge_once_from_a_reached_state(shards):
    graph = _random_graph(shards)
    walk = _Walk()
    owner = shards_of(graph, shards)
    total = 0
    for shard in range(shards):
        before = dict(walk.stepped)
        got = replay_shard(graph, walk, shard, shards)
        assert got == steps_of_shard(graph, shard, shards)
        total += got
    assert total == len(graph["edges"])
    assert set(walk.stepped) == set(range(len(graph["edges"])))   # every edge
    assert set(owner) == set(graph["states"])
    if shards > 1:   # balanced: no shard has more than twice its share
        loads = [steps_of_shard(graph, k, shards) for k in range(shards)]
        assert max(loads) <= 2 * len(graph["edges"]) / shards


def test_a_shard_finds_a_planted_bug(graphs):
    # TEST-5: the bug of ZeroBudgetMeansNoLimit shows in some shard.
    graph = graphs("WaypointMove", "WaypointMove_zero")
    failed = 0
    for shard in range(4):
        try:
            replay_shard(graph, MoveAdapter(ZeroBudgetMeansNoLimit, [1, 0, 1]), shard, 4)
        except AssertionError:
            failed += 1
    assert failed > 0


def test_the_shards_of_a_model_replay_add_up(graphs):
    graph = graphs("WaypointMove", "WaypointMove_zero")
    assert sum(replay_shard(graph, MoveAdapter(Install, [1, 0, 1]), k, 3)
               for k in range(3)) == 39076


# ---- WaypointMove ----------------------------------------------------------

def test_move_3days(graphs):
    graph = graphs("WaypointMove", "WaypointMove_3days")
    assert replay(graph, MoveAdapter(Install, [1, 1, 2])) == 39008


def test_move_zero(graphs):
    # A day with budget 0, as the source of a move and as the next day.
    graph = graphs("WaypointMove", "WaypointMove_zero")
    assert len(graph["states"]) == 1764
    assert replay(graph, MoveAdapter(Install, [1, 0, 1])) == 39076


@pytest.mark.slow
def test_move(graphs):
    graph = graphs("WaypointMove", "WaypointMove")
    assert replay(graph, MoveAdapter(Install, [2, 3])) == len(graph["edges"])


class LoadSkipsDone(Install):
    def free(self, day):
        done = sum(self.value(t, "len") for t in self.tasks_on(day)
                   if self.value(t, "done") is not None)
        return super().free(day) + done


class BlueLooksAtSourceOnly(Install):
    def offers(self, day):
        out = super().offers(day)
        for o in out:
            o["blue"] = not o["first_amber"]
        return out


class MovesTasksWithStart(Install):
    def offers(self, day):
        out = super().offers(day)
        seen = {o["task"] for o in out}
        if out:
            for t in self.tasks_on(day):
                if t not in seen and self.value(t, "len") > 0 \
                        and self.value(t, "done") is None:
                    out.append(dict(out[0], task=t))
        return out


class MoveKeepsStartDay(Install):
    def move(self, task, day):
        pass


class PutKeepsStart(Install):
    def put_on_day(self, task, day, part):
        place = self.value(task, "place")
        if part == 0 and place is not None and place["start"] is not None:
            part = place["part"]
        super().put_on_day(task, day, part)


@pytest.mark.parametrize("planted", [
    LoadSkipsDone, BlueLooksAtSourceOnly, MovesTasksWithStart,
    MoveKeepsStartDay, PutKeepsStart])
def test_move_replay_catches_planted_bugs(graphs, planted):
    graph = graphs("WaypointMove", "WaypointMove_3days")
    with pytest.raises(AssertionError):
        replay(graph, MoveAdapter(planted, [1, 1, 2]))


class ZeroBudgetMeansNoLimit(Install):
    """A budget of 0 read as "no budget": such a day is never over."""
    def free(self, day):
        if self.value("settings", "budget")[items.to_date(day).weekday()] == 0:
            return 1440 - sum(self.value(t, "len") for t in self.tasks_on(day))
        return super().free(day)


def test_move_zero_replay_catches_a_planted_bug(graphs):
    graph = graphs("WaypointMove", "WaypointMove_zero")
    with pytest.raises(AssertionError):
        replay(graph, MoveAdapter(ZeroBudgetMeansNoLimit, [1, 0, 1]))


# ---- WaypointUndo ----------------------------------------------------------

def test_undo(graphs):
    graph = graphs("WaypointUndo", "WaypointUndo")
    assert replay(graph, UndoAdapter(Install)) == 87525


@pytest.mark.slow
def test_undo_2tasks(graphs):
    # Two tasks: an Undo and its slot touch no other task.  The model's
    # UndoLive and ExpireLive are checks on the model (SPEC.md 7.5 table);
    # TLC passing the config is what the export asks.
    graph = graphs("WaypointUndo", "WaypointUndo_2tasks")
    assert len(graph["states"]) == 160000
    assert replay(graph, UndoAdapter(Install)) == len(graph["edges"]) == 1376000


class UndoEmptiesTheSlotsOfEveryTask(Install):
    def undo(self, task, field):
        offered = self.undo_offered(task, field)
        super().undo(task, field)
        if offered:
            for key in [k for k in self._slots() if k[1] == field]:
                del self._slots()[key]


@pytest.mark.slow
def test_undo_2tasks_replay_catches_a_planted_bug(graphs):
    graph = graphs("WaypointUndo", "WaypointUndo_2tasks")
    with pytest.raises(AssertionError):
        replay(graph, UndoAdapter(UndoEmptiesTheSlotsOfEveryTask))


class OfferIgnoresStamp(Install):
    def undo_offered(self, task, field):
        slot = self._slots().get((task, field))
        entry = self.cache().get((task, field))
        return slot is not None and entry is not None and entry[1].value == slot[1]


class OfferIgnoresValue(Install):
    def undo_offered(self, task, field):
        slot = self._slots().get((task, field))
        entry = self.cache().get((task, field))
        return slot is not None and entry is not None and entry[0].stamp == slot[2]


class SlotSurvivesMidnight(Install):
    def _slots(self):
        return self._slot


class MoveWithinDayFillsSlot(Install):
    def _act(self, now, writes, creating=False):
        return super()._act(now, [(i, f, v) for i, f, v in writes], creating=False) \
            if not any(f == "place" for _, f, _ in writes) else self._fill(now, writes)

    def _fill(self, now, writes):
        before = self.value(writes[0][0], "place")
        outcome, stamp, kept = self.edit(now, writes)
        for item, field, value in kept:
            self._slots()[item, field] = (before, value, stamp)
        return outcome


# Not planted: an Undo that leaves its slot filled.  The slot's stamp can
# never match the field again, so nothing shown differs.


class UndoRestoresDefault(Install):
    def undo(self, task, field):
        if self.undo_offered(task, field):
            self.edit(self.now(), [(task, field, None if field == "place" else 10)])
            del self._slots()[task, field]


@pytest.mark.parametrize("planted", [
    OfferIgnoresStamp, OfferIgnoresValue, SlotSurvivesMidnight,
    MoveWithinDayFillsSlot, UndoRestoresDefault])
def test_undo_replay_catches_planted_bugs(graphs, planted):
    graph = graphs("WaypointUndo", "WaypointUndo")
    with pytest.raises(AssertionError):
        replay(graph, UndoAdapter(planted))


# ---- WaypointStore ---------------------------------------------------------

class Merge:
    """The reference merge behind the three calls the Store adapter uses."""

    def __init__(self, device):
        self.edits = []

    def clone(self):
        other = type(self)(None)
        other.edits = list(self.edits)
        return other

    def apply_line(self, line):
        try:
            self.edits.append(parse_line(line))
        except Invalid:
            pass

    def entry(self, item, field):
        found = fold(self.edits).get((item, field))
        return None if found is None else found[0].stamp + (found[1].value,)

    def next_stamp(self, now, install_id):
        return next_stamp(fold(self.edits), now, install_id)


def test_store(graphs):
    config = os.path.join(ROOT, "harness", "tlc", "configs", "WaypointStore_replay")
    graph = graphs("WaypointStore", config)
    assert replay(graph, StoreAdapter(Merge)) == 181966


@pytest.mark.slow
def test_store_with_a_shared_install_id(graphs):
    graph = graphs("WaypointStore", "WaypointStore_clones")
    assert replay(graph, StoreAdapter(Merge)) == 1062028


# The same two replays with the C core behind the adapter (WO-2.14): every
# model device is a core (wp_open on fakes, its install id the model's) and
# every model state a wp_test_clone.  Run when WAYPOINT_CORE_LIB names the
# shared library built with waypoint_test.h.

LIBRARY = os.environ.get("WAYPOINT_CORE_LIB")
needs_core = pytest.mark.skipif(not LIBRARY, reason="WAYPOINT_CORE_LIB is not set")


@needs_core
def test_store_on_the_core(graphs):
    # covers: 1.5, 1.11, 1.12, S1, S2, S3, S4
    from harness.compare.core_adapter import core_store
    config = os.path.join(ROOT, "harness", "tlc", "configs", "WaypointStore_replay")
    graph = graphs("WaypointStore", config)
    assert replay(graph, StoreAdapter(core_store(LIBRARY))) == 181966


@needs_core
@pytest.mark.slow
def test_store_with_a_shared_install_id_on_the_core(graphs):
    # covers: 1.5, 1.11, 1.12, S1, S2, S3, S4
    from harness.compare.core_adapter import core_store
    graph = graphs("WaypointStore", "WaypointStore_clones")
    assert replay(graph, StoreAdapter(core_store(LIBRARY))) == 1062028


# ---- WaypointMove and WaypointUndo on the core (docs/PLAN.md H12b) ----------
#
# The adapters drive the core through harness/compare/core_adapter.py
# CoreReplayInstall: the rules by wp_test_user_action, free and the
# offers by wp_test_day and wp_test_offers, Undo on offer by
# wp_test_undo_offered, every model state a wp_test_clone.  Until the core
# has M4 (WO-4.08), the same path runs on the reference behind the
# adapter's Python face (harness/tests/core_standin.py), with and without
# planted bugs, so that the path itself is known to work and to catch.

@needs_core
def test_move_3days_on_the_core(graphs):
    # covers: 5.1, 5.3, 5.4, 5.6, M1b, M1c, M2, M3, M4
    from harness.compare.core_adapter import core_install
    graph = graphs("WaypointMove", "WaypointMove_3days")
    assert replay(graph, MoveAdapter(core_install(LIBRARY), [1, 1, 2])) == 39008


@needs_core
def test_move_zero_on_the_core(graphs):
    # covers: 5.1, 5.3, 5.6, M2, M3, M4
    from harness.compare.core_adapter import core_install
    graph = graphs("WaypointMove", "WaypointMove_zero")
    assert replay(graph, MoveAdapter(core_install(LIBRARY), [1, 0, 1])) == 39076


@needs_core
def test_undo_on_the_core(graphs):
    # covers: 7.1, 7.2, 7.3, 7.4, U1, U2, U3, U4
    from harness.compare.core_adapter import core_install
    graph = graphs("WaypointUndo", "WaypointUndo")
    assert replay(graph, UndoAdapter(core_install(LIBRARY))) == 87525


@needs_core
@pytest.mark.slow
def test_move_on_the_core(graphs):
    # covers: 5.1, 5.3, 5.4, 5.6, M1b, M1c, M2, M3, M4
    from harness.compare.core_adapter import core_install
    graph = graphs("WaypointMove", "WaypointMove")
    assert replay(graph, MoveAdapter(core_install(LIBRARY), [2, 3])) == len(graph["edges"])


@needs_core
@pytest.mark.slow
def test_undo_2tasks_on_the_core(graphs):
    # covers: 7.1, 7.2, 7.3, 7.4, U1, U2, U3, U4
    from harness.compare.core_adapter import core_install
    graph = graphs("WaypointUndo", "WaypointUndo_2tasks")
    assert replay(graph, UndoAdapter(core_install(LIBRARY))) == 1376000


def test_move_through_the_core_adapter(graphs):
    # covers: 5.1, 5.3, 5.6, M2, M3, M4
    from harness.tests.core_standin import standin_install
    assert replay(graphs("WaypointMove", "WaypointMove_3days"),
                  MoveAdapter(standin_install(), [1, 1, 2])) == 39008
    assert replay(graphs("WaypointMove", "WaypointMove_zero"),
                  MoveAdapter(standin_install(), [1, 0, 1])) == 39076


def test_undo_through_the_core_adapter(graphs):
    # covers: 7.1, 7.2, 7.3, 7.4, U1, U2, U3, U4
    from harness.tests.core_standin import standin_install
    assert replay(graphs("WaypointUndo", "WaypointUndo"),
                  UndoAdapter(standin_install())) == 87525


@pytest.mark.parametrize("planted", [LoadSkipsDone, BlueLooksAtSourceOnly, MovesTasksWithStart,
                                     MoveKeepsStartDay, PutKeepsStart])
def test_the_core_adapter_catches_planted_move_bugs(graphs, planted):
    # covers: M1b, M1c, M2
    from harness.tests.core_standin import standin_install
    with pytest.raises(AssertionError):
        replay(graphs("WaypointMove", "WaypointMove_3days"),
               MoveAdapter(standin_install(planted), [1, 1, 2]))


@pytest.mark.parametrize("planted", [OfferIgnoresStamp, OfferIgnoresValue, SlotSurvivesMidnight,
                                     MoveWithinDayFillsSlot, UndoRestoresDefault])
def test_the_core_adapter_catches_planted_undo_bugs(graphs, planted):
    # covers: U1, U2, U3, U4
    from harness.tests.core_standin import standin_install
    with pytest.raises(AssertionError):
        replay(graphs("WaypointUndo", "WaypointUndo"), UndoAdapter(standin_install(planted)))


class LastLineWins(Merge):
    def entry(self, item, field):
        for e in reversed(self.edits):
            for w in e.writes:
                if (w.item, w.field) == (item, field):
                    return e.stamp + (w.value,)
        return None


class IgnoresCounter(Merge):
    def next_stamp(self, now, install_id):
        l, c, d = super().next_stamp(now, install_id)
        return (l, 0, d)


class WallClockStamp(Merge):
    def next_stamp(self, now, install_id):
        return (now, 0, install_id)


class AppliesTornLines(Merge):
    def apply_line(self, line):
        try:
            parse_line(line)
        except Invalid:
            line = write_line(9, 9, "0" * 16, [("t0000000000000000", "torn", 0)])
        super().apply_line(line)


@pytest.mark.parametrize("planted", [
    LastLineWins, IgnoresCounter, WallClockStamp, AppliesTornLines])
def test_store_replay_catches_planted_bugs(graphs, planted):
    config = os.path.join(ROOT, "harness", "tlc", "configs", "WaypointStore_replay")
    graph = graphs("WaypointStore", config)
    with pytest.raises(AssertionError):
        replay(graph, StoreAdapter(planted))
