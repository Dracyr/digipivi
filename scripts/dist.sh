#!/usr/bin/env bash
# What a release distributes, after make release: out/dist/ with the five mods' .elemod files,
# SHA256SUMS, NOTES.md (the OS and the core they are built against) and the resource report
# (RESOURCES.md, resources.json: tools/resources.py). Only .elemod files:
# never a .syx, .bin or anything else built from the stock OS (AGENTS.md, rule 1).
set -euo pipefail
cd "$(dirname "$0")/.."
ver=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["version"])')
read -r _ commit core coresum < <(grep -E '^core [0-9a-f]{40} ' scripts/fetch-refs.sh)
os=$(python3 -c 'import json; print(json.load(open("mods/pvbase/mod.json"))["os"])')
rm -rf out/dist && mkdir -p out/dist
for m in pvbase pvturing pveuclid pvpunch pvperform; do cp "out/$m-$ver.elemod" out/dist/; done
(cd out/dist && sha256sum *.elemod > SHA256SUMS)
# memory, stack and (after make load) load per mod: modwerk's resource fields
python3 tools/resources.py out/dist > /dev/null
cat > out/dist/NOTES.md <<EOF
pv $ver: pvbase, pveuclid (EUCLID SEQUENCER), pvturing (TURING MACHINE), pvpunch (PUNCH FX) and
pvperform (PERFORM)
for the Digitone mk1 and Digitone Keys, OS $os only (elekloader refuses another OS).

Built against **core-dn1 $core**, from elekloader commit
[\`${commit:0:7}\`](https://github.com/irpina/elekloader/tree/$commit) (not in an elekloader
release): build it with elekloader's SDK at that commit (\`mods/core-dn1\`); its sha256 is
\`$coresum\`. Install core, then pvbase, then any of pveuclid, pvturing, pvpunch and
pvperform.

\`\`\`
$(cat out/dist/SHA256SUMS)
\`\`\`

$(cat out/dist/RESOURCES.md)
EOF
ls out/dist
