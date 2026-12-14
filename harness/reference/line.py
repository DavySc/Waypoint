"""Reference for the log line format: SPEC.md 0.6, 1.3, 1.4 and 1.12 step 4.

Written to be read next to the rule book, not to be fast.  Values are plain
Python data: None, bool, int (an integer of 0.6), Number (any other JSON
number, kept as its text), str, list, dict.
"""

import re
import zlib

LIMIT = 2 ** 53

_HEX8 = re.compile(rb"[0-9a-f]{8}")
HEX16 = re.compile(r"[0-9a-f]{16}")
_NUMBER = re.compile(rb"-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?")
_INTEGER = re.compile(r"0|-?[1-9][0-9]*")
_WHITE = b" \t\n\r"


class Number:
    """A JSON number that is not an integer by 0.6, such as 1.0 or -0."""

    def __init__(self, text):
        self.text = text

    def __eq__(self, other):
        return isinstance(other, Number) and other.text == self.text

    def __hash__(self):
        return hash(self.text)

    def __repr__(self):
        return "Number(%r)" % self.text


class Invalid(Exception):
    """The line is not valid by 1.3."""


class Write:
    def __init__(self, item, field, value, value_bytes):
        self.item = item
        self.field = field
        self.value = value
        self.value_bytes = value_bytes      # as it appeared in the line (1.5)


class Edit:
    def __init__(self, l, c, d, writes):
        self.l = l
        self.c = c
        self.d = d
        self.writes = writes

    @property
    def stamp(self):
        return (self.l, self.c, self.d)


def crc32(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def equal(a, b):
    """Equality of two JSON values by 0.6."""
    if isinstance(a, bool) or isinstance(b, bool):
        return isinstance(a, bool) and isinstance(b, bool) and a == b
    if type(a) is not type(b):
        return False
    if isinstance(a, list):
        return len(a) == len(b) and all(equal(x, y) for x, y in zip(a, b))
    if isinstance(a, dict):
        return a.keys() == b.keys() and all(equal(a[k], b[k]) for k in a)
    return a == b


class _Json:
    """A strict RFC 8259 parser over bytes that are already valid UTF-8."""

    def __init__(self, data):
        self.data = data
        self.i = 0

    def fail(self, why):
        raise Invalid("%s at byte %d" % (why, self.i))

    def white(self):
        while self.i < len(self.data) and self.data[self.i] in _WHITE:
            self.i += 1

    def peek(self):
        return self.data[self.i:self.i + 1]

    def expect(self, byte):
        if self.peek() != byte:
            self.fail("expected %r" % byte)
        self.i += 1

    def text(self):
        self.white()
        value, _ = self.value()
        self.white()
        if self.i != len(self.data):
            self.fail("text after the JSON value")
        return value

    def value(self):
        """Returns (value, the bytes of the value as written)."""
        start = self.i
        c = self.peek()
        if c == b"{":
            value = self.object()
        elif c == b"[":
            value = self.array()
        elif c == b'"':
            value = self.string()
        elif self.data.startswith(b"true", self.i):
            self.i += 4
            value = True
        elif self.data.startswith(b"false", self.i):
            self.i += 5
            value = False
        elif self.data.startswith(b"null", self.i):
            self.i += 4
            value = None
        else:
            value = self.number()
        return value, self.data[start:self.i]

    def number(self):
        m = _NUMBER.match(self.data, self.i)
        if not m:
            self.fail("not a JSON value")
        self.i = m.end()
        text = m.group().decode("ascii")
        return int(text) if _INTEGER.fullmatch(text) else Number(text)

    def string(self):
        self.expect(b'"')
        out = []
        while True:
            if self.i >= len(self.data):
                self.fail("string not closed")
            c = self.data[self.i]
            if c == 0x22:
                self.i += 1
                return "".join(out)
            if c < 0x20:
                self.fail("control character in a string")
            if c != 0x5C:
                end = self.i + 1
                while end < len(self.data) and self.data[end] & 0xC0 == 0x80:
                    end += 1
                out.append(self.data[self.i:end].decode("utf-8"))
                self.i = end
                continue
            self.i += 1
            e = self.peek()
            self.i += 1
            simple = {b'"': '"', b"\\": "\\", b"/": "/", b"b": "\b",
                      b"f": "\f", b"n": "\n", b"r": "\r", b"t": "\t"}
            if e in simple:
                out.append(simple[e])
            elif e == b"u":
                out.append(self.escape())
            else:
                self.fail("unknown escape")

    def hex4(self):
        digits = self.data[self.i:self.i + 4]
        if not re.fullmatch(rb"[0-9a-fA-F]{4}", digits):
            self.fail("bad \\u escape")
        self.i += 4
        return int(digits, 16)

    def escape(self):
        """The code point of a \\u escape; 1.3 (b2) for surrogates."""
        cp = self.hex4()
        if 0xDC00 <= cp <= 0xDFFF:
            self.fail("low surrogate without a high one")
        if 0xD800 <= cp <= 0xDBFF:
            if self.data[self.i:self.i + 2] != b"\\u":
                self.fail("high surrogate without a low one")
            self.i += 2
            low = self.hex4()
            if not 0xDC00 <= low <= 0xDFFF:
                self.fail("high surrogate without a low one")
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00)
        return chr(cp)

    def array(self):
        self.expect(b"[")
        out = []
        self.white()
        if self.peek() == b"]":
            self.i += 1
            return out
        while True:
            self.white()
            out.append(self.value()[0])
            self.white()
            if self.peek() == b"]":
                self.i += 1
                return out
            self.expect(b",")

    def object(self):
        self.expect(b"{")
        out = {}
        self.white()
        if self.peek() == b"}":
            self.i += 1
            return out
        while True:
            self.white()
            name = self.string()
            if name in out:
                self.fail("member name twice")              # 1.3 (c)
            self.white()
            self.expect(b":")
            self.white()
            out[name] = self.value()[0]
            self.white()
            if self.peek() == b"}":
                self.i += 1
                return out
            self.expect(b",")


