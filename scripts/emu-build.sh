#!/usr/bin/env bash
# Build a set's image for the emulator: out/dn144-emu-SET.syx and its .map.json.
# Usage: scripts/emu-build.sh SET   (pv: the release image; the others: scripts/emu-check.sh)
set -uo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
mset=$1 ok=1
# VERBOSE (the Dagger module sets it): the build log as it runs
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
b() { TARGET=dn1 scripts/build-mod.sh "$@"; }
ver=$(python3 -c 'import json; print(json.load(open("mods/dulcarnon/mod.json"))["version"])')
case $mset in                           # pv: the release image (scripts/build-release.sh)
  pv)      scripts/build-release.sh 2>&1 | logto out/emu-build.log || ok=; built=pv-$ver ;;
  punch)   built=pvpunch; b pvpunch 2>&1 | logto out/emu-build.log || ok= ;;
  perform) built=pvperform; b pvperform 2>&1 | logto out/emu-build.log || ok= ;;
  remote)  built=pvremote; b pvremote 2>&1 | logto out/emu-build.log || ok= ;;
  macro)   built=bactmacro; b bactmacro 2>&1 | logto out/emu-build.log || ok= ;;
  shop)    built=shop; scripts/build-shop.sh 2>&1 | logto out/emu-build.log || ok= ;;
  *)       echo "EMU_SET: pv, punch, perform, remote, macro or shop" >&2; exit 2 ;;
esac
[[ -n $ok ]] || { tail out/emu-build.log; exit 1; }
syx=out/dn144-emu-$mset.syx              # the set's image (a build names it after its last mod)
cp out/dn144-$built.syx $syx && cp out/dn144-$built.syx.map.json $syx.map.json
echo "built $syx"
