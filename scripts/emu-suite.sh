#!/usr/bin/env bash
# The emulator suite on the release build (leuclid, DN 1.44): build, boot it in digiemu
# (fwcheck; skipped when out/check-emu already holds this build), then
#   golden checks: tests/golden/*.keys, what a user sees and hears per feature
#     (tools/golden.py; --update records the current build as the golden)
#   model checks: every step fired vs the engine's model (livecheck, srcheck, freezecheck)
# One emulator at a time. Usage: scripts/emu-suite.sh [--update] [--golden-only] [names...]
# (names: golden features only). Exit 1 if anything differs or fails.
set -uo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export DNOS=1.44 PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin"
py=$PWD/ref/digiemumac/.venv/bin/python
update= golden_only= names=()
for a in "$@"; do
  case $a in --update) update=--update ;; --golden-only) golden_only=1 ;; *) names+=("$a") ;; esac
done
[[ ${#names[@]} -gt 0 ]] || names=($(ls tests/golden/*.keys | xargs -n1 basename | sed 's/\.keys$//' | grep -v '^_'))

TARGET=dn1 scripts/build-mod.sh live-euclid > out/emu-build.log 2>&1 || { tail out/emu-build.log; exit 1; }
syx=out/dn144-live-euclid.syx
id=dn1-$(sha256sum $syx | cut -c1-10)
folder=out/check-emu/work/build/$id
if [[ ! -d $folder/snapshots ]]; then
  echo "booting $id (fwcheck, ~3.5 min)"
  rm -rf out/check-emu
  (cd ref/digiemumac && "$py" -m emu.fwcheck "$OLDPWD/$syx" --out "$OLDPWD/out/check-emu" \
     --script "$OLDPWD/tests/smoke-dn1.keys" --no-timing) > out/check-emu.log 2>&1
  grep -q '^  boot       pass' out/check-emu.log || { grep -A8 '^build:' out/check-emu.log; exit 1; }
  # run: only stock's own 0x12a read is expected (docs/findings/seqpage09.md)
  if grep '^      - ' out/check-emu.log | grep -vq '0x0000012a'; then grep -A8 '^build:' out/check-emu.log; exit 1; fi
fi
cp $syx.map.json "$folder/"             # the tools read the build's symbols from here
fail=0
echo "== golden"
"$py" tools/golden.py "$folder" "${names[@]}" $update || fail=1
if [[ -z $golden_only && -z $update ]]; then
  echo "== model"
  model() {  # name, command...
    local n=$1; shift
    if "$@" > out/emu-$n.log 2>&1; then echo "$(printf '%-14s' $n) $(grep -E '^OK' out/emu-$n.log | tail -1)"
    else echo "$(printf '%-14s' $n) FAILED (out/emu-$n.log)"; tail -3 out/emu-$n.log; fail=1; fi
  }
  for s in lock09 clus09 partsview09 dens09 prob09; do model $s "$py" tools/livecheck.py "$folder" tests/$s.keys 1; done
  model freeze09 "$py" tools/freezecheck.py "$folder" tests/freeze09.keys --track 1
  model sr "$py" tools/srcheck.py "$folder" tests/live-euclid-sr.keys
  model pitch08 "$py" tools/srcheck.py "$folder" tests/pitch08.keys --pitch
  model repl09 "$py" tools/srcheck.py "$folder" tests/pitch-repl09.keys --repl
fi
exit $fail
