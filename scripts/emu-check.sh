#!/usr/bin/env bash
# One emulator check on a booted image (scripts/emu-boot.sh), its output on stdout and in
# out/emu-logs/SET-NAME.log, its result in out/emu-results/NAME.json (name, set, ok, seconds, the
# summary line; tools/emu-report.py prints them); exit 1 if it fails. Each set's checks are
# listed here, so the suite (scripts/emu-suite.sh) and CI (dagger: a step per check) run
# the same ones.
# Usage: scripts/emu-check.sh SET NAME [--update]   NAME: golden-STORY or a model check
#        scripts/emu-check.sh --list SET [STORY...]  the set's checks (the stories given, or all)
#        scripts/emu-check.sh --stories SET          the set's golden stories
# SET (EMU_SET): pv the release image (all five mods), base pvbase alone, rhythm + pveuclid,
# pitch + pvturing, punch + pvpunch, perform + pvperform, remote pvremote alone (no pvbase),
# shop the shop release (scripts/build-shop.sh).
set -uo pipefail
cd "$(dirname "$0")/.."
if [[ -z ${NIX_CC:-} ]]; then            # outside devenv's cc-wrapper, nix's Apple SDK hides host cc
  unset DEVELOPER_DIR SDKROOT
  PATH="/usr/bin:$PATH"
fi
export DNOS=1.44 PATH="$PATH:$PWD/.devenv/profile/bin"
py=$PWD/ref/digiemumac/.venv/bin/python

gdir() {                                 # a set's goldens
  case $1 in pv) echo tests/golden ;; base|rhythm|pitch|punch|perform|remote|macro|shop) echo tests/golden-$1 ;;
    *) echo "EMU_SET: pv, base, rhythm, pitch, punch, perform, remote, macro or shop" >&2; exit 2 ;; esac
}
stories() {
  case $1 in
    pv)     ls tests/golden/*.keys | xargs -n1 basename | sed 's/\.keys$//' | grep -v '^_' ;;
    base)   echo page plain menukey ;;
    rhythm) echo page plain euclid split bool leds freeze arp ;;
    pitch)  echo page plain plainpitch ;;
    punch)  echo plain punch punchmask punchnav ;;
    perform) echo plain perform performmacro performscene performsave performswitch ;;
    remote) ;;                           # no goldens: the remote check snaps its own
    macro)  echo macro ;;
    shop)   echo menu seq turing ;;
  esac
}
models() {                               # the model checks: the rhythm's, the effects', the scenes', the register's, cost, ABI
  case $1 in pv|rhythm) echo lock09 clus09 partsview09 dens09 prob09 freeze09 ;; esac
  case $1 in pv|punch) echo punch-pos punch-dens punch-pitch punch-expr ;; esac
  case $1 in pv|perform) echo perform-macro perform-scene perform-stress costperform costvoices ;; esac
  case $1 in pv) echo perform-punch sr pitch08 repl09 cost costfires abi ;; esac
  case $1 in remote) echo remote remote-pair ;; esac
}

case ${1:-} in
  --list)
    mset=$2; shift 2
    gdir $mset > /dev/null
    for n in ${@:-$(stories $mset)}; do echo golden-$n; done
    models $mset | tr ' ' '\n'
    exit 0 ;;
  --stories) stories $2 | tr ' ' '\n'; exit 0 ;;
esac

mset=$1 n=$2 update=${3:-}
dir=$(gdir $mset)
folder=$(ls -d out/check-emu-$mset/work/build/dn1-* 2>/dev/null | head -1)
[[ -n $folder ]] || { echo "$n: no booted image in out/check-emu-$mset (scripts/emu-boot.sh)" >&2; exit 2; }
check() {
case $n in
  golden-*)    "$py" tools/golden.py "$folder" ${n#golden-} --dir $dir $update ;;
  lock09|clus09|partsview09|dens09|prob09)
               "$py" tools/livecheck.py "$folder" tests/$n.keys 1 ;;
  freeze09)    "$py" tools/freezecheck.py "$folder" tests/freeze09.keys --track 1 ;;
  sr)          "$py" tools/srcheck.py "$folder" tests/live-euclid-sr.keys ;;
  pitch08)     "$py" tools/srcheck.py "$folder" tests/pitch08.keys --pitch ;;
  repl09)      "$py" tools/srcheck.py "$folder" tests/pitch-repl09.keys --repl ;;
  punch-pos)   "$py" tools/punchcheck.py "$folder" off repeat fragment reverse half repeat+half fragment+reverse ;;
  punch-dens)  "$py" tools/punchcheck.py "$folder" gate gate2 thin thicken thin+thicken cond ;;
  punch-pitch) "$py" tools/punchcheck.py "$folder" octup octdown octboth camelot camelot-down scale ;;
  punch-expr)  "$py" tools/punchcheck.py "$folder" harmonize vramp dub device ;;
  perform-macro)  "$py" tools/performcheck.py "$folder" tests/golden/performmacro.keys --expect-writes ;;
  perform-scene)  "$py" tools/performcheck.py "$folder" tests/golden/performscene.keys --expect-writes --kit-back ;;
  perform-stress) "$py" tools/performcheck.py "$folder" tests/cost-perform.keys --expect-writes ;;
  perform-punch)  "$py" tools/performcheck.py "$folder" tests/perform-punch.keys --expect-writes --watch 0:74 ;;
  costperform) "$py" tools/costprobe.py "$folder" tests/cost-perform.keys --ceil tests/cost-perform.ceil ;;
  costvoices)  "$py" tools/costprobe.py "$folder" tests/cost-perform-voices.keys --ceil tests/cost-perform.ceil ;;
  cost)        "$py" tools/costprobe.py "$folder" tests/cost-s1.keys --ceil tests/cost-s1.ceil ;;
  costfires)   "$py" tools/costprobe.py "$folder" tests/cost-fires.keys --ceil tests/cost-fires.ceil ;;
  remote)      "$py" tools/remotecheck.py "$folder" tests/remote.keys --png out/emu-png/remote ;;
  remote-pair) "$py" tools/remotepair.py "$folder" tests/remote-pair.keys --png out/emu-png/remote-pair ;;
  abi)         "$py" tools/abicheck.py "$folder" tests/cost-s1.keys tests/golden/leds.keys tests/cost-fires.keys \
                 tests/cost-perform.keys ;;
  *)           echo "$n: not a check (scripts/emu-check.sh --list $mset)"; return 2 ;;
esac
}
mkdir -p out/emu-logs out/emu-results
t0=$(date +%s)
check 2>&1 | tee out/emu-logs/$mset-$n.log
status=${PIPESTATUS[0]}
"$py" - "$n" "$mset" "$status" "$(( $(date +%s) - t0 ))" out/emu-logs/$mset-$n.log out/emu-results/$n.json <<'PY'
import json, sys
name, mset, status, seconds, log, out = sys.argv[1:7]
lines = [l.rstrip() for l in open(log, errors='replace') if l.strip()]
summary = lines[-1] if lines else ''
if summary.startswith(name.replace('golden-', '', 1) + ' '):    # golden.py names its own line
    summary = summary.split(None, 1)[1].strip()
json.dump({'name': name, 'set': mset, 'ok': status == '0', 'status': int(status),
           'seconds': int(seconds), 'summary': summary, 'log': log}, open(out, 'w'))
PY
exit $status
