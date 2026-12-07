"""Reference for the merge rule: SPEC.md 1.5, 1.11 and 1.12 step 3."""

from harness.reference.line import LIMIT


def _rank(edit, write):
    return (edit.l, edit.c, edit.d.encode("ascii"), write.value_bytes)


def fold(edits):
    """The cache that a set of edits gives (1.5), in any order.

    Returns {(item, field): (edit, write)} holding the greatest write of
    each field.
    """
    cache = {}
    for edit in edits:
        for write in edit.writes:
            key = (write.item, write.field)
            if key not in cache or _rank(edit, write) > _rank(*cache[key]):
                cache[key] = (edit, write)
    return cache


def greatest_lc(cache):
    """(L, C) of 1.11."""
    return max(((e.l, e.c) for e, _ in cache.values()), default=(0, 0))


def next_stamp(cache, now, install_id):
    """The stamp of a new edit (1.12 step 3), or None when it is refused."""
    big_l, big_c = greatest_lc(cache)
    l, c = (now, 0) if now > big_l else (big_l, big_c + 1)
    if l >= LIMIT or c >= LIMIT:
        return None
    return (l, c, install_id)
