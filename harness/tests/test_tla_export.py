"""Tests of the TLA+ value parser and the state-graph reader."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tlc"))
from export import parse_dot  # noqa: E402
from tla_value import parse_state, parse_value  # noqa: E402


def test_scalars():
    assert parse_value("12") == 12
    assert parse_value("-3") == -3
    assert parse_value("TRUE") is True
    assert parse_value('"stop"') == "stop"
    assert parse_value("t1") == "t1"


def test_collections():
    assert parse_value("<<1, 2>>") == [1, 2]
    assert parse_value("<<>>") == []
    assert parse_value("{}") == []
    assert parse_value("{<<1, 2>>, <<2, 1>>}") == [[1, 2], [2, 1]]
    assert parse_value("[day |-> 3, done |-> FALSE]") == {"day": 3, "done": False}
    assert parse_value("(t1 :> [min |-> 0] @@ t2 :> [min |-> 2])") == {
        "t1": {"min": 0}, "t2": {"min": 2}}
    assert parse_value("(1 :> <<>> @@ 2 :> <<[on |-> TRUE]>>)") == {
        "1": [], "2": [{"on": True}]}


def test_state_with_several_variables():
    text = "/\\ now = 0\n/\\ run = (1 :> [none |-> TRUE])\n/\\ segs = {}"
    assert parse_state(text) == {"now": 0, "run": {"1": {"none": True}}, "segs": []}


def test_single_variable_state_as_tlc_prints_it():
    assert parse_state("task = ( t1 :> [day |-> 3] @@\\n  t2 :> [day |-> 0] )") == {
        "task": {"t1": {"day": 3}, "t2": {"day": 0}}}


def test_parse_dot():
    dot = '''strict digraph DiskGraph {
1 [label="x = 0",style = filled]
1 -> 2 [label="Inc(1)",color="black",fontcolor="black"];
2 [label="x = 1",tooltip="x = 1"];
2 -> 2 [label="Stay",color="black",fontcolor="black"];
}'''
    g = parse_dot(dot)
    assert g["states"] == {"1": {"x": 0}, "2": {"x": 1}}
    assert g["initial"] == ["1"]
    assert g["edges"] == [["1", "Inc(1)", "2"], ["2", "Stay", "2"]]
