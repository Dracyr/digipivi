# Dagger module

CI for digipivi. The module sets up a machine and runs the Makefile; the
checks themselves are `make test`, `make release` and `make emu`. Plan and
reasoning: `docs/plans/ci.md`.

```sh
dagger call test --src=.      # host tests, ~1 min cold
dagger call release --src=.   # the release image's hashes
dagger call emu --src=.       # goldens and model checks, ~4 min on an M3 Pro
dagger call emu --src=. --sets=pv,base,rhythm,pitch,punch,perform --jobs=6   # every set; checks 6 at a time
dagger call pr --src=.        # all three, every set, as CI runs them
dagger call emu --src=. --platform=linux/amd64   # the runner's architecture, under Rosetta
dagger call mods --src=. export --path=out/dist  # the release's .elemod files, SHA256SUMS, notes
```

`publish` (the release workflow) runs `pr`, then makes a Forgejo release of
`mods`; CI uploads `mods` as an artifact of each push to `main`. The `.elemod` files are the only build that leaves the engine; never a
`.syx` (AGENTS.md, rule 1). To look around: `dagger call base terminal`.

From a jj workspace whose `ref` and `firmware` are symlinks, move the links aside
while `dagger call` runs: the upload ignores `ref/**` but not the link `ref`, which
hides the container's refs (docs/findings/punch.md).

## The emulator suite as steps

`emu` builds each set's image (`scripts/emu-build.sh`), boots it once (`scripts/emu-boot.sh`)
in a container that sees only the image, so the boot is cached by the image's bytes, then runs
every check (`scripts/emu-check.sh --list SET`) as its own step, `jobs` at a time, each with its
own log. It ends with one report (`tools/emu-report.py`: a line per check, each failure's log
in a `::group::`, the totals), and fails with it if a check failed. `docs/` and `AGENTS.md` are
not uploaded, so a docs-only change reruns nothing; a source change reruns the build and the
checks, and the boot only if the image's bytes changed. `make emu` runs the same scripts.

## Layers

Debian bookworm, the m68k toolchain copied from a `nixos/nix` stage at
devenv.lock's nixpkgs (the Mac's gcc 16.2; the release builds to the same
bytes), then `scripts/fetch-refs.sh` alone, then digiemu with its patched
Unicorn, then the source. Everything before the source holds until
`fetch-refs.sh` changes, so a source change reruns only the checks.

Debian, not NixOS, as the base: uv's Python and the Unicorn wheel expect an
FHS loader.

## Engine version

v0.21.9 or later. Older engines cannot load TypeScript modules since
OpenTelemetry Go v1.47.0 (2026-10-02, an import cycle,
open-telemetry/opentelemetry-go#9071). The runner's engine is pinned in
nixos-config (`hosts/pumba/forgejo-runner-vm.nix`).
