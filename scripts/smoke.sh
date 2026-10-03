#!/usr/bin/env bash
# Phase 0: build core + hello-marker for Digitakt mk1 1.54, patch a .syx, and boot it
# next to stock in digiemu's fwcheck. PNGs of differing screens land in out/check-hello/compare/.
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD stock=$PWD/firmware/Digitakt_OS1.54.syx el=$PWD/ref/elekloader
mkdir -p out
(cd "$el" &&
  python3 -m elekloader.sdk.build mods/core --stock "$stock" &&
  python3 -m elekloader.sdk.build examples/hello-marker --stock "$stock" &&
  python3 -m elekloader.lint examples/hello-marker/out/hello-marker-1.0-os1.54.elemod \
    --stock "$stock" --with mods/core/out/core-2.1-os1.54.elemod &&
  cp mods/core/out/core-2.1-os1.54.elemod examples/hello-marker/out/hello-marker-1.0-os1.54.elemod "$root/out/" &&
  python3 -m elekloader.patch --stock "$stock" --mod "$root/out/core-2.1-os1.54.elemod" \
    --mod "$root/out/hello-marker-1.0-os1.54.elemod" --out "$root/out/dt154-hello.syx" --version 154h)
sha256sum out/*.elemod out/*.syx
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck "$root/out/dt154-hello.syx" \
   --baseline "$stock" --out "$root/out/check-hello" --script "$root/tests/smoke.keys" --no-timing)
