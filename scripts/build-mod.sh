#!/usr/bin/env bash
# Build and lint one mod from mods/<name>, then patch a test .syx with core.
# Usage: [TARGET=dt1|dn1|dn143] [SYX=0] scripts/build-mod.sh <name> [extra .elemod ...]
#   SYX=0: the .elemod only, no .syx (a mod a later build's image includes).
#   dt1 (default): Digitakt mk1 1.54, core 2.1; dn1: Digitone mk1 1.44; dn143: Digitone mk1 1.43.
#   The Digitone's core is core-dn1 5.4-pv1 (our fork of 5.4: a mod may open the Mod Menu,
#   docs/findings/menukey.md) and its step fire seq-events 0.1, linked into every Digitone
#   build: out/core-5.4-pv1-os1.44.elemod and out/seq-events-0.1-os1.44.elemod, which
#   scripts/fetch-refs.sh builds (elekloader ec10b58, the fork's branch pv/core-menu-show).
# Prints the links line and the sha256, a step's output only when it fails; VERBOSE=1: all.
# Writes out/<id>-<ver>[-osX].elemod and out/<dt154|dn144|dn143>-<name>.syx, and prints
# their sha256.
set -euo pipefail
cd "$(dirname "$0")/.."
name=$1; shift
quiet() {
  [[ -z ${VERBOSE:-} ]] || { "$@"; return; }
  local text
  text=$("$@" 2>&1) || { printf '%s\n' "$text" | tail -n 30 | cut -c1-300 >&2; return 1; }
  grep '^OK: links' <<<"$text" || true
}
CORE=${CORE:-5.4-pv1}            # 5.4: elekloader's, the shop's (scripts/build-release.sh)
SEQ=$PWD/out/seq-events-0.1-os1.44.elemod
root=$PWD el=$PWD/ref/elekloader
case ${TARGET:-dt1} in
  dt1) stock=$PWD/firmware/Digitakt_OS1.54.syx coredir=mods/core corename=core-2.1-os1.54.elemod tag=dt154 ;;
  dn143) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.43.syx coredir=mods/core-dn1 corename=core-$CORE.elemod tag=dn143 ;;
  dn1) stock=$PWD/firmware/Digitone_and_Digitone_Keys_OS1.44.syx coredir=mods/core-dn1 corename=core-$CORE-os1.44.elemod tag=dn144 ;;
  *) echo "TARGET must be dt1, dn1 or dn143" >&2; exit 2 ;;
esac
core=$PWD/out/$corename
mkdir -p out
if [[ ! -f $core ]]; then
  srcver=$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$el/$coredir/mod.json")
  [[ $coredir != mods/core-dn1 || $srcver == "$CORE" ]] || {
    echo "out/$corename is missing and ref/elekloader/$coredir is core $srcver: scripts/fetch-refs.sh builds it" >&2; exit 2; }
  (cd "$el" && quiet python3 -m elekloader.sdk.build $coredir --stock "$stock"); cp "$el/$coredir/out/$corename" out/
fi
[[ $tag == dt154 || -f $SEQ ]] || { echo "$SEQ is missing: scripts/fetch-refs.sh builds it" >&2; exit 2; }
work=out/build/$name
rm -rf "$work" && mkdir -p "$work" && cp -rL "mods/$name/." "$work/" && ln -s "$root/src" "$work/src"
# every mod: src/ on the include path, no warnings, frames and calls for tools/stackcheck.py
[[ ! -f $work/mod.json ]] || ! grep -q '"parts"' "$work/mod.json" || python3 tools/combine.py "$work"
python3 -c 'import json, sys; p, inc = sys.argv[1], sys.argv[2]; m = json.load(open(p))
m["cflags"] = m.get("cflags", []) + ["-I" + inc, "-Wextra", "-Werror", "-fcallgraph-info=su"]; json.dump(m, open(p, "w"), indent=1)' "$work/mod.json" "$root/src"
(cd "$el" && quiet python3 -m elekloader.sdk.build "$root/$work" --stock "$stock")
# code that Unicorn's ARM64 JIT (digiemu on a Mac) dies on with SIGILL: a subx whose borrow
# comes from a constant (gcc: ((u64)1 << n) - 1; use gen_low). tools/ucbug.py runs each
# candidate block in Unicorn; legal ColdFire, but it would crash the emulator
od=${ELEKLOADER_CROSS:-m68k-linux-gnu-}objdump
py=ref/digiemumac/.venv/bin/python
if command -v "$od" >/dev/null && [ -x "$py" ]; then
  "$py" tools/ucbug.py "$(command -v "$od")" "$work"/out/*.work/*.o || {
    echo "code above crashes digiemu's Unicorn (tools/ucbug.py)" >&2; exit 3; }
else
  echo "warning: $od or $py missing: the Unicorn crash check is skipped" >&2
fi
# instructions our code must not hold: traps (gcc's for a path it proves undefined), FPU,
# EMAC, privileged (tools/opsweep.py)
if command -v "$od" >/dev/null; then
  python3 tools/opsweep.py "$(command -v "$od")" "$work"/out/*.work/*.o || {
    echo "instructions above are not allowed in a mod (tools/opsweep.py)" >&2; exit 3; }
fi
mod=$(ls -t "$work"/out/*.elemod | head -1)
cp "$mod" out/
mod=out/$(basename "$mod")
withs=(--with "$core"); [[ $tag == dt154 ]] || withs+=(--with "$SEQ"); for w in "$@"; do withs+=(--with "$w"); done
(cd "$el" && quiet python3 -m elekloader.lint "$root/$mod" --stock "$stock" "${withs[@]/#out/$root/out}")
[[ ${SYX:-1} == 0 ]] && { sha256sum "$mod"; exit 0; }
mods=(--mod "$core" --mod "$root/$mod"); [[ $tag == dt154 ]] || mods+=(--mod "$SEQ"); for w in "$@"; do mods+=(--mod "$(realpath "$w")"); done
(cd "$el" && quiet python3 -m elekloader.patch --stock "$stock" "${mods[@]}" --out "$root/out/$tag-$name.syx" --version ${tag:2:1}.${tag:3:2})
sha256sum "$mod" "out/$tag-$name.syx"
