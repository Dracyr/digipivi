smoke:
	scripts/smoke.sh

test:
	python3 tools/euclid_ref.py
	python3 tools/gen_ref.py
	python3 tools/test_gen.py
	python3 tools/parts_ref.py
	python3 tools/test_parts.py
	python3 tools/test_live.py
	python3 tools/pitch_ref.py
	python3 tools/test_pitch.py

# the release image: core + pvbase + pvturing + pveuclid -> out/dn144-pv-<version>.syx
release:
	scripts/build-release.sh

# the emulator suite on the release image: goldens (tests/golden) and model checks, ~3 min
emu:
	scripts/emu-suite.sh

# the same after a bigger change: strict boot, timed run (render margin), cost probe
emu-full:
	scripts/emu-suite.sh --full

.PHONY: smoke test release emu emu-full
