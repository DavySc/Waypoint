"""3.10 step 2: a log copied under its own name takes that name, so a later
log of the same change whose copy needs a .from- name does not get it.

Sequence 6 of the M3 corpus after repeating tasks changed it, made small:
the core appended the second copy to the first (folderchange.c kept only
the .from- names it had made).
"""

SEQUENCE = [
    ('folder', 0, 1),
    ('copy', 0, 0, 5),
    ('folder', 0, 1),
]
