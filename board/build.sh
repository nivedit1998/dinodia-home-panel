#!/bin/bash
# ./build.sh [sample] [flash PORT]   builds the panel for the board; "sample" shows the sample home and accepts test taps
cd "$(dirname "$0")"; . ./env.sh
D="sdkconfig.defaults" B=build/panel
if [ "$1" = sample ]; then D="$D;sdkconfig.sample" B=build/sample; shift; fi
[ "$1" = test ] && { D="$D;sdkconfig.test"; B=build/test; shift; }
[ "$1" = update ] && { D="$D;sdkconfig.update"; B=build/update; shift; }
[ "$1" = flash ] && set -- -p "$2" -b 921600 build flash || set -- build
exec idf.py -B "$B" -D SDKCONFIG="$B/sdkconfig" -D SDKCONFIG_DEFAULTS="$D" "$@"
