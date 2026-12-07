"""The reference line format against SPEC.md 1.3 and 1.12 step 4.

These cases are also the first golden lines for the core (HARNESS.md
layer 6): each is a line with the verdict the rule book gives it.
"""
# covers: 0.6, 1.3, 1.4

import pytest

from harness.reference.line import (
    Invalid, Number, crc32, equal, parse_line, value_text, write_line)

D = "0123456789abcdef"


def line(j):
    """A line with a correct checksum around the JSON text `j`."""
    if isinstance(j, str):
        j = j.encode("utf-8")
    return b"%08x %s\n" % (crc32(j), j)


def good(w='[["t","f",1]]', l="1", c="0", d='"%s"' % D, extra=""):
    return '{"l":%s,"c":%s,"d":%s,"w":%s%s}' % (l, c, d, w, extra)


def test_crc32_is_ieee():
    assert crc32(b"123456789") == 0xCBF43926
    assert crc32(b"") == 0


def test_a_plain_line_is_valid():
    edit = parse_line(line(good()))
    assert edit.stamp == (1, 0, D)
    assert [(w.item, w.field, w.value) for w in edit.writes] == [("t", "f", 1)]


VALID = [
    good(extra=',"future":{"x":[1,2]}'),             # (d) other members ignored
    ' {"w":[["t","f",1]] ,"d":"%s", "c":0,"l":1}\t' % D,    # order, white space
    good(l="9007199254740991", c="9007199254740991"),       # (e) 2^53 - 1
    good(l="0"),
    good(w='[["t","f",1],["t","g",1],["u","f",1]]'),
    good(w='[["","",null]]'),
    good(w='[["t","f",{"a":{"a":1}}]]'),             # same name at two depths
    good(w='[["t","f","\\ud83d\\ude00"]]'),          # (b2) a surrogate pair
    good(w='[["t","f",1.0]]'),                       # any JSON value
    good(w='[["t","f",-0]]'),
    good(w='[["t","f",1e400]]'),
    good() + "\r",                                   # \r is JSON white space
]

INVALID = [
    good(l="-1"), good(l="1.0"), good(l="1e3"), good(l="-0"), good(l='"1"'),
    good(l="9007199254740992"), good(c="9007199254740992"), good(l="true"),
    good(l="01"),
    good(d='"0123456789abcde"'), good(d='"0123456789abcdef0"'),
    good(d='"0123456789ABCDEF"'), good(d="1"),
    good(w="[]"), good(w="{}"), good(w='[["t","f"]]'), good(w='[["t","f",1,2]]'),
    good(w='[["t",1,1]]'), good(w='[[1,"f",1]]'), good(w='["t","f",1]'),
    good(w='[["t","f",1],["t","f",2]]'),             # (g) same field twice
    good(w='[["t","f",1],["\\u0074","f",2]]'),       # (g) after decoding
    good(w='[["t","f",{"a":1,"a":2}]]'),             # (c)
    good(w='[["t","f",{"a":1,"\\u0061":2}]]'),       # (c) after decoding
    good(extra=',"l":2'),                            # (c) at the top
    good(w='[["t","f",{"x":[{"k":1,"k":1}]}]]'),     # (c) deep inside
    good(w='[["t","f","\\ud83d"]]'),                 # (b2) lone high
    good(w='[["t","f","\\ude00"]]'),                 # (b2) lone low
    good(w='[["t","f","\\ud83dx"]]'),
    good(w='[["t","f","\\ud83d\\u0041"]]'),
    good(w='[["t","f",1,]]'), good(w='[["t","f",1],]'),     # trailing commas
    good(w='[["t","f",NaN]]'), good(w='[["t","f",+1]]'),
    good(w='[["t","f",.5]]'), good(w='[["t","f",1.]]'),
    good(w='[["t","f",0x10]]'), good(w="[['t','f',1]]"),
    good(w='[["t","f","a\tb"]]'),                    # raw control character
    good(w='[["t","f","\\x41"]]'),
    good(w='[["t","f",1]] /* c */'), good() + "x", good() + good(),
    '{"l":1,"c":0,"d":"%s"}' % D,                    # (d) w missing
    '{"l":1,"c":0,"w":[["t","f",1]]}', '{"l":1,"d":"%s","w":[["t","f",1]]}' % D,
    '[1,0,"%s",[["t","f",1]]]' % D, "", "null",
]


