smoke:
	scripts/smoke.sh

test:
	python3 tools/euclid_ref.py

.PHONY: smoke test
