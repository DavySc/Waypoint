"""1.9: the pass that rebuilds the cache is the first that reads a log.

Sequence 136 of the corpus, made small; found with the planted bug named below.
"""

FOUND = 'test_storage_rebuild.TheFirstPassIsThePassWhateverItReads'

SEQUENCE = [
    ('copy', 0, 0, 6),
    ('cold', 0, 1, 0, 2),
]
