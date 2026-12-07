"""Tests of the rule-coverage script itself."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "coverage"))
import rule_coverage as rc  # noqa: E402

SPEC = """
## 1. Storage

1.1 The app works in one folder, see
3.6 or 5.6 for a wrapped line that is not a rule.

1.12 **Making an edit**

| S1 | The cache equals | checked |
| T2b | Every segment | checked |
## 11. What was run

11.1 not a rule
| Config | Size |
"""


def test_spec_ids_finds_rules_and_guarantees_and_skips_section_11():
    assert rc.spec_ids(SPEC) == ["1.1", "1.12", "S1", "T2b"]


def test_covered_ids_reads_python_and_c_comments(tmp_path):
    (tmp_path / "a.py").write_text("# covers: 1.1, S1\n")
    (tmp_path / "b.c").write_text("// covers: 1.12\n")
    (tmp_path / "notes.txt").write_text("# covers: T2b\n")
    (tmp_path / "c.py").write_text('x = "# covers: 9.9"\n')
    found = rc.covered_ids([str(tmp_path)])
    assert sorted(found) == ["1.1", "1.12", "S1"]


def test_report_lists_uncovered_unknown_and_stale():
    ids = ["1.1", "1.12", "S1"]
    uncovered, unknown, stale = rc.report(ids, {"1.1": ["x"], "9.9": ["x"]}, {"S1": "r", "T9": "r"})
    assert uncovered == ["1.12"]
    assert unknown == ["9.9"]
    assert stale == ["T9"]


def test_real_spec_has_every_guarantee_id():
    path = os.path.join(os.path.dirname(__file__), "..", "..", "spec", "SPEC.md")
    with open(path, encoding="utf-8") as f:
        ids = rc.spec_ids(f.read())
    for g in ["S1", "S2", "S3", "S4", "S5", "M1", "M1b", "M1c", "M2", "M3", "M4",
              "T1", "T2", "T2b", "T3", "T4", "T4b", "T5", "T6", "T7",
              "U1", "U2", "U3", "U4"]:
        assert g in ids
    assert "1.12" in ids and "10.7" in ids
    assert not any(i.startswith("11.") for i in ids)
