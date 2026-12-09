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

Split i/n (`split`, or WAYPOINT_REPLAY_SPLIT=i/n for a CI runner): the
graph's states are dealt out to n parts as whole subtrees of a
breadth-first spanning tree, balanced by step count (`shards_of`); part
i takes the steps out of its own states, after the tree steps that lead
to them (`replay_shard`).  So n parts together take every step exactly
once, and each takes about 1/n of them.  The parts depend only on the
graph, so separate runs on one TLC export agree.
"""

import os

from harness.tlc.tla_value import parse_value


def parse_split(text):
    """'2/6' -> (2, 6); None or '' -> None."""
    if not text:
        return None
    i, n = (int(x) for x in text.split("/"))
    if not 0 <= i < n:
        raise ValueError("split %s: need 0 <= i < n" % text)
    return i, n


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
    if split is not None:
        replay_shard(graph, adapter, split[0], split[1])   # checks its own count
        return len(graph["edges"])
    # The whole graph is the one part of a split into one: each state is
    # reached along the breadth-first spanning tree, so by a shortest path.
    # (A plain depth-first walk reached states along paths thousands of
    # steps long, and an implementation that keeps its history, as the
    # reference does, got slower with every step: test_move went from 7 to
    # 53 minutes.)  Implementations are kept only along the tree path being
    # walked, so a large graph on the C core does not run out of files.
    return replay_shard(graph, adapter, 0, 1)


# ---- split replay ------------------------------------------------------------
#
# A large graph on a slow implementation (the store on the C core: about a
# million steps) takes over an hour on one core.  `replay_shard` steps only
# the edges out of the states of one shard; the shards together step every
# edge exactly once, each from an implementation that reached the edge's
# source along a path from an initial state, as `replay` does.

def _spanning_tree(graph):
    """Breadth-first: the states in visiting order, and for each state
    other than an initial one the index of the edge it was reached by."""
    edges = graph["edges"]
    outgoing = {}
    for index, (source, _, _) in enumerate(edges):
        outgoing.setdefault(source, []).append(index)
    parent_edge = {}
    order = list(dict.fromkeys(graph["initial"]))
    seen = set(order)
    for v in order:                      # grows while it is walked
        for index in outgoing.get(v, []):
            target = edges[index][2]
            if target not in seen:
                seen.add(target)
                parent_edge[target] = index
                order.append(target)
    if len(seen) != len(graph["states"]):
        raise AssertionError("%d of %d states are reachable"
                             % (len(seen), len(graph["states"])))
    return order, parent_edge, outgoing


def shards_of(graph, shards):
    """For each state, the shard (0 .. shards-1) that steps from it.
    Whole subtrees of the spanning tree go to one shard, dealt out so that
    the shards have about the same number of steps."""
    edges = graph["edges"]
    order, parent_edge, outgoing = _spanning_tree(graph)
    children = {}
    for v in order:
        if v in parent_edge:
            children.setdefault(edges[parent_edge[v]][0], []).append(v)
    weight = {}                          # steps out of v's subtree
    for v in reversed(order):
        weight[v] = len(outgoing.get(v, [])) + sum(weight[c] for c in children.get(v, []))
    # Open the heaviest subtree until there are enough pieces to balance;
    # an opened state keeps only its own steps.
    pieces = set(dict.fromkeys(graph["initial"]))
    opened = []
    while len(pieces) < 16 * shards:
        heaviest = max(pieces, key=lambda v: (weight[v], v))
        if not children.get(heaviest):
            break
        pieces.remove(heaviest)
        opened.append(heaviest)
        pieces.update(children[heaviest])
    jobs = [(weight[v], v) for v in pieces] + [(len(outgoing.get(v, [])), v) for v in opened]
    load = [0] * shards
    owner = {}
    for w, v in sorted(jobs, key=lambda j: (-j[0], j[1])):
        k = min(range(shards), key=lambda k: (load[k], k))
        owner[v] = k
        load[k] += w
    for v in order:                      # the rest of a piece: its root's
        if v not in owner:
            owner[v] = owner[edges[parent_edge[v]][0]]
    return owner


def replay_shard(graph, adapter, shard, shards):
    """Replays the steps out of the states of shard `shard` of `shards`
    (see `shards_of`); returns how many.  To reach a state of its own, a
    shard also takes (and checks) the tree steps that lead there."""
    states, edges = graph["states"], graph["edges"]
    order, parent_edge, outgoing = _spanning_tree(graph)
    owner = shards_of(graph, shards)
    mine = {v for v in order if owner[v] == shard}
    needed = set()                       # mine, or on the tree path to one
    for v in mine:
        while v not in needed:
            needed.add(v)
            if v not in parent_edge:
                break
            v = edges[parent_edge[v]][0]
    tree_children = {}
    for v in order:
        if v in parent_edge and v in needed:
            tree_children.setdefault(edges[parent_edge[v]][0], []).append(v)

    def step(origin, index):
        source, label, target = edges[index]
        impl = adapter.clone(origin)
        name, args = parse_action(label)
        try:
            adapter.step(impl, name, args, states[source], states[target])
            adapter.check(impl, states[target])
        except AssertionError as e:
            raise AssertionError("%s from state %s: %s\nbefore: %r\nafter:  %r"
                                 % (label, source, e, states[source], states[target])) from e
        return impl

    steps = 0
    stack = []
    for v in dict.fromkeys(graph["initial"]):
        if v in needed:
            impl = adapter.start(states[v])
            adapter.check(impl, states[v])
            stack.append((v, impl))
    while stack:
        v, origin = stack.pop()
        carried = {}
        if v in mine:
            for index in outgoing.get(v, []):
                impl = step(origin, index)
                steps += 1
                target = edges[index][2]
                if parent_edge.get(target) == index and target in needed:
                    carried[target] = impl
        for child in tree_children.get(v, []):
            impl = carried[child] if child in carried else step(origin, parent_edge[child])
            stack.append((child, impl))
    expected = sum(len(outgoing.get(v, [])) for v in mine)
    if steps != expected:
        raise AssertionError("shard %d of %d replayed %d of its %d steps"
                             % (shard, shards, steps, expected))
    return steps
