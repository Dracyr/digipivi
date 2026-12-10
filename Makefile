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
	python3 tools/test_turpd.py
	python3 tools/test_punch.py
	python3 tools/test_perform.py
	python3 tools/test_remote.py
	python3 tools/test_awaits.py

# every mod on core-dn1 5.4, out/dn144-release.syx (dulcarnon, bactmacro) and
# out/dn144-prerelease.syx (+ pvpunch, pvperform), and out/dist/: what a release of that kind
# publishes (scripts/publish-release.sh)
release prerelease:
	scripts/build-release.sh $@

# the emulator suite on the release image: goldens (tests/golden), model checks, cost ceilings, ~3 min
emu:
	scripts/emu-suite.sh

# the same after a bigger change: strict boot, timed run (render margin), cost table, load
emu-full:
	scripts/emu-suite.sh --full && $(MAKE) load

# each mod's share of the CPU on digiemu's cycle model (~30 min) -> out/load.json, and pvperform's
# worst case (every voice sounding) -> out/load-perform.json, for tools/resources.py, and the same
# list on the factory pattern's voices -> out/load-perform-pattern.json; needs make emu's booted
# work folder
load:
	DNOS=1.44 ref/digiemumac/.venv/bin/python tools/loadprobe.py out/check-emu-pv/work/build/dn1-* \
	  tests/cost-s1.keys --json out/load.json
	DNOS=1.44 ref/digiemumac/.venv/bin/python tools/loadprobe.py out/check-emu-pv/work/build/dn1-* \
	  tests/cost-perform-voices.keys --json out/load-perform.json
	DNOS=1.44 ref/digiemumac/.venv/bin/python tools/loadprobe.py out/check-emu-pv/work/build/dn1-* \
	  tests/cost-perform.keys --json out/load-perform-pattern.json

.PHONY: smoke test release prerelease emu emu-full load
