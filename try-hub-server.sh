#!/bin/sh
# Pair the simulator with the real Hub server from ../Hub OS/Dev, running on this Mac with a made-up home.
# The panel finds it by itself and remembers it. Stopping wipes both.
cd "$(dirname "$0")" || exit 1
PATH="$PATH:/opt/homebrew/bin"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build build | tail -1 || exit 1
temp=$(mktemp -d) || exit 1
(cd "../Hub OS/Dev" && exec node scripts/home-panel-lan-pilot.js --disposable-mac) >"$temp/hub" 2>&1 &
hub=$!
name=
trap 'kill $hub $name 2>/dev/null; wait $hub 2>/dev/null; rm -rf "${temp:?}"' EXIT
trap 'exit 130' INT TERM
i=0
until grep -q "job code" "$temp/hub"; do
  i=$((i + 1))
  kill -0 $hub 2>/dev/null && [ $i -lt 40 ] || { cat "$temp/hub"; echo "The Hub did not start. Is another one still open?"; exit 1; }
  sleep 0.5
done
host=$(sed -n 's|^Add panel: https://\([^:]*\):.*|\1|p' "$temp/hub")
dns-sd -lo -P "Panel test page" _dinodia-panel-test._tcp local 8449 "$host" 127.0.0.1 >/dev/null 2>&1 &   # so the browser finds the page, on this Mac only
name=$!
cat "$temp/hub"
echo
echo "1. In the panel, press Set up and take a screenshot of its QR."
echo "2. Open the Add panel page above, enter the job code, choose the screenshot and pick Hallway."
echo "3. Close the panel, then open it again here: it should connect without pairing."
while :; do
  ./build/panel_sim --here --saved "$temp/paired"
  printf 'Return opens the panel again; q and Return stops: '
  read -r answer && [ "$answer" != q ] || break
done
