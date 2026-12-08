"""0.7: a dirty field keeps its content when the value it edits changes elsewhere.

Sequence 84 of the corpus, made small; found with the planted bug named below.
"""

FOUND = 'test_fields.DirtyFieldFollowsTheCache'

SEQUENCE = [
    ('create', 0, 0, 'x'),
    ('meanwhile', 0, 0, 3, 0, 0, 'x', 'x', 0),
]
