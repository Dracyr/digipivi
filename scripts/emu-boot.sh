#!/usr/bin/env bash
# Boot one image in digiemu (fwcheck) to the settled snapshot every check starts from, in
# out/check-emu-SET/work/build/dn1-<sha256 of the image, 10>/ (scripts/emu-check.sh reads it).
# Usage: scripts/emu-boot.sh SYX SET [--full]
#   --full: fwcheck's strict boot and its timed run (the render margin), several minutes.
# Needs only the image (and its .map.json next to it) and tests/smoke-dn1.keys, so CI can
# cache a boot by the image's bytes (src/dagger). Exit 1 if the boot fails or the run shows a
# violation other than stock's own 0x12a read (docs/findings/seqpage09.md).
set -uo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export DNOS=1.44
syx=$1 mset=$2 full=${3:-}
py=$PWD/ref/digiemumac/.venv/bin/python
# VERBOSE (the Dagger module sets it): the log as it runs
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
id=dn1-$(sha256sum "$syx" | cut -c1-10)
echo "booting $id (fwcheck${full:+: strict boot, timed run, several minutes})"
bootopt="--no-timing --no-boot-strict"; [[ -z $full ]] || bootopt=
rm -rf out/check-emu-$mset
(cd ref/digiemumac && "$py" -m emu.fwcheck "$OLDPWD/$syx" --out "$OLDPWD/out/check-emu-$mset" \
   --script "$OLDPWD/tests/smoke-dn1.keys" $bootopt) 2>&1 | logto out/check-emu-$mset.log
grep -q '^  boot       pass' out/check-emu-$mset.log || { grep -A8 '^build:' out/check-emu-$mset.log; exit 1; }
# run: only stock's own 0x12a read is expected (docs/findings/seqpage09.md)
if grep '^      - ' out/check-emu-$mset.log | grep -vq '0x0000012a'; then grep -A8 '^build:' out/check-emu-$mset.log; exit 1; fi
echo "booted $id: run shows only stock's own 0x12a read (expected)"
[[ -z $full ]] || { touch out/check-emu-$mset/full; grep -iE 'margin|render' out/check-emu-$mset.log | head -5; }
cp "$syx.map.json" "out/check-emu-$mset/work/build/$id/"   # the tools read the build's symbols here
exit 0
