// digi-euclid: ground truth for the pitch port (tools/pitch_ref.py, src/pitch.c), from PV's own
// pv.wtf code: SCALES, getRotatedScale, getScaleIntervals, Quantizer, the SR object (tick,
// getPitch, _getStandardPitch, _getContourPitch, _updateContourPitch) and the standalone
// contour helpers (generateIntervalProbs, mapNumberToInterval, bitsToNormalized,
// createShiftRegister/tickShiftRegisterState, createContourSR, tickContourSR), all verbatim.
//
// Substitutions (nothing else is changed):
//  - Math.random is a seeded mulberry32, so a run is reproducible. In the extracted code it is
//    only read by the register (initial bits, and the new bit when 0 < probability < 1); every
//    vector records the bit each tick shifted in, so the ports replay the register exactly and
//    do not depend on this generator.
//  - The per-beat pipeline is scheduleNote's pitch part, reduced to what decides the note:
//    the anchor rule (reset currentPitch at beatInCycle 0 when cycleIndex % anchorBeats == 0,
//    with cycleIndex = floor(beat / cycleLength), as when a mutation mode is on), SR.tick,
//    then SR.getPitch(sr, q, deltas). deltas are a mutation's pitch deltas reduced to the
//    ones that change the formula (invert, stretchDegrees); baseNote/fifths/modalShift deltas
//    only add to the quantizer's own fields, rangeMultiplier is always 1 in pv.wtf, and
//    displace (octave shifts on a morph sub-pattern) is not ported.
// delta and rho are on the 17-step grid (k/8, k = -8..8) the integer port tabulates.
let mseed = 0x9e3779b9;
Math.random = function () {
	mseed = (mseed + 0x6D2B79F5) >>> 0;
	let t = mseed;
	t = Math.imul(t ^ (t >>> 15), t | 1);
	t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
	return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
let seed = 4242;
function rnd(n) { seed = (seed * 1103515245 + 12345) >>> 0; return (seed >>> 8) % n; }
function pick(a) { return a[rnd(a.length)]; }

const SCALE_LIST = ['chromatic', 'major', 'harmonic-min', 'melodic-min', 'pentatonic', 'blues', 'whole-tone', 'diminished'];
const WINDOWS = ['wrap', 'fold', 'clamp'];
const BASES = [24, 36, 48, 60, 72];
const PROBS = [0, 0.03, 0.25, 0.5, 0.5, 0.75, 0.97, 1, 1];
const grid = k => (k - 8) / 8;
const bitsInt = (bits, n) => { let v = 0; for (let i = 0; i < n; i++) v += bits[i] * 2 ** i; return v; };
function randRange(sl) {  // semitones; PV's UI uses 12..48, the code takes any
	const r = rnd(4) ? 12 * (1 + rnd(4)) : 1 + rnd(48);
	return Math.floor((r / 12) * sl) >= 1 ? r : 12;   // the contour loops forever on 0 degrees
}
function randQ() {
	const scale = pick(SCALE_LIST);
	return { baseNote: pick(BASES), rootNote: rnd(12), scale, modalShift: rnd(4) ? rnd(12) : rnd(25) - 12,
		circleOfFifths: rnd(13) - 6, range: randRange(SCALES[scale].length) };
}
function randDeltas() {
	if (rnd(3)) return null;
	return { invert: rnd(2) === 1, stretchDegrees: rnd(3) ? rnd(15) - 7 : 0 };
}
const qOut = q => [SCALE_LIST.indexOf(q.scale), q.rootNote, q.baseNote, q.modalShift, q.circleOfFifths, q.range];
const dOut = d => d ? [d.invert ? 1 : 0, d.stretchDegrees] : [0, 0];

const out = { probs: [], interval: [], absolute: [], contour: [], legacy: [] };

// 1. generateIntervalProbs on the grid, and mapNumberToInterval(bitsToNormalized) for every value
for (let di = 0; di <= 16; di++) for (let ri = 0; ri <= 16; ri++) {
	const p = generateIntervalProbs(grid(di), grid(ri));
	out.probs.push([di, ri, ['-4', '-3', '-2', '-1', '0', '1', '2', '3', '4'].map(k => p[k])]);
	for (let nb = 1; nb <= 6; nb++) {
		let s = '';
		for (let v = 0; v < 2 ** nb; v++) {
			const bits = []; for (let i = 0; i < nb; i++) bits.push((v >> i) & 1);
			s += mapNumberToInterval(bitsToNormalized(bits, nb), p) + 4;
		}
		out.interval.push([di, ri, nb, s]);
	}
}

// 2. absolute mode: SR.getPitch on random registers and quantizers
for (let j = 0; j < 6000; j++) {
	const q = randQ(), d = randDeltas();
	const length = j < 300 ? 25 + rnd(8) : 1 + rnd(32);
	const sr = { bits: Array.from({length: 32}, () => rnd(2)), length, mode: 'absolute', tickIndex: 0 };
	if (rnd(8) === 0) sr.bits.fill(rnd(2), 0, length);       // the extremes
	out.absolute.push([...qOut(q), length, ...dOut(d), bitsInt(sr.bits, 32), SR.getPitch(sr, q, d)]);
}

// 3. intervals mode: sequences of beats through scheduleNote's pitch steps
for (let j = 0; j < 700; j++) {
	const q = randQ(), d = randDeltas();
	const di = rnd(17), ri = rnd(4) ? rnd(17) : 8;
	const sr = { bits: [], tickIndex: 0, length: 1 + rnd(32), probability: pick(PROBS), mode: 'intervals',
		currentPitch: 0, delta: grid(di), rho: grid(ri), intervalBits: rnd(3) ? 6 : 1 + rnd(6),
		intervalProbs: generateIntervalProbs(grid(di), grid(ri)), windowMode: pick(WINDOWS),
		anchorBeats: rnd(2) ? 0 : 1 + rnd(8), beatCounter: 0 };
	SR.init(sr);
	const bits0 = bitsInt(sr.bits, 32), cycle = 1 + rnd(16), beats = 48 + rnd(17);
	let newBits = '';
	const notes = [];
	for (let beat = 0; beat < beats; beat++) {
		if (sr.anchorBeats > 0 && beat % cycle === 0 && Math.floor(beat / cycle) % sr.anchorBeats === 0) sr.currentPitch = 0;
		newBits += SR.tick(sr, q);
		notes.push(SR.getPitch(sr, q, d));
	}
	out.contour.push({ q: qOut(q), d: dOut(d), length: sr.length, prob: sr.probability, delta: di, rho: ri,
		ibits: sr.intervalBits, window: WINDOWS.indexOf(sr.windowMode), anchor: sr.anchorBeats, cycle,
		bits0, newBits, notes: notes.join(' ') });
}

// 4. the standalone helpers: createContourSR + tickContourSR (not called by the sequencer)
for (let j = 0; j < 300; j++) {
	const q = randQ(), di = rnd(17);
	const csr = createContourSR({ length: 1 + rnd(32), delta: grid(di), windowMode: pick(WINDOWS),
		anchorBeats: rnd(2) ? 0 : 1 + rnd(8), intervalBits: 1 + rnd(6) });
	csr.probability = pick(PROBS);
	Object.assign(csr, { baseNote: q.baseNote, rootNote: q.rootNote, scale: q.scale, modalShift: q.modalShift,
		circleOfFifths: q.circleOfFifths, range: q.range });
	const bits0 = bitsInt(csr.bits, 32);
	let newBits = '';
	const notes = [];
	for (let t = 0; t < 48; t++) {
		const r = tickContourSR(csr, SCALES);
		newBits += r.newBit;
		notes.push(r.midiNote);
	}
	out.legacy.push({ q: qOut(q), length: csr.srLength, prob: csr.probability, delta: di, ibits: csr.intervalBits,
		window: WINDOWS.indexOf(csr.windowMode), anchor: csr.anchorBeats, bits0, newBits, notes: notes.join(' ') });
}

console.log(JSON.stringify({ source: 'pv.wtf euclidean-sequencer pitch code (fetched 2026-10-04), Math.random seeded; ' +
	'tests/gen_pvwtf_pitch_vectors.sh + tests/pvwtf_pitch_harness.js',
	fields: { q: 'scale(index in scales) root base modal fifths range(semitones)', d: 'invert stretchDegrees',
		absolute: 'q..., length, invert, stretch, bits(bit 0 newest), note',
		bits: 'bit i = bits[i], 0 newest; newBits = the bit each tick shifted in' },
	scales: SCALE_LIST, windows: WINDOWS, ...out }));
