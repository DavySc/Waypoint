#!/bin/sh
# usage: ./run.sh Module Config     e.g. ./run.sh WaypointTimer WaypointTimer_noskew
# a failing run leaves no trace files in this folder
# needs java and tla2tools.jar (set TLA_JAR to its path)
JAR=${TLA_JAR:-tla2tools.jar}
META="${TMPDIR:-/tmp}/waypoint-tlc-$$"
trap 'rm -rf "$META"' EXIT
java -XX:+UseParallelGC -cp "$JAR" tlc2.TLC -workers auto -deadlock -noGenerateSpecTE -metadir "$META" -config "${2:-$1}.cfg" "$1"
