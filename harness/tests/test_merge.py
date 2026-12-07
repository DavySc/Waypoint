"""The reference merge rule against SPEC.md 1.5, 1.11, 1.12 step 3."""
# covers: 1.5, 1.11

import itertools

from harness.reference.line import LIMIT, parse_line, write_line
from harness.reference.merge import fold, greatest_lc, next_stamp

A = "000000000000000a"
B = "000000000000000b"


def edit(l, c, d, *writes):
    return parse_line(write_line(l, c, d, list(writes)))


def shown(cache):
    return {k: (e.stamp, w.value) for k, (e, w) in cache.items()}


def test_order_of_comparison():
    by_l = [edit(1, 9, B, ("t", "f", 9)), edit(2, 0, A, ("t", "f", 1))]
    by_c = [edit(1, 1, B, ("t", "f", 9)), edit(1, 2, A, ("t", "f", 1))]
    by_d = [edit(1, 1, A, ("t", "f", 9)), edit(1, 1, B, ("t", "f", 1))]
    by_bytes = [edit(1, 1, A, ("t", "f", 10)), edit(1, 1, A, ("t", "f", 9))]
    prefix = [edit(1, 1, A, ("t", "f", 1)), edit(1, 1, A, ("t", "f", 10))]
    for low, high in (by_l, by_c, by_d, by_bytes, prefix):
        assert shown(fold([low, high])) == shown(fold([high, low]))
        assert fold([low, high])[("t", "f")][0] is high


def test_any_order_and_repeats_give_the_same_cache():
    edits = [
        edit(1, 0, A, ("t", "f", 1), ("t", "g", 1)),
        edit(1, 0, B, ("t", "f", 2)),
        edit(2, 0, A, ("t", "g", 3), ("u", "f", 1)),
        edit(1, 1, B, ("u", "f", 2)),
    ]
    want = shown(fold(edits))
    for order in itertools.permutations(edits):
        assert shown(fold(order)) == want
        assert shown(fold(list(order) + edits[:2])) == want
    assert want[("t", "f")] == ((1, 0, B), 2)
    assert want[("t", "g")] == ((2, 0, A), 3)


def test_greatest_lc_and_next_stamp():
    # covers: 1.12
    assert greatest_lc({}) == (0, 0)
    assert next_stamp({}, 5, A) == (5, 0, A)
    assert next_stamp({}, 0, A) == (0, 1, A)
    cache = fold([edit(7, 3, B, ("t", "f", 1)), edit(7, 2, A, ("t", "g", 1)),
                  edit(6, 9, A, ("u", "f", 1))])
    assert greatest_lc(cache) == (7, 3)
    assert next_stamp(cache, 8, A) == (8, 0, A)
    assert next_stamp(cache, 7, A) == (7, 4, A)
    assert next_stamp(cache, 1, A) == (7, 4, A)
    top = fold([edit(LIMIT - 1, LIMIT - 1, B, ("t", "f", 1))])
    assert next_stamp(top, 1, A) is None
    assert next_stamp({}, LIMIT, A) is None
