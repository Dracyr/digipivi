# CI on the Forgejo runner

Plan: docs/plans/ci.md. The runner: `microvm` (x86_64, 4 vCPU, 16 GB), Dagger
0.21.9.

- **[V] Goldens replay the same on x86_64.** All 11 goldens and 9 model checks
  pass on the runner (task #1, 2026-10-06) and under Rosetta
  (`emu --platform=linux/amd64`, the same day), on build dn1-1b02e46ab6. The
  goldens were recorded on ARM64.
- **[V] The release builds byte for byte as on the Mac**: the four `.elemod`
  files and the `.syx`, in the container (arm64) and on the runner.
- **[D] Time, cold cache: 15m10s** for `pr` (toolchain, packages, refs and the
  patched Unicorn included). On the runner `emu` boots in ~2m10s and the goldens
  take ~2m40s at `EMU_JOBS=2`. A warm run is unmeasured.
- **[D] Disk.** The first run (Dagger just bumped from 0.20.7) failed in apt:
  no space in the engine's 30 GB volume (25 GB used, at the 27 GB
  `maxUsedSpace`). A re-run passed. Watch it after the next engine bump.
- **[D] Log masking.** Forgejo masks secret values in logs; one secret here is
  `pv`, so the logs read `***base`, `***euclid`.
