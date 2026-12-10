#!/bin/sh
# STYLE.md TEST-5 for thread_check.py: one plant per direction must make it
# fail, and the real objects must pass.  Usage: thread_check_plants.sh BUILD_DIR
set -eu
build=$1
here=$(dirname "$0")
cc=${CC_MINGW:-x86_64-w64-mingw32-gcc}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

python3 "$here/thread_check.py" "$build"

plant() {  # $1 stem to replace, $2 C source of the plant
    rm -rf "$tmp/objs" && mkdir -p "$tmp/objs"
    find "$build" -name '*.obj' ! -path '*test_*' ! -path '*waypoint_core.dir*' -exec cp {} "$tmp/objs/" \;
    printf '%s\n' "$2" > "$tmp/plant.c"
    "$cc" -c "$tmp/plant.c" -o "$tmp/objs/$1.c.obj"
    if python3 "$here/thread_check.py" "$tmp/objs" > "$tmp/out"; then
        echo "plant in $1 was not caught"; exit 1
    fi
    grep -q "$3" "$tmp/out" || { echo "plant in $1: wrong reason"; cat "$tmp/out"; exit 1; }
    echo "plant in $1 caught: $(head -1 "$tmp/out")"
}

# The UI calls the core directly, and calls the core thread's apply.
plant main 'int wp_tick(void); int main_plant(void) { return wp_tick(); }' 'calls the core: wp_tick'
plant ui 'int wpw_core_apply(void); int ui_plant(void) { return wpw_core_apply(); }' 'calls core-thread wpw_core_apply'
# update.c may use the core's JSON parser, and nothing else of the core;
# no other UI file may use it.
plant update 'int wp_tick(void); int update_plant(void) { return wp_tick(); }' 'calls the core: wp_tick'
plant updater 'int wp_json_parse(void); int updater_plant(void) { return wp_json_parse(); }' 'calls the core: wp_json_parse'
# The core thread calls the layout.
plant core_thread 'void wpw_layout_build(void); void wpw_core_thread_start(void) { wpw_layout_build(); } void wpw_core_thread_join(void) {}' 'calls UI wpw_layout_build'
echo "thread_check plants: ok"
