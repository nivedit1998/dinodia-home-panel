#!/bin/sh
# Pair the simulator with the disposable test Hub in ../Hub OS/Dev. Closing the panel window stops and wipes that Hub.
cd "$(dirname "$0")" || exit 1
PATH="$PATH:/opt/homebrew/bin"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build | tail -1 || exit 1
(cd "../Hub OS/Dev" && exec node scripts/home-panel-test-hub.js --disposable-mac) &
hub=$!
trap 'kill $hub 2>/dev/null; wait $hub 2>/dev/null' EXIT
trap 'exit 130' INT TERM
sleep 2
kill -0 $hub 2>/dev/null || { echo "The test Hub did not start. Is another one still open?"; exit 1; }
echo
echo "Open the installer page above, enter the job code, and choose a screenshot of the panel's QR."
echo "Pick Hallway: its light, radiator and boilers can be controlled."
./build/panel_sim --test-hub
