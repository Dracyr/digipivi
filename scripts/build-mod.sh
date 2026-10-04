#!/usr/bin/env bash
# Build and lint one mod from mods/<name>, then patch a test .syx with core.
# Usage: [TARGET=dt1|dn1|dn143] [CORE=2.0a|2.2] scripts/build-mod.sh <name> [extra .elemod ...]
#   dt1 (default): Digitakt mk1 1.54, core 2.1; dn1: Digitone mk1 1.44; dn143: Digitone mk1 1.43.
#   CORE (Digitone only): 2.0a (default; the elekloader v0.4.0 release, PV's Mac app) or 2.2
#   (core-dn1 from ref/elekloader source: parameter slots, mod pages, project data, Mod Menu).
#   A missing out/core-*.elemod is built from ref/elekloader only when its source is that
#   version (ref/elekloader is at 2.2 now: keep the 2.0a files in out/).
# Writes out/<id>-<ver>[-osX].elemod and out/<dt154|dn144|dn143>[c22]-<name>.syx (c22 = core 2.2),
# and prints their sha256.
set -euo pipefail
cd "$(dirname "$0")/.."
name=$1; shift
root=$PWD el=$PWD/ref/elekloader
case ${TARGET:-dt1} in
  dt1) stock=$PWD/firmware/Digitakt_OS1.54.syx coredir=mods/core corename=core-2.1-os1.54.elemod tag=dt154 ;;
  dn143) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.43.syx coredir=mods/core-dn1 corename=core-${CORE:-2.0a}.elemod tag=dn143 ;;
  dn1) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx coredir=mods/core-dn1 corename=core-${CORE:-2.0a}-os1.44.elemod tag=dn144 ;;
  *) echo "TARGET must be dt1, dn1 or dn143" >&2; exit 2 ;;
esac
case ${CORE:-2.0a} in
  2.0a) ;;
  2.2) [[ $coredir == mods/core-dn1 ]] || { echo "CORE=2.2 is core-dn1 (TARGET=dn1 or dn143)" >&2; exit 2; }; tag=${tag}c22 ;;
  *) echo "CORE must be 2.0a or 2.2" >&2; exit 2 ;;
esac
core=$PWD/out/$corename
mkdir -p out
if [[ ! -f $core ]]; then
  srcver=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$el/$coredir/mod.json")
  [[ $coredir != mods/core-dn1 || $srcver == "${CORE:-2.0a}" ]] || {
    echo "out/$corename is missing and ref/elekloader/$coredir is core $srcver: restore it from the elekloader release" >&2; exit 2; }
  (cd "$el" && python3 -m elekloader.sdk.build $coredir --stock "$stock"); cp "$el/$coredir/out/$corename" out/
fi
work=out/build/$name
rm -rf "$work" && mkdir -p "$work" && cp -rL "mods/$name/." "$work/" && cp src/*.h src/*.c "$work/"  # shared sources: list e.g. "gen.c" in mod.json
(cd "$el" && python3 -m elekloader.sdk.build "$root/$work" --stock "$stock")
mod=$(ls -t "$work"/out/*.elemod | head -1)
cp "$mod" out/
mod=out/$(basename "$mod")
withs=(--with "$core"); for w in "$@"; do withs+=(--with "$w"); done
(cd "$el" && python3 -m elekloader.lint "$root/$mod" --stock "$stock" "${withs[@]/#out/$root/out}")
mods=(--mod "$core" --mod "$root/$mod"); for w in "$@"; do mods+=(--mod "$(realpath "$w")"); done
(cd "$el" && python3 -m elekloader.patch --stock "$stock" "${mods[@]}" --out "$root/out/$tag-$name.syx" --version ${tag:2:3}x)
sha256sum "$mod" "out/$tag-$name.syx"
