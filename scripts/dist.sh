#!/usr/bin/env bash
# What a release distributes, after make release: out/dist/ with the five mods' .elemod files and
# the core they need (core-dn1 4.0-pv1, our fork of elekloader's 4.0: docs/findings/menukey.md),
# SHA256SUMS, NOTES.md (the OS and the core they are built against) and the resource report
# (RESOURCES.md, resources.json: tools/resources.py). Only .elemod files:
# never a .syx, .bin or anything else built from the stock OS (AGENTS.md, rule 1).
set -euo pipefail
cd "$(dirname "$0")/.."
ver=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["version"])')
read -r _ commit core coresum < <(grep -E '^core [0-9a-f]{40} [0-9][0-9a-z.-]* [0-9a-f]{64}$' scripts/fetch-refs.sh)
read -r _ _ _ seqsum _ seqver < <(grep -E '^core [0-9a-f]{40} .* seq-events ' scripts/fetch-refs.sh)
os=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["os"])')
rm -rf out/dist && mkdir -p out/dist
for m in pvbase pvturing pveuclid pvpunch pvperform; do cp "out/$m-$ver.elemod" out/dist/; done
cp "out/core-$core-os1.44.elemod" out/dist/     # the fork: upstream has no core_menu_show
(cd out/dist && sha256sum *.elemod > SHA256SUMS)
# memory, stack and (after make load) load per mod: modwerk's resource fields
python3 tools/resources.py out/dist > /dev/null
cat > out/dist/NOTES.md <<EOF
pv $ver: pvbase, pveuclid (EUCLID SEQ), pvturing (TURING MACHINE), pvpunch (PUNCH FX) and
pvperform (PERFORM)
for the Digitone mk1 and Digitone Keys, OS $os only (elekloader refuses another OS).

Built and tested against **core-dn1 $core** and **seq-events $seqver**. core-dn1 $core is
our fork of elekloader's 4.0, included here: 4.0 plus two calls that let pvbase open the Mod
Menu (FUNC+TRIG twice), nothing of 4.0 changed (commit
[\`${commit:0:7}\`](https://github.com/Dracyr/elekloader/tree/$commit), branch pv/core-menu-show).
seq-events is elekloader's (upstream f0b008a). Their sha256: \`$coresum\` and \`$seqsum\`.
Install this core and seq-events, then pvbase, then any of pveuclid, pvturing, pvpunch and
pvperform.

\`\`\`
$(cat out/dist/SHA256SUMS)
\`\`\`

$(cat out/dist/RESOURCES.md)
EOF
ls out/dist
