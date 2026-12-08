#!/usr/bin/env python3
"""Pull rule paragraphs out of spec/SPEC.md, verbatim, for work orders.

    spec_excerpt.py SPEC.md 1.3 1.12#4 "@In this section"

A plain id ("1.3") gives the rule's whole paragraph group, up to the next
rule, heading, table or tagged note. "1.12#4" gives only numbered item 4
of rule 1.12. "@text" gives the unnumbered paragraph that starts with
text.  Work orders paste this output so that a builder never reads the
whole rule book (docs/PLAN.md section 2).
"""
import re
import sys

RULE = re.compile(r"^(\d{1,2}\.\d{1,2}) ")
ITEM = re.compile(r"^(\d+)\. ")


def rule_blocks(lines):
    blocks, cur, cur_id, prev = {}, [], None, ""
    for line in lines:
        m = RULE.match(line) if not prev.strip() else None
        stop = m or line.startswith("#") or line.startswith("| |") or line.startswith("**[") \
            or line.startswith("Known limits")
        if stop and cur_id:
            blocks[cur_id] = "\n".join(cur).rstrip()
            cur_id, cur = None, []
        if m:
            cur_id = m.group(1)
        if cur_id:
            cur.append(line)
        prev = line
    if cur_id:
        blocks[cur_id] = "\n".join(cur).rstrip()
    return blocks


def item(block, n):
    out, on = [], False
    for line in block.splitlines():
        m = ITEM.match(line)
        if m:
            on = m.group(1) == n
        elif line and not line.startswith(" "):
            on = False
        if on:
            out.append(line)
    if not out:
        raise SystemExit(f"no item {n}")
    return "\n".join(out)


def paragraph(lines, start):
    for i, line in enumerate(lines):
        if line.startswith(start):
            out = []
            for l in lines[i:]:
                if not l.strip():
                    break
                out.append(l)
            return "\n".join(out)
    raise SystemExit(f"no paragraph starting {start!r}")


def excerpt(spec_text, ids):
    lines = spec_text.splitlines()
    blocks = rule_blocks(lines)
    parts = []
    for i in ids:
        if i.startswith("@"):
            parts.append(paragraph(lines, i[1:]))
        elif "#" in i:
            r, n = i.split("#")
            parts.append(f"{r} (step {n} only)\n\n" + item(blocks[r], n))
        else:
            parts.append(blocks[i])
    return "\n\n".join(parts)


if __name__ == "__main__":
    print(excerpt(open(sys.argv[1], encoding="utf-8").read(), sys.argv[2:]))
