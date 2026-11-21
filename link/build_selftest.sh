#!/bin/bash
# Builds frame_dump (reads a stream and prints its frames) and builds and runs the frame code's native test under the project's strict flags. Usage: build_selftest.sh [out_dir]
set -euo pipefail
HERE=$(dirname "$(realpath "$0")"); OUT=$(realpath -m "${1:-$HERE/../../build_link}"); mkdir -p "$OUT"
STRICT="-std=c++17 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wdouble-promotion -Wold-style-cast -Werror"
cd "$HERE"
g++ $STRICT -o "$OUT/frame_selftest" frame_selftest.cpp frame.cpp golden.cpp
g++ $STRICT -o "$OUT/frame_dump" frame_dump.cpp frame.cpp
"$OUT/frame_selftest"
