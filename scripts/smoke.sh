#!/usr/bin/env bash
# Phase 0: build core + smoke-marker for Digitakt mk1 1.54, patch a .syx, and boot it
# next to stock in digiemu's fwcheck. PNGs of the screens land in out/check-smoke/compare/.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD stock=$PWD/firmware/Digitakt_OS1.54.syx el=$PWD/ref/elekloader
mkdir -p out
(cd "$el" && python3 -m elekloader.sdk.build mods/core --stock "$stock")
cp "$el/mods/core/out/core-2.1-os1.54.elemod" out/
# the SDK writes into the mod's own out/; build a copy so the source tree stays clean
rm -rf out/smoke-marker && cp -r mods/smoke-marker out/smoke-marker
(cd "$el" &&
  python3 -m elekloader.sdk.build "$root/out/smoke-marker" --stock "$stock" &&
  python3 -m elekloader.lint "$root/out/smoke-marker/out/smoke-0.1-os1.54.elemod" \
    --stock "$stock" --with "$root/out/core-2.1-os1.54.elemod")
cp out/smoke-marker/out/smoke-0.1-os1.54.elemod out/
(cd "$el" && python3 -m elekloader.patch --stock "$stock" --mod "$root/out/core-2.1-os1.54.elemod" \
    --mod "$root/out/smoke-0.1-os1.54.elemod" --out "$root/out/dt154-smoke.syx" --version 154s)
sha256sum out/*.elemod out/dt154-smoke.syx
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck "$root/out/dt154-smoke.syx" \
   --baseline "$stock" --out "$root/out/check-smoke" --script "$root/tests/smoke.keys" --no-timing)
