#!/bin/sh
# Opens a separate Chrome window for adding a Home Panel to a real Hub.
#   ./add-to-hub.sh din-home-003.local
# The Hub's own page uses the Hub's own certificate. This reads that certificate over SSH, checks the Hub is serving the same one,
# and trusts only that one, only in this window. Your normal Chrome is not changed.
set -eu
hub=${1:?Which Hub? For example: ./add-to-hub.sh din-home-003.local}
portal=https://dinodia-platform-v2.vercel.app/installer
chrome="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"
pin() { openssl x509 -pubkey -noout | openssl pkey -pubin -outform der | openssl dgst -sha256 -binary | base64; }

known=$(ssh -o BatchMode=yes -o ConnectTimeout=8 "dinodia@$hub" 'd=/var/lib/dinodia-os/lan-tls
  f=$(python3 -c "import json;print(json.load(open(\"$d/identity.json\"))[\"current\"][\"certificateFile\"])")
  cat "$d/$(basename "$f")"' | pin)
served=$(openssl s_client -connect "$hub:8123" </dev/null 2>/dev/null | pin)
[ -n "$known" ] && [ "$known" = "$served" ] || { echo "The Hub's certificate does not match. Nothing was opened."; exit 1; }
echo "The Hub's certificate matches."
[ "${2:-}" = --check ] && exit 0
profile=$(mktemp -d "${TMPDIR:-/tmp}/dinodia-add-panel.XXXXXX")
trap 'rm -rf "${profile:?}"' EXIT
echo "Sign in, open the job, then press Add a Home Panel. Quit that Chrome window when you have finished."
"$chrome" --user-data-dir="$profile" --no-first-run --no-default-browser-check --ignore-certificate-errors-spki-list="$known" "$portal" >/dev/null 2>&1
