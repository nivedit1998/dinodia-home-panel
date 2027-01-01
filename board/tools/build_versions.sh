#!/bin/bash
# Throwaway versions for tools/try_update.py, signed by a throwaway key: 0.9.0 good, 0.9.1 good, 0.9.2 crashes, 0.9.3 never reaches the Hub
cd "$(dirname "$0")/.."; T=../toolkit/update-test
for v in "0 0" "1 0" "2 1" "3 2"; do set -- $v
  printf 'CONFIG_PANEL_BENCH=y\nCONFIG_PANEL_BREAK=%s\nCONFIG_PANEL_TRIAL_SECONDS=60\nCONFIG_PANEL_RELEASE_KEY="%s"\n' "$2" "$(cat $T/pub.txt)" > sdkconfig.update
  rm -f build/update/sdkconfig; PANEL_VERSION=0.9.$1 ./build.sh update > $T/build-$1.log 2>&1 || { echo "0.9.$1 did not build"; grep -m5 "error:" $T/build-$1.log; exit 1; }
  cp build/update/dinodia_home_panel.bin $T/0.9.$1.bin; echo "built 0.9.$1"
done
