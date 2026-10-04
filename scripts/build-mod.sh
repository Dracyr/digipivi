#!/usr/bin/env bash
# Build and lint one mod from mods/<name>, then patch a test .syx with core.
# Usage: [TARGET=dt1|dn1] scripts/build-mod.sh <name> [extra .elemod ...]
#   dt1 (default): Digitakt mk1 1.54, core 2.1; dn1: Digitone mk1 1.44, core-dn1 2.0a;
#   dn143: Digitone mk1 1.43 (what digiemu runs; 1.44 never settles there).
# Writes out/<id>-<ver>[-osX].elemod and out/<dt154|dn144>-<name>.syx, and prints their sha256.
set -euo pipefail
cd "$(dirname "$0")/.."
name=$1; shift
root=$PWD el=$PWD/ref/elekloader
case ${TARGET:-dt1} in
  dt1) stock=$PWD/firmware/Digitakt_OS1.54.syx coredir=mods/core corename=core-2.1-os1.54.elemod tag=dt154 ;;
  dn143) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.43.syx coredir=mods/core-dn1 corename=core-2.0a.elemod tag=dn143 ;;
  dn1) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx coredir=mods/core-dn1 corename=core-2.0a-os1.44.elemod tag=dn144 ;;
  *) echo "TARGET must be dt1, dn1 or dn143" >&2; exit 2 ;;
esac
core=$PWD/out/$corename
mkdir -p out
[[ -f $core ]] || { (cd "$el" && python3 -m elekloader.sdk.build $coredir --stock "$stock"); cp "$el/$coredir/out/$corename" out/; }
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
