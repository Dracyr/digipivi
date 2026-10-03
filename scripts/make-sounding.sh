#!/usr/bin/env bash
# Make a sounding emulator folder for a Digitakt mk1 1.54 .syx: a settled digiemu work folder
# whose +Drive holds our own test sample (burst220: 150 ms of 220 Hz, generated, in /incoming).
# Usage: scripts/make-sounding.sh SYX OUT_DIR
# Reuses a settled fwcheck work folder of the same .syx under out/ if there is one; otherwise
# runs fwcheck on it once (out/check-prep-<name>, ~5 min) to get one. Then copies it to OUT_DIR,
# writes the sample and rebuilds (tools/make_sounding.py, ~30 s). Load the sample into the
# project and onto track 1 with tests/sounding-setup.keys as the prefix of a key script.
set -euo pipefail
cd "$(dirname "$0")/.."
syx=$(realpath "$1") out=$2 py=$PWD/ref/digiemumac/.venv/bin/python
sha=$(sha256sum "$syx" | cut -c1-64)
find_src() {
  for f in out/*/work/*/*/*.syx; do
    [[ -f $f ]] || continue
    d=$(dirname "$f")
    [[ $d == "$(realpath -m "$out")" ]] && continue
    ls "$d"/snapshots/*/gui.snap >/dev/null 2>&1 || continue
    [[ $(sha256sum "$f" | cut -c1-64) == "$sha" ]] && { echo "$d"; return; }
  done
}
src=$(find_src)
if [[ -z $src ]]; then
  prep=$PWD/out/check-prep-$(basename "$syx" .syx)
  (cd ref/digiemumac && timeout 1800 .venv/bin/python -m emu.fwcheck "$syx" --out "$prep" \
     --script "$OLDPWD/tests/smoke.keys" --no-timing) || true   # stock fails strict boot on a known quirk
  src=$(find_src)
  [[ -n $src ]] || { echo "no settled folder for $syx" >&2; exit 1; }
fi
echo "from $src"
timeout 1800 "$py" tools/make_sounding.py "$src" "$out"
