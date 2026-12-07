#!/bin/sh
# usage: ./run.sh Module Config     e.g. ./run.sh WaypointTimer WaypointTimer_noskew
# needs java and tla2tools.jar (set TLA_JAR to its path)
JAR=${TLA_JAR:-tla2tools.jar}
exec java -XX:+UseParallelGC -cp "$JAR" tlc2.TLC -workers auto -deadlock -config "${2:-$1}.cfg" "$1"
