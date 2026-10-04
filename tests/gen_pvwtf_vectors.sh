#!/usr/bin/env bash
# Regenerate tests/pvwtf_vectors.json from PV's own sequencer code on pv.wtf: its rhythm
# functions, with euclideanRhythm swapped for the DN2 rule (tests/pvwtf_harness.js).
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
end = js.index('\n}\n', m) + 3          # the end of oneDimensionalMorphRhythm
open(d + '/vec.js', 'w').write(js[start:end] + '\n' + open('tests/pvwtf_harness.js').read())
PY
node "$tmp/vec.js" > tests/pvwtf_vectors.json
python3 tools/gen_ref.py
