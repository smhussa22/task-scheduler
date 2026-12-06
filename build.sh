#!/usr/bin/env bash
# build.sh - configure and build the project, so you don't have to remember the cmake commands.
#
#   ./build.sh                    optimized build (Release) in build/. use this for benchmarks.
#   ./build.sh debug              Debug build (-O0 -g + sanitizers) in build-debug/
#   ./build.sh parse filter       build only the programs you name
#   ./build.sh debug parse        both: debug build of just parse
#   ./build.sh scheduler          build the scheduler (not part of the default build)
#   ./build.sh clean              delete build/ and build-debug/
#
# run the programs from the project root, e.g.:  ./build/parse < data/small.log | ./build/count

set -euo pipefail

# find the project root: the folder containing CMakeLists.txt, searching upward from this script.
# that way it works whether build.sh sits in the root or in src/.
root="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
while [[ ! -f "$root/CMakeLists.txt" ]]; do
    if [[ "$root" == "/" ]]; then
        echo "build.sh: can't find CMakeLists.txt above $(dirname "${BASH_SOURCE[0]}")" >&2
        exit 1
    fi
    root="$(dirname "$root")"
done

if [[ "${1:-}" == "clean" ]]; then
    rm -rf "$root/build" "$root/build-debug"
    echo "cleaned"
    exit 0
fi

build_type="Release"
build_dir="$root/build"
if [[ "${1:-}" == "debug" ]]; then
    build_type="Debug"
    build_dir="$root/build-debug"
    shift
fi

# whatever is left on the command line is a list of programs to build (none = build everything)
targets=()
if [[ $# -gt 0 ]]; then
    targets=(--target "$@")
fi

cmake -S "$root" -B "$build_dir" -DCMAKE_BUILD_TYPE="$build_type"
cmake --build "$build_dir" --parallel ${targets[@]+"${targets[@]}"}

echo
echo "built ($build_type) -> $build_dir"