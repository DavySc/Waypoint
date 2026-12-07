"""Parse the text TLC prints for a TLA+ value into plain Python data.

Mapping: numbers -> int, TRUE/FALSE -> bool, "text" -> str, model values
(bare names such as t1) -> str, <<a, b>> -> list, {a, b} -> list (in the
order printed), [f |-> v, ...] -> dict, (k :> v @@ ...) -> dict with the
keys rendered as strings.
"""
from __future__ import annotations

import re

_TOKEN = re.compile(
    r"\s*(<<|>>|\|->|:>|@@|[\[\](){},]|\"(?:[^\"\\]|\\.)*\"|-?\d+|[A-Za-z_][A-Za-z0-9_]*)"
)


class TlaParseError(ValueError):
    pass


def _tokens(text: str) -> list[str]:
    out, pos = [], 0
    text = text.rstrip()
    while pos < len(text):
        m = _TOKEN.match(text, pos)
        if not m:
            raise TlaParseError(f"unexpected text at {pos}: {text[pos:pos + 20]!r}")
        out.append(m.group(1))
        pos = m.end()
    return out


def _key(value) -> str:
    return value if isinstance(value, str) else repr(value)


class _Parser:
    def __init__(self, tokens: list[str]):
        self.t = tokens
        self.i = 0

    def peek(self) -> str | None:
        return self.t[self.i] if self.i < len(self.t) else None

    def take(self, expected: str | None = None) -> str:
        tok = self.peek()
        if tok is None or (expected is not None and tok != expected):
            raise TlaParseError(f"expected {expected!r}, got {tok!r}")
        self.i += 1
        return tok

    def _list(self, close: str) -> list:
        items = []
        if self.peek() == close:
            self.take()
            return items
        while True:
            items.append(self.value())
            if self.take() == close:
                return items

    def value(self):
        tok = self.take()
        if tok == "<<":
            return self._list(">>")
        if tok == "{":
            return self._list("}")
        if tok == "[":
            rec = {}
            while True:
                name = self.take()
                self.take("|->")
                rec[name] = self.value()
                if self.take() == "]":
                    return rec
        if tok == "(":
            fn = {}
            while True:
                k = self.value()
                self.take(":>")
                fn[_key(k)] = self.value()
                if self.take() == ")":
                    return fn
        if tok == "TRUE":
            return True
        if tok == "FALSE":
            return False
        if tok.startswith('"'):
            return bytes(tok[1:-1], "utf-8").decode("unicode_escape")
        if re.fullmatch(r"-?\d+", tok):
            return int(tok)
        return tok  # model value


def parse_value(text: str):
    p = _Parser(_tokens(text))
    v = p.value()
    if p.peek() is not None:
        raise TlaParseError(f"trailing text: {p.peek()!r}")
    return v


def parse_state(text: str) -> dict:
    """Parse a whole TLC state: lines of `/\\ var = value` or `var = value`."""
    state = {}
    body = text.replace("\\n", "\n")
    parts = re.split(r"(?m)^(?:/\\ )?([A-Za-z_][A-Za-z0-9_]*) = ", body)
    # parts: ['', name1, value1, name2, value2, ...]
    for name, val in zip(parts[1::2], parts[2::2]):
        state[name] = parse_value(val.strip())
    return state
