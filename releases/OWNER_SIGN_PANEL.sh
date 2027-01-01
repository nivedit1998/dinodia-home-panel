#!/bin/bash
# Signs Home Panel software. Needs the release YubiKey: PIN, then a touch.   bash OWNER_SIGN_PANEL.sh 1.0.1
set -euo pipefail; R="$(cd "$(dirname "$0")" && pwd)"; HUB="$R/../../Hub OS/Dev"; HUB="${PANEL_SIGN_HUB:-$HUB}"
exec node "$HUB/scripts/panel-firmware-sign.js" "$R/$1.json" "$R" "$HUB/panel-firmware/panel.json"