@pytest.mark.parametrize("j", VALID)
def test_valid(j):
    parse_line(line(j))


@pytest.mark.parametrize("j", INVALID)
def test_invalid(j):
    with pytest.raises(Invalid):
        parse_line(line(j))


def test_invalid_bytes_and_framing():
    ok = line(good())
    parse_line(ok)
    bad = [
        ok[:-1],                                     # no final newline
        ok + b"\n",                                  # two lines
        ok[:8] + b"  " + ok[9:],                     # the space
        ok[:8].upper() + ok[8:] if ok[:8] != ok[:8].upper() else b"",
        b"00000000" + ok[8:] if ok[:8] != b"00000000" else b"",
        ok[:20] + bytes([ok[20] ^ 1]) + ok[21:],     # one bit flipped
        line(b"\xef\xbb\xbf" + good().encode()),     # byte order mark
        line(good(w='[["t","f","\xff"]]').encode("latin-1")),       # not UTF-8
        line(good(w='[["t","f","X"]]').encode().replace(b"X", b"\xed\xa0\x80")),
        line(good(w='[["t","f","X"]]').encode().replace(b"X", b"\xc0\x80")),
    ]
    for b in bad:
        with pytest.raises(Invalid):
            parse_line(b)


def test_value_bytes_are_kept_as_written():
    edit = parse_line(line(good(w='[["t","a", 1.0 ],["t","b",{"y":1 ,"x":"\\u0041"}]]')))
    assert edit.writes[0].value_bytes == b"1.0"
    assert edit.writes[0].value == Number("1.0")
    assert edit.writes[1].value_bytes == b'{"y":1 ,"x":"\\u0041"}'
    assert edit.writes[1].value == {"y": 1, "x": "A"}


def test_equal_is_0_6():
    assert equal(1, 1) and not equal(1, Number("1.0"))
    assert equal(Number("1.0"), Number("1.0")) and not equal(Number("1.0"), Number("1.00"))
    assert not equal(True, 1) and not equal(0, False) and not equal(None, False)
    assert equal({"a": 1, "b": [None]}, {"b": [None], "a": 1})
    assert not equal({"a": 1}, {"a": 1, "b": 1}) and not equal([1, 2], [2, 1])
    assert equal("A", "A") and not equal("a", "A")


def test_write_line_is_1_12_step_4():
    # covers: 1.12
    got = write_line(5, 0, D, [
        ("t1", "title", 'a"b\\c\n\x1fé\U0001f600'),
        ("t1", "place", {"day": "2026-12-07", "part": 0, "start": None, "at": 5}),
        ("t1", "deleted", True), ("settings", "budget", [0, 1440]),
    ])
    j = ('{"l":5,"c":0,"d":"0123456789abcdef","w":['
         '["t1","title","a\\"b\\\\c\\u000a\\u001fé\U0001f600"],'
         '["t1","place",{"day":"2026-12-07","part":0,"start":null,"at":5}],'
         '["t1","deleted",true],["settings","budget",[0,1440]]]}').encode("utf-8")
    assert got == b"%08x %s\n" % (crc32(j), j)


def test_written_lines_read_back():
    values = [None, True, False, 0, -7, 2 ** 53 - 1, "", "\x00\x7f ", [], {},
              {"b": 1, "a": [1, {"c": None}]}]
    writes = [("t", "f%d" % i, v) for i, v in enumerate(values)]
    edit = parse_line(write_line(3, 4, D, writes))
    assert edit.stamp == (3, 4, D)
    for w, (_, _, v) in zip(edit.writes, writes):
        assert equal(w.value, v)
        assert w.value_bytes == value_text(v).encode("utf-8")
