#!/usr/bin/env bash
# The emulator suite on the release image (pvbase + pvturing + pveuclid, DN 1.44): build, boot it in digiemu
# (fwcheck, ~75 s; skipped when out/check-emu already holds this build), then
#   golden checks: tests/golden/*.keys, what a user sees and hears per feature
#     (tools/golden.py; --update records the current build as the golden)
#   model checks: every step fired vs the engine's model (livecheck, srcheck, freezecheck)
#   cost (pv set): each entry point's executed bytes per call under tests/cost-s1.ceil
#   abi (pv set): every patch site keeps the registers, SR and stack its caller relies on
# The checks run EMU_JOBS at a time (default 8, measured on an 11-core M3 Pro: a session takes
# ~1.5 cores, the main CPU and the DSP's thread; sessions only read the work folder). Usage:
# scripts/emu-suite.sh [--full] [--update] [--golden-only] [names...] (names: features).
# --full (make emu-full: after a bigger change, before handing a build over): fwcheck with
# strict mode in the boot and the timed run (the render margin), and the cost probe's table.
# EMU_SET: which mods (split step 5: each works without the others):
#   pv (default) the release image (make release): all three; goldens tests/golden/, every story
#                and model check
#   base         pvbase alone: plays as stock;       tests/golden-base/
#   rhythm       pvbase + pveuclid;                  tests/golden-rhythm/, the rhythm's model checks
#   pitch        pvbase + pvturing;                  tests/golden-pitch/
# Each set boots in its own out/check-emu-SET.
# Exit 1 if anything differs or fails.
set -uo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export DNOS=1.44 PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin"
py=$PWD/ref/digiemumac/.venv/bin/python
update= golden_only= full= names=()
for a in "$@"; do
  case $a in --update) update=--update ;; --golden-only) golden_only=1 ;; --full) full=1 ;; *) names+=("$a") ;; esac
done

mset=${EMU_SET:-pv} ok=1
# VERBOSE (the Dagger module sets it): the build and boot logs as they run, each check as it ends
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
b() { TARGET=dn1 scripts/build-mod.sh "$@"; }
ver=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["version"])')
case $mset in                           # pv: the release image (scripts/build-release.sh)
  pv)      scripts/build-release.sh 2>&1 | logto out/emu-build.log || ok=; built=pv-$ver ;;
  base)    built=pvbase; b pvbase 2>&1 | logto out/emu-build.log || ok= ;;
  rhythm)  built=pveuclid; { b pvbase && b pveuclid out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  pitch)   built=pvturing; { b pvbase && b pvturing out/pvbase-$ver.elemod; } 2>&1 | logto out/emu-build.log || ok= ;;
  *)       echo "EMU_SET: pv, base, rhythm or pitch" >&2; exit 2 ;;
esac
[[ -n $ok ]] || { tail out/emu-build.log; exit 1; }
syx=out/dn144-emu-$mset.syx              # the set's image (a build names it after its last mod)
cp out/dn144-$built.syx $syx && cp out/dn144-$built.syx.map.json $syx.map.json
case $mset in
  pv)         gdir=tests/golden stories= ;;
  base)       gdir=tests/golden-base stories="page plain" ;;
  rhythm)     gdir=tests/golden-rhythm stories="page plain euclid split bool leds freeze arp" ;;
  pitch)      gdir=tests/golden-pitch stories="page plain plainpitch" ;;
