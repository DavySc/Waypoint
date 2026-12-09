"""Replay every step of an exported TLA+ state graph (HARNESS.md layer 2).

An adapter maps the model to an implementation.  It has:

    start(state)          a new implementation in the model's initial state
    clone(impl)           an independent copy
    step(impl, name, args, before, after)
                          do the model action on the implementation;
                          `before` and `after` are the model's states
    check(impl, state)    raise AssertionError unless the implementation
                          is in this model state

Every step of the graph is taken exactly once, from an implementation
that reached its starting state along some path from the initial state.

Split i/n (`split`, or WAYPOINT_REPLAY_SPLIT=i/n for a CI runner): every
part still takes each step that first reaches a state (it needs those
implementations to go on), and of the other steps only those whose
`step_part` is i.  So n parts together take every step of the graph, and
each takes about states + steps/n of them instead of all steps.  The part
of a step depends only on the model states and the action, not on the
state ids or order of one TLC export, so separate runs agree.
"""

import os
import zlib

from harness.tlc.tla_value import parse_value


def parse_split(text):
    """'2/6' -> (2, 6); None or '' -> None."""
    if not text:
        return None
    i, n = (int(x) for x in text.split("/"))
    if not 0 <= i < n:
        raise ValueError("split %s: need 0 <= i < n" % text)
    return i, n


def step_part(before, label, after, n):
    """The part (0 <= part < n) that takes this step when it does not first
    reach its target state."""
    key = "%r\x00%s\x00%r" % (before, label, after)
    return zlib.crc32(key.encode("utf-8")) % n


def parse_action(label):
    """'Place(t1,0,FALSE)' -> ('Place', ['t1', 0, False])."""
    name, _, rest = label.partition("(")
    if not rest:
        return name, []
    return name, parse_value("<<" + rest[:-1] + ">>")


FROM_ENVIRONMENT = "WAYPOINT_REPLAY_SPLIT"


def replay(graph, adapter, split=FROM_ENVIRONMENT):
    """Returns the number of steps of the graph: replayed, or for a split,
    taken by some part (each part checks that it took all of its own).
    split: (i, n), None for the whole graph, or by default what
    WAYPOINT_REPLAY_SPLIT says (unset: the whole graph)."""
    if split == FROM_ENVIRONMENT:
        split = parse_split(os.environ.get("WAYPOINT_REPLAY_SPLIT"))
    states = graph["states"]
    outgoing = {}
    for source, label, target in graph["edges"]:
        outgoing.setdefault(source, []).append((label, target))
    reached = set()
    # The implementation of each state still to be stepped from.  Depth
    # first (a stack), and dropped once stepped from, so that a large
    # graph does not keep one live copy (with its open files) per state:
    # the store replay on the C core ran out of file descriptors.
    waiting = {}
    queue = []
    for state_id in graph["initial"]:
        waiting[state_id] = adapter.start(states[state_id])
        adapter.check(waiting[state_id], states[state_id])
        reached.add(state_id)
        queue.append(state_id)
    steps = 0
    skipped = 0
    while queue:
        source = queue.pop()
        origin = waiting.pop(source)
        for label, target in outgoing.get(source, []):
            if (split is not None and target in reached and
                    step_part(states[source], label, states[target], split[1]) != split[0]):
                skipped += 1
                continue
            impl = adapter.clone(origin)
            name, args = parse_action(label)
            try:
                adapter.step(impl, name, args, states[source], states[target])
                adapter.check(impl, states[target])
            except AssertionError as e:
                raise AssertionError("%s from state %s: %s\nbefore: %r\nafter:  %r"
                                     % (label, source, e, states[source],
                                        states[target])) from e
            steps += 1
            if target not in reached:
                reached.add(target)
                waiting[target] = impl
                queue.append(target)
    if len(reached) != len(states) or steps + skipped != len(graph["edges"]):
        raise AssertionError("replayed %d of %d states and %d (+%d left to other parts) of %d steps"
                             % (len(reached), len(states), steps, skipped, len(graph["edges"])))
    return steps + skipped
