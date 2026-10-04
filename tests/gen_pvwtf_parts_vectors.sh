#!/usr/bin/env bash
# Regenerate tests/pvwtf_parts_vectors.json from PV's sequencer on pv.wtf: its rhythm
# functions and Rhythm object, run by tests/pvwtf_parts_harness.js (DN2 Euclid + rotation).
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
curl -sSfL -A 'Mozilla/5.0' https://pv.wtf/playground/euclidean-sequencer -o "$tmp/page.html"
python3 - "$tmp" <<'PY'
import re, sys
d = sys.argv[1]
js = max(re.findall(r'<script[^>]*>(.*?)</script>', open(d + '/page.html').read(), re.S), key=len)
start = js.index('function countMinorityGroups')
m = js.index('function oneDimensionalMorphRhythm')
end = js.index('\n}\n', m) + 3
r0 = js.index('const Rhythm = {'); i = js.index('{', r0); depth = 0
for j in range(i, len(js)):
    depth += {'{': 1, '}': -1}.get(js[j], 0)
    if depth == 0:
        break
lib = js[start:end] + '\nconst NUM_PARTS = 4;\n' + js[r0:j + 1] + ';\n'
open(d + '/vec.js', 'w').write(lib + open('tests/pvwtf_parts_harness.js').read())
PY
node "$tmp/vec.js" > tests/pvwtf_parts_vectors.json
python3 tools/parts_ref.py
