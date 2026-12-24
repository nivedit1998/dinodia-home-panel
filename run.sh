#!/bin/sh
# Build and open the simulator. Press H to drop or restore the Hub.
cd "$(dirname "$0")" || exit 1
PATH="$PATH:/opt/homebrew/bin"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build && exec ./build/panel_sim "$@"
