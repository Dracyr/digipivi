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

# the emulator suite on the release build: goldens (tests/golden) and model checks
emu:
	scripts/emu-suite.sh

.PHONY: smoke test emu
