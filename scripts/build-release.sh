#!/usr/bin/env bash
# The release image: core-dn1 5.4-pv1 + seq-events + pvbase + pvturing + pvpunch + pvperform + pveuclid on Digitone mk1 1.44,
# one .syx to test and flash: out/dn144-pv-<version>.syx, with the five .elemod files beside it
# (for elekloader's own loader) and their sha256. Each mod is built against the ones it needs.
set -euo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin" TARGET=dn1
ver=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["version"])')
for m in pveuclid pvturing pvpunch pvperform; do
  v=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' mods/$m/mod.json)
  [[ $v == "$ver" ]] || { echo "$m is $v, pvbase $ver: one release line" >&2; exit 2; }
done
log=out/release-build.log
mkdir -p out
# VERBOSE (the Dagger module sets it): the build's log as it runs, not only its tail on failure
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
# one image: the last build's, with every mod; the others only their .elemod
{ SYX=0 scripts/build-mod.sh pvbase &&
  SYX=0 scripts/build-mod.sh pvturing out/pvbase-$ver.elemod &&
  SYX=0 scripts/build-mod.sh pvpunch out/pvbase-$ver.elemod &&
  SYX=0 scripts/build-mod.sh pvperform out/pvbase-$ver.elemod &&
  scripts/build-mod.sh pveuclid out/pvbase-$ver.elemod out/pvturing-$ver.elemod out/pvpunch-$ver.elemod \
    out/pvperform-$ver.elemod; } 2>&1 | logto $log ||
  { [[ -n ${VERBOSE:-} ]] || tail -20 $log; exit 1; }
cp out/dn144-pveuclid.syx out/dn144-pv-$ver.syx
cp out/dn144-pveuclid.syx.map.json out/dn144-pv-$ver.syx.map.json
grep -E '^OK: links' $log | tail -1
# each entry point's worst-case stack (tools/stackcheck.py; budgets: tests/stack.budget)
python3 tools/stackcheck.py --json out/stack.json > out/stack.txt || { cat out/stack.txt; exit 1; }
tail -1 out/stack.txt
sha256sum out/core-5.4-pv1-os1.44.elemod out/seq-events-0.1-os1.44.elemod out/pvbase-$ver.elemod out/pvturing-$ver.elemod out/pvpunch-$ver.elemod \
  out/pvperform-$ver.elemod out/pveuclid-$ver.elemod \
  out/dn144-pv-$ver.syx
