// digi-euclid: pv.wtf Rhythm.compute with PV's two DN2 choices (the DN2 Euclid rule;
// positive rotation moves hits later). Fractions are multiples of 1/256 (weights
// of 1/1280) so the integer port can match exactly. Prints JSON vectors.
euclideanRhythm = function (pulses, steps) {
	if (pulses < 0 || steps <= 0 || pulses > steps) return [];
	const r = [];
	for (let i = 0; i < steps; i++) r.push(((i * pulses) % steps) < pulses ? 1 : 0);
	return r;
};
rotatePattern = function (pattern, steps) {
	const n = pattern.length;
	if (!n) return [...pattern];
	return pattern.map((_, i) => pattern[(((i - steps) % n) + n) % n]);
};
const SR = { getSrPattern(sr, len) { const p = []; for (let i = 0; i < len; i++) p.push(sr.bits[(i + sr.tickIndex) % sr.length]); return p; } };
let seed = 777;
function rnd(n) { seed = (seed * 1103515245 + 12345) >>> 0; return (seed >>> 8) % n; }
const LOGIC = ['none', 'and', 'or', 'xor', 'nand', 'nor', 'mask'];
const out = [];
for (let j = 0; j < 1500; j++) {
	const mode = rnd(2) ? 'boolean' : 'locked';
	const L = 1 + rnd(64);
	const sr = { bits: Array.from({length: 32}, () => rnd(2)), tickIndex: 0, length: 1 + rnd(32) };
	sr.tickIndex = rnd(sr.length);
	const parts = [];
	for (let i = 0; i < 4; i++) {
		const forced = {};
		for (let f = rnd(3); f > 0; f--) forced[rnd(L)] = rnd(2) ? 'on' : 'off';
		parts.push({
			enabled: i === 0 || rnd(5) > 0,
			density: (rnd(513) - 256) / 256, length: (rnd(2561) - 1280) / 1280,
			clustering: (rnd(513) - 256) / 256, rotation: rnd(2 * L + 1) - L,
			source: rnd(4) ? 'euclidean' : 'shift-reg', logic: LOGIC[rnd(7)],
			invert: rnd(6) === 0, forcedBeats: forced,
		});
	}
	const r = { parts, globalLength: L, lengthMode: mode, globalDensity: rnd(257) / 256,
		globalClustering: rnd(257) / 256, globalRotation: rnd(2 * L + 1) - L, listenTarget: rnd(4),
		rhythms: [[], [], [], []], outputs: [[], [], [], []] };
	Rhythm.compute(r, sr);
	const total = Rhythm.getBaseTotalLength(r);
	const gates = [];
	for (let b = 0; b < total; b++) gates.push(Rhythm._resolveFromOutputs(r, b));
	out.push({ mode, L, sr: { bits: sr.bits.join(''), tickIndex: sr.tickIndex, length: sr.length },
		parts: parts.map(p => ({ ...p, density: Math.round(p.density * 256), length: Math.round(p.length * 1280),
			clustering: Math.round(p.clustering * 256) })),
		globalDensity: r.globalDensity * 256, globalClustering: r.globalClustering * 256,
		globalRotation: r.globalRotation, listen: r.listenTarget, partLengths: r.partLengths, gates: gates.join('') });
}
console.log(JSON.stringify({ source: 'pv.wtf Rhythm.compute (fetched 2026-10-04) with the DN2 Euclid rule and rotation direction; tests/gen_pvwtf_parts_vectors.sh', vectors: out }));
