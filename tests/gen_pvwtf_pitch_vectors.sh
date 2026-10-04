#!/usr/bin/env bash
# Regenerate tests/pvwtf_pitch_vectors.json from PV's pitch code on pv.wtf (scales, Quantizer,
# the SR object, the contour helpers), run by tests/pvwtf_pitch_harness.js; then regenerate
# src/pitch_table.h (generateIntervalProbs on the 17x17 delta/rho grid) and check both ports.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
curl -sSfL -A 'Mozilla/5.0' https://pv.wtf/playground/euclidean-sequencer -o "$tmp/page.html"
python3 - "$tmp" <<'PY'
import re, sys
d = sys.argv[1]
js = max(re.findall(r'<script[^>]*>(.*?)</script>', open(d + '/page.html').read(), re.S), key=len)

def block(head):
    """The declaration starting at `head`, through its matching closing brace."""
    s = js.index(head)
    i = js.index('{', s) if head.startswith('const') else js.index(') {', s) + 2  # skip `= {}` defaults
    depth = 0
    for j in range(i, len(js)):
        depth += {'{': 1, '}': -1}.get(js[j], 0)
        if depth == 0:
            return js[s:j + 1] + (';' if head.startswith('const') else '') + '\n'

lib = 'const SHIFT_REGISTER_MAX_BITS = 32;\n'
for h in ('function createShiftRegister(', 'function tickShiftRegisterState(', 'function createContourSR(',
          'function generateIntervalProbs(', 'function mapNumberToInterval(', 'function bitsToNormalized(',
          'function tickContourSR(', 'function getRotatedScale(', 'const SCALES = {', 'const NOTE_NAMES',
          'const MODE_NAMES = {', 'function noteNameFromMidi(', 'function getScaleIntervals(',
          'const Quantizer = {', 'const SR = {'):
    lib += js[js.index(h):js.index('\n', js.index(h)) + 1] if h == 'const NOTE_NAMES' else block(h)
open(d + '/vec.js', 'w').write(lib + open('tests/pvwtf_pitch_harness.js').read())
PY
node "$tmp/vec.js" > tests/pvwtf_pitch_vectors.json
python3 tools/pitch_ref.py --write-table
python3 tools/pitch_ref.py
