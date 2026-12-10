#!/usr/bin/env bash
# Every mod we ship, built on elekloader's core-dn1 5.4 and seq-events for Digitone mk1 1.44,
# and what a release of KIND publishes (scripts/publish-release.sh), in out/dist/:
#   release:    dulcarnon, bactmacro
#   prerelease: dulcarnon, bactmacro, pvpunch, pvperform
# their .elemod files, the shop's card pictures, SHA256SUMS, NOTES.md and the resource report
# (RESOURCES.md, resources.json: tools/resources.py; the load after make load). Only .elemod
# files leave: never a .syx or anything else built from the stock OS (AGENTS.md, rule 1).
# Both images, to test and flash: out/dn144-release.syx, out/dn144-prerelease.syx.
# Usage: scripts/build-release.sh [release|prerelease]
set -euo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin" TARGET=dn1
kind=${1:-release}
case $kind in
  release)    ship=(dulcarnon bactmacro) ;;
  prerelease) ship=(dulcarnon bactmacro pvpunch pvperform) ;;
  *) echo "KIND: release or prerelease" >&2; exit 2 ;;
esac
v() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' mods/$1/mod.json; }
ver=$(v dulcarnon)
for m in pvpunch pvperform; do
  [[ $(v $m) == "$ver" ]] || { echo "$m is $(v $m), dulcarnon $ver: one release line" >&2; exit 2; }
done
e() { echo out/$1-$(v $1).elemod; }
log=out/release-build.log
mkdir -p out
# VERBOSE (the Dagger module sets it): the build's log as it runs, not only its tail on failure
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
# an image is its last build's, with the .elemod files given: bactmacro's twice, once per image
{ SYX=0 scripts/build-mod.sh dulcarnon &&
  SYX=0 scripts/build-mod.sh pvpunch &&
  SYX=0 scripts/build-mod.sh pvperform $(e dulcarnon) $(e pvpunch) &&
  scripts/build-mod.sh bactmacro $(e dulcarnon) &&
  cp out/dn144-bactmacro.syx out/dn144-release.syx &&
  cp out/dn144-bactmacro.syx.map.json out/dn144-release.syx.map.json &&
  scripts/build-mod.sh bactmacro $(e dulcarnon) $(e pvpunch) $(e pvperform) &&
  cp out/dn144-bactmacro.syx out/dn144-prerelease.syx &&
  cp out/dn144-bactmacro.syx.map.json out/dn144-prerelease.syx.map.json; } 2>&1 | logto $log ||
  { [[ -n ${VERBOSE:-} ]] || tail -20 $log; exit 1; }
grep -E '^OK: links' $log | tail -2
# each entry point's worst-case stack (tools/stackcheck.py; budgets: tests/stack.budget)
python3 tools/stackcheck.py --json out/stack.json > out/stack.txt || { cat out/stack.txt; exit 1; }
tail -1 out/stack.txt
read -r _ _ core coresum _ < <(grep -E '^core [0-9a-f]{40} 5\.4 ' scripts/fetch-refs.sh)
read -r _ _ _ seqsum _ seqver < <(grep -E '^core [0-9a-f]{40} .* seq-events ' scripts/fetch-refs.sh)
os=$(python3 -c 'import json; print(json.load(open("mods/dulcarnon/mod.json"))["os"])')
rm -rf out/dist && mkdir -p out/dist
for m in "${ship[@]}"; do
  cp $(e $m) out/dist/
  [[ ! -f mods/$m/thumb.png ]] || cp mods/$m/thumb.png out/dist/thumb-$m.png   # the shop's card
done
(cd out/dist && sha256sum *.elemod > SHA256SUMS)
python3 tools/resources.py out/dist "${ship[@]}" > /dev/null
declare -A what=(
  [dulcarnon]="EUCLID SEQ and TURING MACHINE: a live Euclidean rhythm and a shift register's melody per synth track"
  [bactmacro]="BACT MACROS: Breath Control and Aftertouch as one screen of 8 macros"
  [pvpunch]="PUNCH FX: 16 performance effects on the trig keys"
  [pvperform]="PERFORM: 8 macros and 16 scenes over the sound parameters and the FX")
cat > out/dist/NOTES.md <<EOF
pv $ver$([[ $kind == release ]] || echo ", a prerelease"), for the Digitone mk1 and Digitone Keys, OS $os only
(elekloader refuses another OS).

$(for m in "${ship[@]}"; do echo "- $m $(v $m), ${what[$m]}"; done)

Each works alone. They need elekloader's **core-dn1 $core** and **seq-events $seqver**
(sha256 \`$coresum\` and \`$seqsum\`), from elekloader or TELOS's store with seq-events
flashed. A held track key opens the Mod Menu.

\`\`\`
$(cat out/dist/SHA256SUMS)
\`\`\`

$(cat out/dist/RESOURCES.md)
EOF
sha256sum out/core-$core-os1.44.elemod out/seq-events-$seqver-os1.44.elemod \
  $(for m in dulcarnon bactmacro pvpunch pvperform; do e $m; done) out/dn144-release.syx out/dn144-prerelease.syx
ls out/dist
