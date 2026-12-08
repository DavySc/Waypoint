"""The seeded simulator (HARNESS.md layer 4).

    adapter.py   what the simulator calls on an implementation, and the
                 adapter for the Python reference
    view.py      the rule book read from a folded set of lines: what the
                 checks compute for themselves from the bytes in the folders
    world.py     the devices, the sync tool, the faults and the steps
    checks.py    the guarantees of SPEC.md as assertions
    run.py       run kinds, one run from a seed, the failure report, shrinking

    python -m harness.sim --kind equal --seed 3
"""
