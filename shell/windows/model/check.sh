#!/bin/sh
# Model-checks the shell's queues (ShellQueues.tla), and that each planted
# bug makes TLC fail on the property it breaks (STYLE.md TEST-5).
# Needs java; TLA_JAR is the path of tla2tools.jar.
set -u
cd "$(dirname "$0")"
run() { sh ../../../spec/run.sh ShellQueues "$1" > "/tmp/shellqueues-$1.log" 2>&1; }
if ! run ShellQueues; then cat /tmp/shellqueues-ShellQueues.log; exit 1; fi
grep -E "distinct states|No error" /tmp/shellqueues-ShellQueues.log
for plant in lifo:Applied wake_first:Woken; do
    cfg=ShellQueues_${plant%%:*}; prop=${plant#*:}
    if run "$cfg"; then echo "plant $cfg was not caught"; exit 1; fi
    if ! grep -q "Invariant $prop is violated" "/tmp/shellqueues-$cfg.log"; then
        echo "plant $cfg failed for another reason:"; tail -20 "/tmp/shellqueues-$cfg.log"; exit 1
    fi
    echo "plant $cfg caught by $prop"
done
