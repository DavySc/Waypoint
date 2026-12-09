#!/usr/bin/env python3
"""Write the seed corpus of the fuzz targets from the C checks' vectors (docs/PLAN.md H18).

    python -I harness/fuzz/seed.py VECTORS_DIR

VECTORS_DIR is what harness/vectors/gen.py writes (ctest writes it to build/<x>/vectors).  Takes
an even sample of line.tsv (valid and invalid lines of 1.3) and of the "allowed" rows of
values.tsv (section 2), and writes each input to harness/fuzz/corpus/<target>/<sha1>, the name
libFuzzer gives the inputs it adds.  Files already there are kept: the corpus only grows (a
fuzz run adds the inputs that reach new code; CI and TheAlien commit them).
"""
from __future__ import annotations

import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
KINDS = {"o": 0, "t": 1, "s": 2, "g": 3, "r": 4, "settings": 5}
SAMPLE = 150


def rows(path: str) -> list[list[str]]:
    with open(path, encoding="utf-8") as f:
        return [ln.rstrip("\n").split("\t") for ln in f if ln.strip() and not ln.startswith("#")]


def sample(items: list[bytes]) -> list[bytes]:
    unique = sorted(set(items), key=lambda b: (len(b), b))
    step = max(1, len(unique) // SAMPLE)
    return unique[::step][:SAMPLE] + [b for b in unique if len(b) > 1000][:10]


def kind_byte(item: bytes) -> int:
    # The kind the core gives the id (id.c): a guess is enough for a seed, the fuzzer mutates it.
    if item == b"settings":
        return KINDS["settings"]
    return KINDS.get(item[:1].decode("latin-1"), 0)


def write(target: str, inputs: list[bytes]) -> int:
    out = os.path.join(HERE, "corpus", target)
    os.makedirs(out, exist_ok=True)
    for data in inputs:
        with open(os.path.join(out, hashlib.sha1(data).hexdigest()), "wb") as f:
            f.write(data)
    return len(inputs)


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    vectors = sys.argv[1]
    lines = [bytes.fromhex(r[1]) for r in rows(os.path.join(vectors, "line.tsv"))
             if r[0] == "line" and r[1] != "-"]
    values = []
    for r in rows(os.path.join(vectors, "values.tsv")):
        if r[0] != "allowed":
            continue
        item, field, json = (bytes.fromhex(x) for x in r[1:4])
        values.append(bytes([kind_byte(item), min(len(field), 255)]) + field[:255] + json)
    print("line", write("line", sample(lines)), "values", write("values", sample(values)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
