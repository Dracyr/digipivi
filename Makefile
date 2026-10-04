smoke:
	scripts/smoke.sh

test:
	python3 tools/euclid_ref.py
	python3 tools/gen_ref.py
	python3 tools/test_gen.py

.PHONY: smoke test
