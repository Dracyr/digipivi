#!/usr/bin/env bash
# The emulator suite on the release image (pvbase + pvturing + pveuclid + pvpunch + pvperform, DN 1.44): build, boot it in digiemu
# (scripts/emu-boot.sh: fwcheck, ~75 s; skipped when out/check-emu already holds this build), then each
# check (scripts/emu-check.sh, which lists every set's; CI runs the same ones as Dagger steps):
#   golden checks: tests/golden/*.keys, what a user sees and hears per feature
#     (tools/golden.py; --update records the current build as the golden)
#   model checks: every step fired vs the engine's model (livecheck, srcheck, freezecheck,
#     punchcheck, performcheck)
#   cost (pv set): each entry point's executed bytes per call under tests/cost-s1.ceil and
#     tests/cost-fires.ceil (costfires)
#   abi (pv set): every patch site keeps the registers, SR and stack its caller relies on
# The checks run EMU_JOBS at a time (default 8, measured on an 11-core M3 Pro: a session takes
# ~1.5 cores, the main CPU and the DSP's thread; sessions only read the work folder). Usage:
# scripts/emu-suite.sh [--full] [--update] [--golden-only] [names...] (names: features).
# --full (make emu-full: after a bigger change, before handing a build over): fwcheck with
# strict mode in the boot and the timed run (the render margin), and the cost probe's table.
# EMU_SET: which mods (split step 5: each works without the others):
#   pv (default) the release image (make release): all five; goldens tests/golden/, every story
#                and model check
#   base         pvbase alone: plays as stock;       tests/golden-base/
#   rhythm       pvbase + pveuclid;                  tests/golden-rhythm/, the rhythm's model checks
#   pitch        pvbase + pvturing;                  tests/golden-pitch/
#   punch        pvbase + pvpunch;                   tests/golden-punch/, the effects' model check
#   perform      pvbase + pvperform;                 tests/golden-perform/, the scenes' and macros' model check
#   remote       pvremote alone;                     its SysEx against the panel, and a second unit
#                                                    played by it (tools/remotecheck.py, remotepair.py)
#   macro        bactmacro alone;                    tests/golden-macro/
#   shop         dulcarnon + bactmacro on stock core 5.4 (scripts/build-shop.sh); tests/golden-shop/
# Each set boots in its own out/check-emu-SET.
# Exit 1 if anything differs or fails.
set -uo pipefail
cd "$(dirname "$0")/.."
if [[ -z ${NIX_CC:-} ]]; then            # outside devenv's cc-wrapper, nix's Apple SDK hides host cc
  unset DEVELOPER_DIR SDKROOT
  PATH="/usr/bin:$PATH"
fi
export DNOS=1.44 PATH="$PATH:$PWD/.devenv/profile/bin"
py=$PWD/ref/digiemumac/.venv/bin/python
update= golden_only= full= names=()
for a in "$@"; do
  case $a in --update) update=--update ;; --golden-only) golden_only=1 ;; --full) full=1 ;; *) names+=("$a") ;; esac
done

mset=${EMU_SET:-pv}
scripts/emu-build.sh $mset || exit 1
syx=out/dn144-emu-$mset.syx
[[ ${#names[@]} -gt 0 ]] || names=($(scripts/emu-check.sh --stories $mset))
id=dn1-$(sha256sum $syx | cut -c1-10)
folder=out/check-emu-$mset/work/build/$id  # (a work folder per set: a new build replaces the last)
if [[ ! -d $folder/snapshots || ( -n $full && ! -f out/check-emu-$mset/full ) ]]; then
  scripts/emu-boot.sh $syx $mset ${full:+--full} || exit 1
fi
njobs=${EMU_JOBS:-8} fail=0
# run(name, command...): in the background, EMU_JOBS at most; output to out/emu-NAME.log
run() {
  local n=$1; shift
  while (( $(jobs -rp | wc -l) >= njobs )); do wait -n; done
  rm -f out/emu-results/$n.json
  ( t=$SECONDS; "$@" > out/emu-$n.log 2>&1
    [[ -z ${VERBOSE:-} ]] || echo "   $n done in $((SECONDS - t)) s" ) &
}
checks=("${names[@]/#/golden-}")
[[ -n $golden_only || -n $update ]] || checks+=($(scripts/emu-check.sh --list $mset | grep -v '^golden-'))
for n in "${checks[@]}"; do run $n scripts/emu-check.sh $mset $n $update; done
wait
python3 tools/emu-report.py "${checks[@]}" || fail=1
if [[ -n $full && $mset == pv && -z $golden_only && -z $update ]]; then
  echo "== cost (tools/costprobe.py: executed bytes per call, tests/cost-s1.ceil, tests/cost-fires.ceil)"
  sed 's/^/  /' out/emu-cost.log out/emu-costfires.log
fi
exit $fail
