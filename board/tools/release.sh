#!/bin/bash
# Keeps the built panel software for release and prints the owner's signing command
set -euo pipefail; cd "$(dirname "$0")/../.."
[ -z "$(git status --porcelain)" ] || { echo "Commit first."; exit 1; }
b=board/build/panel/dinodia_home_panel.bin; v="$(cat board/version.txt)"; sha="$(shasum -a 256 $b | cut -d' ' -f1)"
[ "$(dd if=$b bs=1 skip=48 count=32 2>/dev/null | tr -d '\0')" = "$v" ] || { echo "The build is not version $v. Run ./build.sh"; exit 1; }
c=board/build/panel/sdkconfig; grep -q "^CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y" $c && ! grep -q "^CONFIG_PANEL_BENCH=y\|^CONFIG_PANEL_SAMPLE=y" $c && grep -q "$(openssl base64 -d <<< "$(sed -n 2p ~/DinodiaReleaseKeys/DINODIA-RELEASE-1.public.pem)" | tail -c 32 | xxd -p -c 32)" $c || { echo "Wrong settings for a real panel"; exit 1; }
mkdir -p releases; cp $b "releases/$sha.bin"
printf '{"board":"waveshare-p4-7b","version":"%s","size":%s,"sha256":"%s","commit":"%s"}\n' "$v" "$(stat -f %z $b)" "$sha" "$(git rev-parse HEAD)" > "releases/$v.json"
cat "releases/$v.json"; echo "bash \"$PWD/releases/OWNER_SIGN_PANEL.sh\" $v"
