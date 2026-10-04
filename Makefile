smoke:
	scripts/smoke.sh

test:
	python3 tools/euclid_ref.py
	python3 tools/gen_ref.py
	python3 tools/test_gen.py
	python3 tools/parts_ref.py
	python3 tools/test_parts.py
	python3 tools/test_live.py

.PHONY: smoke test
