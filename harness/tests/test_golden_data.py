"""harness/golden/golden.tsv is what harness/golden/make.py writes, and the
vector generator hands it to the checks that run without Python
(harness/ctests/golden_test.c, WO-2.14)."""
# covers: 1.3, 1.5, 1.7, 1.9

import os

from harness.golden import make
from harness.vectors import gen

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
COMMITTED = os.path.join(ROOT, "harness", "golden", "golden.tsv")


def test_the_committed_golden_file_is_what_make_writes():
    with open(COMMITTED, encoding="utf-8", newline="") as f:
        assert f.read() == make.render(make.generate()), \
            "run: python3 -I harness/golden/make.py"


def test_golden_cases_hold_what_they_are_meant_to_hold():
    rows = make.generate()
    names = [r[1] for r in rows if r[0] == "golden"]
    assert len(names) == len(set(names)) >= 10
    xs = [r for r in rows if r[0] == "x"]
    assert any(r[1] == "damaged" and int(r[2]) > 0 for r in xs)    # 1.9
    assert any(r[1] == "clock" and r[2] == "1" for r in xs)         # 1.14
    assert any(r[1] == "clock" and r[2] == "0" for r in xs)
    assert any(r[1:3] == ("next", "refused") for r in xs)           # 1.12 step 3
    assert any(r[1] == "entry" for r in xs) and any(r[1] == "log" for r in xs)


def test_the_vector_generator_copies_it(tmp_path):
    gen.main(["gen.py", str(tmp_path), "golden"])
    with open(tmp_path / "golden.tsv", encoding="utf-8", newline="") as f:
        copied = [l for l in f.read().split("\n") if l and not l.startswith("#")]
    with open(COMMITTED, encoding="utf-8", newline="") as f:
        own = [l for l in f.read().split("\n") if l and not l.startswith("#")]
    assert copied == own
