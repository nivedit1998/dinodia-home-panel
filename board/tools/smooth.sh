#!/bin/bash
# ./tools/smooth.sh PORT   times each movement on a sample build. Aim: drawing worst under 33 ms.
cd "$(dirname "$0")/.."; . ./env.sh
go() { a+=("$1" "wait 1100" stats); names+=("$2"); }
names=(start); a=("wait 3500" stats)
go "tap 150 420" "open a room"; go "tap 985 97" "close it"; go "tap 980 40" "open settings"; go "tap 980 40" "close settings"
go "tap 590 560" "change floor"; go "tap 430 560" "and back"; go "tap 230 219" "switch a bulb"; go "tap 150 420" "open again"; go "tap 805 165" "a light's own page"; go "drag 838 400 838 250" "drag its brightness"
i=0; python tools/bench.py "$1" "${a[@]}" | while read -r l; do echo "${names[$i]}: $l" | sed 's/STATS //; s/, free internal.*//'; i=$((i+1)); done