def _writes_with_bytes(j):
    """Parse J again, keeping the bytes of each write's value.

    Only called on a J that already passed every test, so the path to the
    values is known to exist.
    """
    p = _Json(j)
    p.white()
    p.expect(b"{")
    while True:
        p.white()
        name = p.string()
        p.white()
        p.expect(b":")
        p.white()
        if name != "w":
            p.value()
            p.white()
            p.i += 1                    # the "," (a "}" cannot come before w)
            continue
        p.expect(b"[")
        out = []
        while True:
            p.white()
            p.expect(b"[")
            p.white()
            item = p.string()
            p.white()
            p.expect(b",")
            p.white()
            field = p.string()
            p.white()
            p.expect(b",")
            p.white()
            value, raw = p.value()
            p.white()
            p.expect(b"]")
            out.append(Write(item, field, value, raw))
            p.white()
            if p.peek() == b"]":
                return out
            p.expect(b",")


LINE_MAX = 65536                                            # 1.3 (h)


def parse_line(line):
    """The Edit of a valid line (1.3, 1.4).  Raises Invalid otherwise.

    `line` is the bytes of one line including its final newline.
    """
    if not line.endswith(b"\n") or b"\n" in line[:-1]:
        raise Invalid("not one line")
    if len(line) > LINE_MAX:
        raise Invalid("longer than 65,536 bytes")          # (h)
    body = line[:-1]
    if not _HEX8.fullmatch(body[:8]) or body[8:9] != b" ":
        raise Invalid("no checksum")
    j = body[9:]
    if int(body[:8], 16) != crc32(j):
        raise Invalid("checksum differs")                   # (a)
    try:
        j.decode("utf-8")
    except UnicodeDecodeError:
        raise Invalid("not UTF-8") from None                # (b)
    if j.startswith(b"\xef\xbb\xbf"):
        raise Invalid("byte order mark")                    # (b)
    top = _Json(j).text()                                   # (b) (b2) (c)
    if not isinstance(top, dict) or not all(k in top for k in "lcdw"):
        raise Invalid("l, c, d, w missing")                 # (d)
    for name in "lc":
        v = top[name]
        if isinstance(v, bool) or not isinstance(v, int) or not 0 <= v < LIMIT:
            raise Invalid(name + " is not an integer in range")     # (e)
    if not isinstance(top["d"], str) or not HEX16.fullmatch(top["d"]):
        raise Invalid("d is not 16 hex digits")             # (f)
    w = top["w"]
    if not isinstance(w, list) or not w:
        raise Invalid("w is not a non-empty array")         # (g)
    seen = set()
    for entry in w:
        if (not isinstance(entry, list) or len(entry) != 3
                or not isinstance(entry[0], str) or not isinstance(entry[1], str)):
            raise Invalid("a write is not [item, field, value]")
        if (entry[0], entry[1]) in seen:
            raise Invalid("two writes to one field")
        seen.add((entry[0], entry[1]))
    return Edit(top["l"], top["c"], top["d"], _writes_with_bytes(j))


def _string(s):
    out = ['"']
    for ch in s:
        if ch == '"':
            out.append('\\"')
        elif ch == "\\":
            out.append("\\\\")
        elif ord(ch) < 0x20:
            out.append("\\u%04x" % ord(ch))
        else:
            out.append(ch)
    out.append('"')
    return "".join(out)


# The object values of section 2, their members in the order it lists them
# (2.1 `place`, 2.3 `seg`, 2.4 `run`).
OBJECT_ORDERS = (("day", "part", "start", "at"), ("task", "by", "start", "end"),
                 ("task", "by", "start", "end", "typed"), ("task", "start"))


def value_text(value):
    """A value as 1.12 step 4 writes it: an object value of section 2 with
    its members in the order section 2 lists them, whatever order it was
    read in (a write of Undo is a value read from a line)."""
    if value is None:
        return "null"
    if value is True:
        return "true"
    if value is False:
        return "false"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, Number):
        return value.text
    if isinstance(value, str):
        return _string(value)
    if isinstance(value, list):
        return "[" + ",".join(value_text(v) for v in value) + "]"
    keys = list(value)
    for order in OBJECT_ORDERS:
        if set(order) == set(keys):
            keys = list(order)
    return "{" + ",".join(_string(k) + ":" + value_text(value[k]) for k in keys) + "}"


def write_line(l, c, d, writes):
    """The line of an edit (1.12 step 4).  `writes` is [(item, field, value)]."""
    w = ",".join("[%s,%s,%s]" % (_string(i), _string(f), value_text(v))
                 for i, f, v in writes)
    j = ('{"l":%d,"c":%d,"d":%s,"w":[%s]}' % (l, c, _string(d), w)).encode("utf-8")
    return b"%08x %s\n" % (crc32(j), j)
