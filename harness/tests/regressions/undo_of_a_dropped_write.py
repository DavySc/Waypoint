"""7.3: Undo empties its slot also when step 1 of 1.12 dropped the write.

Sequence 30 of the corpus, made small; found with the planted bug named below.
"""

FOUND = 'compare.UndoKeepsItsSlotWhenTheWriteIsDropped'

SEQUENCE = [
    ('sample', 0, 0, 0, 0),
    ('invalid', 0, 0, 0),
]
