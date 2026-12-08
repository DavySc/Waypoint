"""6.3: when a tick elsewhere and another install's run both end the timer, rule 1 decides.

Sequence 103 of the corpus, made small; found with the planted bug named below.
"""

FOUND = 'compare.Rule3TestedBeforeRule1'

SEQUENCE = [
    ('crowd', 0, 0, 0, 0),
    ('forgot', 0, 0, 0, 0, 'x'),
    ('rival', 0, 6, 0, 0),
]
