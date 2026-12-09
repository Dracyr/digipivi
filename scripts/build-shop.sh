#!/usr/bin/env bash
# The shop release: dulcarnon (the release's own file) and bactmacro on elekloader's own
# core-dn1 5.4 and seq-events: out/shop/ to publish, and out/dn144-shop.syx to test and flash.
set -euo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin" TARGET=dn1 CORE=5.4
ver=$(python3 -c 'import json; print(json.load(open("mods/dulcarnon/mod.json"))["version"])')
SYX=0 scripts/build-mod.sh dulcarnon
scripts/build-mod.sh bactmacro out/dulcarnon-$ver.elemod
cp out/dn144-bactmacro.syx out/dn144-shop.syx
cp out/dn144-bactmacro.syx.map.json out/dn144-shop.syx.map.json
rm -rf out/shop && mkdir -p out/shop
cp out/dulcarnon-$ver.elemod out/bactmacro-0.1.elemod out/shop/
cp mods/dulcarnon/thumb.png out/shop/thumb-dulcarnon.png     # the shop card's picture
cp mods/bactmacro/thumb.png out/shop/thumb-bactmacro.png
(cd out/shop && sha256sum *.elemod *.png)
