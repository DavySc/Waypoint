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
"""

from collections import deque

from harness.tlc.tla_value import parse_value


def parse_action(label):
    """'Place(t1,0,FALSE)' -> ('Place', ['t1', 0, False])."""
    name, _, rest = label.partition("(")
    if not rest:
        return name, []
    return name, parse_value("<<" + rest[:-1] + ">>")


def replay(graph, adapter):
    """Returns the number of steps replayed."""
    states = graph["states"]
    outgoing = {}
    for source, label, target in graph["edges"]:
        outgoing.setdefault(source, []).append((label, target))
    reached = {}
    queue = deque()
    for state_id in graph["initial"]:
        reached[state_id] = adapter.start(states[state_id])
        adapter.check(reached[state_id], states[state_id])
        queue.append(state_id)
    steps = 0
    while queue:
        source = queue.popleft()
        for label, target in outgoing.get(source, []):
            impl = adapter.clone(reached[source])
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
                reached[target] = impl
                queue.append(target)
    if len(reached) != len(states) or steps != len(graph["edges"]):
        raise AssertionError("replayed %d of %d states and %d of %d steps"
                             % (len(reached), len(states), steps, len(graph["edges"])))
    return steps
