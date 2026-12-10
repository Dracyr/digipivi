#!/usr/bin/env bash
# Every mod we ship, each built once, and two images of them on Digitone mk1 1.44:
#   out/dn144-pv-<ver>.syx: core-dn1 5.4-pv1 + seq-events + dulcarnon + pvpunch + pvperform
#   out/dn144-shop.syx:     elekloader's core-dn1 5.4 + seq-events + dulcarnon + bactmacro
# and out/shop/: the shop's .elemod files and card pictures.
set -euo pipefail
cd "$(dirname "$0")/.."
unset DEVELOPER_DIR SDKROOT              # the nix shell's Apple SDK hides the host gcc
export PATH="/usr/bin:$PATH:$PWD/.devenv/profile/bin" TARGET=dn1
v() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' mods/$1/mod.json; }
ver=$(v dulcarnon) mver=$(v bactmacro)
for m in pvpunch pvperform; do
  [[ $(v $m) == "$ver" ]] || { echo "$m is $(v $m), dulcarnon $ver: one release line" >&2; exit 2; }
done
log=out/release-build.log
mkdir -p out
# VERBOSE (the Dagger module sets it): the build's log as it runs, not only its tail on failure
logto() { if [[ -n ${VERBOSE:-} ]]; then tee "$1"; else cat > "$1"; fi; }
# an image is its last build's, with the earlier .elemod files; bactmacro's links dulcarnon
# on stock 5.4, as the shop runs it
{ SYX=0 scripts/build-mod.sh dulcarnon &&
  SYX=0 scripts/build-mod.sh pvpunch &&
  scripts/build-mod.sh pvperform out/dulcarnon-$ver.elemod out/pvpunch-$ver.elemod &&
  CORE=5.4 scripts/build-mod.sh bactmacro out/dulcarnon-$ver.elemod; } 2>&1 | logto $log ||
  { [[ -n ${VERBOSE:-} ]] || tail -20 $log; exit 1; }
for x in '' .map.json; do
  cp out/dn144-pvperform.syx$x out/dn144-pv-$ver.syx$x
  cp out/dn144-bactmacro.syx$x out/dn144-shop.syx$x
done
grep -E '^OK: links' $log | tail -2
# each entry point's worst-case stack (tools/stackcheck.py; budgets: tests/stack.budget)
python3 tools/stackcheck.py --json out/stack.json > out/stack.txt || { cat out/stack.txt; exit 1; }
tail -1 out/stack.txt
rm -rf out/shop && mkdir -p out/shop
cp out/dulcarnon-$ver.elemod out/bactmacro-$mver.elemod out/shop/
for m in dulcarnon bactmacro; do cp mods/$m/thumb.png out/shop/thumb-$m.png; done   # the shop cards
sha256sum out/core-5.4-pv1-os1.44.elemod out/core-5.4-os1.44.elemod out/seq-events-0.1-os1.44.elemod \
  out/dulcarnon-$ver.elemod out/pvpunch-$ver.elemod out/pvperform-$ver.elemod \
  out/bactmacro-$mver.elemod out/dn144-pv-$ver.syx out/dn144-shop.syx
