#!/usr/bin/env bash
# Build and lint one mod from mods/<name>, then patch a test .syx with core.
# Usage: [TARGET=dt1|dn1|dn143] [CORE=2.0a|2.2] scripts/build-mod.sh <name> [extra .elemod ...]
#   dt1 (default): Digitakt mk1 1.54, core 2.1; dn1: Digitone mk1 1.44; dn143: Digitone mk1 1.43.
#   CORE (Digitone only): 2.2 (default: core-dn1 from ref/elekloader source, with parameter
#   slots, mod pages, project data and the Mod Menu) or 2.0a (the core elekloader v0.4.0
#   bundles; the default for a mod named *-c20, the leuclid fallback).
#   A missing out/core-*.elemod is built from ref/elekloader only when its source is that
#   version (ref/elekloader is at 2.2 now: keep the 2.0a files in out/).
# Writes out/<id>-<ver>[-osX].elemod and out/<dt154|dn144|dn143>[c20]-<name>.syx (c20 = core 2.0a),
# and prints their sha256.
set -euo pipefail
cd "$(dirname "$0")/.."
name=$1; shift
[[ -n ${CORE:-} ]] || { [[ $name == *-c20 ]] && CORE=2.0a || CORE=2.2; }
root=$PWD el=$PWD/ref/elekloader
case ${TARGET:-dt1} in
  dt1) stock=$PWD/firmware/Digitakt_OS1.54.syx coredir=mods/core corename=core-2.1-os1.54.elemod tag=dt154 ;;
  dn143) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.43.syx coredir=mods/core-dn1 corename=core-$CORE.elemod tag=dn143 ;;
  dn1) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx coredir=mods/core-dn1 corename=core-$CORE-os1.44.elemod tag=dn144 ;;
  *) echo "TARGET must be dt1, dn1 or dn143" >&2; exit 2 ;;
esac
case $CORE in
  2.2) ;;
  2.0a) [[ $coredir == mods/core-dn1 ]] || { echo "CORE=2.0a is core-dn1 (TARGET=dn1 or dn143)" >&2; exit 2; }; tag=${tag}c20 ;;
  *) echo "CORE must be 2.0a or 2.2" >&2; exit 2 ;;
esac
core=$PWD/out/$corename
mkdir -p out
if [[ ! -f $core ]]; then
  srcver=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$el/$coredir/mod.json")
  [[ $coredir != mods/core-dn1 || $srcver == "$CORE" ]] || {
    echo "out/$corename is missing and ref/elekloader/$coredir is core $srcver: restore it from the elekloader release" >&2; exit 2; }
  (cd "$el" && python3 -m elekloader.sdk.build $coredir --stock "$stock"); cp "$el/$coredir/out/$corename" out/
fi
work=out/build/$name
rm -rf "$work" && mkdir -p "$work" && cp -rL "mods/$name/." "$work/" && cp src/*.h src/*.c "$work/"  # shared sources: list e.g. "gen.c" in mod.json
(cd "$el" && python3 -m elekloader.sdk.build "$root/$work" --stock "$stock")
# mvz.w/mvs.w with an address-register source: legal ColdFire, but Unicorn's JIT (digiemu)
# dies on it with SIGILL (docs/findings/seqpage09.md, "Emulator crash"); refuse it
od=${ELEKLOADER_CROSS:-m68k-linux-gnu-}objdump
if command -v "$od" >/dev/null; then
  bad=$(for o in "$work"/out/*.work/*.o; do "$od" -d "$o" | grep -E "mv[sz][bw][[:space:]]+%a[0-7]," | sed "s|^|$(basename "$o"):|" || true; done)
  [ -z "$bad" ] || { echo "mvz/mvs from an address register (crashes digiemu):" >&2; echo "$bad" >&2; exit 3; }
else
  echo "warning: $od not found, mvz/mvs check skipped" >&2
fi
mod=$(ls -t "$work"/out/*.elemod | head -1)
cp "$mod" out/
mod=out/$(basename "$mod")
withs=(--with "$core"); for w in "$@"; do withs+=(--with "$w"); done
(cd "$el" && python3 -m elekloader.lint "$root/$mod" --stock "$stock" "${withs[@]/#out/$root/out}")
mods=(--mod "$core" --mod "$root/$mod"); for w in "$@"; do mods+=(--mod "$(realpath "$w")"); done
(cd "$el" && python3 -m elekloader.patch --stock "$stock" "${mods[@]}" --out "$root/out/$tag-$name.syx" --version ${tag:2:1}.${tag:3:2})
sha256sum "$mod" "out/$tag-$name.syx"