esac
[[ ${#names[@]} -gt 0 || -z $stories ]] || names=($stories)
[[ ${#names[@]} -gt 0 ]] || names=($(ls tests/golden/*.keys | xargs -n1 basename | sed 's/\.keys$//' | grep -v '^_'))
id=dn1-$(sha256sum $syx | cut -c1-10)
folder=out/check-emu-$mset/work/build/$id  # (a work folder per set: a new build replaces the last)
if [[ ! -d $folder/snapshots || ( -n $full && ! -f out/check-emu-$mset/full ) ]]; then
  echo "booting $id (fwcheck${full:+: strict boot, timed run, several minutes})"
  bootopt="--no-timing --no-boot-strict"; [[ -z $full ]] || bootopt=
  rm -rf out/check-emu-$mset
  (cd ref/digiemumac && "$py" -m emu.fwcheck "$OLDPWD/$syx" --out "$OLDPWD/out/check-emu-$mset" \
     --script "$OLDPWD/tests/smoke-dn1.keys" $bootopt) 2>&1 | logto out/check-emu-$mset.log
  grep -q '^  boot       pass' out/check-emu-$mset.log || { grep -A8 '^build:' out/check-emu-$mset.log; exit 1; }
  # run: only stock's own 0x12a read is expected (docs/findings/seqpage09.md)
  if grep '^      - ' out/check-emu-$mset.log | grep -vq '0x0000012a'; then grep -A8 '^build:' out/check-emu-$mset.log; exit 1; fi
  [[ -z $full ]] || { touch out/check-emu-$mset/full; grep -iE 'margin|render' out/check-emu-$mset.log | head -5; }
fi
cp $syx.map.json "$folder/"             # the tools read the build's symbols from here
njobs=${EMU_JOBS:-8} fail=0
# run(name, command...): in the background, EMU_JOBS at most; output to out/emu-NAME.log
run() {
  local n=$1; shift
  while (( $(jobs -rp | wc -l) >= njobs )); do wait -n; done
  ( t=$SECONDS; "$@" > out/emu-$n.log 2>&1; echo $? > out/emu-$n.status
    [[ -z ${VERBOSE:-} ]] || echo "   $n done in $((SECONDS - t)) s" ) &
}
# report(names...): after the jobs: each one's result line, its log's tail if it failed
report() {
  local n
  wait
  for n in "$@"; do
    if [[ $(cat out/emu-$n.status) == 0 ]]; then
      line=$(grep -vE '^\s*$' out/emu-$n.log | tail -1)
      [[ $line == ${n#golden-}* ]] || line="$(printf '%-14s' $n) $line"     # golden.py names its own
      echo "$line"
    else echo "$(printf '%-14s' $n) FAILED (out/emu-$n.log)"; tail -4 out/emu-$n.log; fail=1; fi
  done
}
echo "== golden"
for n in "${names[@]}"; do run golden-$n "$py" tools/golden.py "$folder" $n --dir $gdir $update; done
report "${names[@]/#/golden-}"
if [[ -z $golden_only && -z $update && ( $mset == pv || $mset == rhythm ) ]]; then
  echo "== model"
  for s in lock09 clus09 partsview09 dens09 prob09; do run $s "$py" tools/livecheck.py "$folder" tests/$s.keys 1; done
  run freeze09 "$py" tools/freezecheck.py "$folder" tests/freeze09.keys --track 1
  model=(lock09 clus09 partsview09 dens09 prob09 freeze09)
  if [[ $mset != rhythm ]]; then         # the register's: SR parts and the melody
    run sr "$py" tools/srcheck.py "$folder" tests/live-euclid-sr.keys
    run pitch08 "$py" tools/srcheck.py "$folder" tests/pitch08.keys --pitch
    run repl09 "$py" tools/srcheck.py "$folder" tests/pitch-repl09.keys --repl
    model+=(sr pitch08 repl09)
  fi
  if [[ $mset == pv ]]; then              # every entry point it times is in the release image
    run cost "$py" tools/costprobe.py "$folder" tests/cost-s1.keys --ceil tests/cost-s1.ceil
    run abi "$py" tools/abicheck.py "$folder" tests/cost-s1.keys tests/golden/leds.keys
    model+=(cost abi)
  fi
  report "${model[@]}"
fi
if [[ -n $full && $mset == pv && -z $golden_only && -z $update ]]; then
  echo "== cost (tools/costprobe.py: executed bytes per call, tests/cost-s1.ceil)"
  sed 's/^/  /' out/emu-cost.log
fi
exit $fail
