#!/usr/bin/env bash
# Build a set's image for the emulator: out/dn144-emu-SET.syx and its .map.json.
# Usage: scripts/emu-build.sh SET   (pv: the release image; base, rhythm, pitch, punch, perform, remote: scripts/emu-check.sh)
set -uo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
mset=$1 ok=1
# VERBOSE (the Dagger module sets it): the build log as it runs
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
b() { TARGET=dn1 scripts/build-mod.sh "$@"; }
ver=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["version"])')
case $mset in                           # pv: the release image (scripts/build-release.sh)
  pv)      scripts/build-release.sh 2>&1 | logto out/emu-build.log || ok=; built=pv-$ver ;;
  base)    built=pvbase; b pvbase 2>&1 | logto out/emu-build.log || ok= ;;
  rhythm)  built=pveuclid; { SYX=0 b pvbase && b pveuclid out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  pitch)   built=pvturing; { SYX=0 b pvbase && b pvturing out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  punch)   built=pvpunch; { SYX=0 b pvbase && b pvpunch out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  perform) built=pvperform; { SYX=0 b pvbase && b pvperform out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  remote)  built=pvremote; b pvremote 2>&1 | logto out/emu-build.log || ok= ;;
  macro)   built=bactmacro; b bactmacro 2>&1 | logto out/emu-build.log || ok= ;;
  shop)    built=shop; scripts/build-shop.sh 2>&1 | logto out/emu-build.log || ok= ;;
  *)       echo "EMU_SET: pv, base, rhythm, pitch, punch, perform, remote, macro or shop" >&2; exit 2 ;;
esac
[[ -n $ok ]] || { tail out/emu-build.log; exit 1; }
syx=out/dn144-emu-$mset.syx              # the set's image (a build names it after its last mod)
cp out/dn144-$built.syx $syx && cp out/dn144-$built.syx.map.json $syx.map.json
echo "built $syx"
