#!/usr/bin/env bash
# Build and lint one mod from mods/<name> for Digitakt mk1 1.54, then patch a test .syx
# with core. Usage: scripts/build-mod.sh <name> [extra --with .elemod ...]
# Writes out/<id>-<ver>-os1.54.elemod and out/dt154-<name>.syx, and prints their sha256.
set -euo pipefail
cd "$(dirname "$0")/.."
name=$1; shift
root=$PWD stock=$PWD/firmware/Digitakt_OS1.54.syx el=$PWD/ref/elekloader core=$PWD/out/core-2.1-os1.54.elemod
mkdir -p out
[[ -f $core ]] || { (cd "$el" && python3 -m elekloader.sdk.build mods/core --stock "$stock"); cp "$el/mods/core/out/core-2.1-os1.54.elemod" out/; }
work=out/build/$name
rm -rf "$work" && mkdir -p "$work" && cp -r "mods/$name/." "$work/" && cp src/*.h "$work/"
(cd "$el" && python3 -m elekloader.sdk.build "$root/$work" --stock "$stock")
mod=$(ls "$work"/out/*.elemod)
cp "$mod" out/
mod=out/$(basename "$mod")
withs=(--with "$core"); for w in "$@"; do withs+=(--with "$w"); done
(cd "$el" && python3 -m elekloader.lint "$root/$mod" --stock "$stock" "${withs[@]/#out/$root/out}")
mods=(--mod "$core" --mod "$root/$mod"); for w in "$@"; do mods+=(--mod "$(realpath "$w")"); done
(cd "$el" && python3 -m elekloader.patch --stock "$stock" "${mods[@]}" --out "$root/out/dt154-$name.syx" --version 154x)
sha256sum "$mod" "out/dt154-$name.syx"
