#!/usr/bin/env python3
"""Export every behaviour of a TLA+ model as a state graph in JSON.

    export.py SPEC_DIR MODULE CONFIG OUT.json

CONFIG is the name of a .cfg file in SPEC_DIR, or a path to one elsewhere.

Runs TLC on MODULE with CONFIG.cfg, has it dump the full state graph, and
writes:

    {"module", "config",
     "states": {id: {var: value}},      values as tla_value.parse_value gives
     "initial": [id, ...],
     "edges": [[from_id, "Action(args)", to_id], ...]}

Needs java and tla2tools.jar (path in the TLA_JAR environment variable).
Only meant for the small configs; the dump of a multi-million-state config
is too large to be useful as test input.
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from tla_value import parse_state  # noqa: E402

_NODE = re.compile(r'^(-?\d+) \[label="((?:[^"\\]|\\.)*)"(,style = filled)?')
_EDGE = re.compile(r'^(-?\d+) -> (-?\d+) \[label="((?:[^"\\]|\\.)*)"')


def parse_dot(dot_text: str) -> dict:
    states, initial, edges = {}, [], []
    for line in dot_text.splitlines():
        m = _EDGE.match(line)
        if m:
            edges.append([m.group(1), m.group(3), m.group(2)])
            continue
        m = _NODE.match(line)
        if m and m.group(1) not in states:
            label = m.group(2).replace('\\"', '"').replace("\\\\", "\\")
            states[m.group(1)] = parse_state(label)
            if m.group(3):
                initial.append(m.group(1))
    return {"states": states, "initial": initial, "edges": edges}


def run_tlc(spec_dir: str, module: str, config: str, workdir: str) -> str:
    jar = os.path.abspath(os.environ.get("TLA_JAR", "tla2tools.jar"))
    for name in os.listdir(spec_dir):
        if name.endswith((".tla", ".cfg")):
            shutil.copy(os.path.join(spec_dir, name), workdir)
    if os.path.dirname(config):
        shutil.copy(config + ".cfg", workdir)
        config = os.path.basename(config)
    dot = os.path.join(workdir, "graph.dot")
    cmd = ["java", "-XX:+UseParallelGC", "-cp", jar, "tlc2.TLC", "-deadlock",
           "-metadir", os.path.join(workdir, "states"),
           "-dump", "dot,actionlabels", dot, "-config", config + ".cfg", module]
    done = subprocess.run(cmd, cwd=workdir, capture_output=True, text=True)
    if "Model checking completed. No error has been found." not in done.stdout:
        sys.stderr.write(done.stdout[-3000:])
        raise SystemExit(f"TLC did not pass {module} with {config}.cfg")
    with open(dot, encoding="utf-8") as f:
        return f.read()


def export(spec_dir: str, module: str, config: str) -> dict:
    config = config.removesuffix(".cfg")
    with tempfile.TemporaryDirectory() as workdir:
        graph = parse_dot(run_tlc(spec_dir, module, config, workdir))
    return {"module": module, "config": os.path.basename(config), **graph}


def main(argv: list[str]) -> int:
    if len(argv) != 5:
        sys.stderr.write(__doc__)
        return 2
    spec_dir, module, config, out = argv[1:]
    graph = export(spec_dir, module, config)
    with open(out, "w", encoding="utf-8") as f:
        json.dump(graph, f, separators=(",", ":"))
    print(f"{module}/{config}: {len(graph['states'])} states, "
          f"{len(graph['edges'])} steps, {len(graph['initial'])} initial")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
