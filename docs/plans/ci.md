# Plan: CI on Forgejo, through a Dagger module

Status: plan (2026-10-06). PV: Dagger + Forgejo as in oreades and shelves;
runs on pull requests and on pushes to `main`. Not about releases: CI never
publishes a build (rule 1).

## Why

Every check runs by hand on PV's Mac today (`make test`, `make release`,
`make emu`). A clean machine has never built this repo, and it could not:
`scripts/fetch-refs.sh` assumes a full clone of elekloader (see "Refs").

## What the survey settled

| claim | evidence |
|---|---|
| The house shape: `dagger.json` at the root (engine v0.20.7, TypeScript SDK, module in `src/dagger/`), one workflow step `dagger call pr --src=.`, no Dockerfile | oreades, shelves: `dagger.json`, `.forgejo/workflows/ci.yml` |
| The runner `microvm`: x86_64, 4 vCPU, 16 GB, 2 jobs at once, Dagger engine sidecar (`docker-container://dagger-engine`), 30 GB engine cache | nixos-config `hosts/pumba/forgejo-runner-vm.nix` |
| The pinned nixpkgs (devenv.lock, 73e728d) has the m68k toolchain cached for x86_64-linux too: binutils 2.46, gcc 16.2.0 | `narinfo` 200 on cache.nixos.org for both store paths |
| A fresh `fetch-refs.sh` breaks: elekloader is cloned `--depth 1` at its head (upstream is past 2.3), then `worktree add 6f378ce` needs a commit the shallow clone lacks | the script; local `ref/elekloader` is a full clone at 6f378ce |
| The refs in use: elekloader 6f378ce, digiemu c1b5735, digikit 76fe843, digihealth 6d2a956 | `git -C ref/* rev-parse` |
| `make emu` takes ~4 min on the M3 Pro with 8 sessions; a session takes ~1.5 cores | `scripts/emu-suite.sh` header. On the runner: unmeasured |

## Doctrine

- **Nothing derived from firmware leaves the engine.** No artifact upload,
  no export, no deploy workflow. A failure reports text: the golden diff and
  log tails, as `make emu` prints them. Screens stay in the engine.
- **The same toolchain as the Mac.** gcc from the devenv.lock nixpkgs, not
  Debian's (older: different code, sizes, maybe timing).
- **CI runs the Makefile.** The module sets up the machine and calls `make`
  targets and scripts; it holds no test logic. A check that matters runs the
  same way locally.
- **Cache only what a hash pins.** Layers order the work so source changes
  rebuild only what follows them (oreades' stale-beams lesson). The one cache
  volume allowed holds downloads checked by sha256 on every use (firmware):
  a stale entry fails the check instead of shipping.

## Container

One Debian bookworm image:

1. apt: `build-essential` (the host gcc the host tests compile with),
   `cmake`, `git`, `curl`, `unzip`, `python3`; `uv` from its release.
   One exec for update and install (oreades' `aptInstall`).
2. The m68k toolchain from a `nixos/nix` stage: `nix build` of the two
   store paths at the pinned nixpkgs, the closure copied into `/nix/store`
   of the Debian image (store paths run anywhere), its `bin` on `PATH`,
   `ELEKLOADER_CROSS=m68k-unknown-linux-gnu-`. Debian, not NixOS, as the
   base: uv's Python and the Unicorn wheel expect an FHS loader.
3. Refs and firmware: `scripts/fetch-refs.sh` alone copied in and run,
   before the source, so the layer holds until the script (its pins)
   changes. Firmware in a cache volume, checked by the script's sha256 lines.
4. digiemu: `uv sync` and `install-patched-unicorn.sh` (a few minutes once;
   cached with the digiemu pin).
5. The source last.

## Functions

| function | runs | needs |
|---|---|---|
| `test` | `make test`, with the cross size checks | 1, 2, 5 |
| `release` | `make release`, its hashes printed | all but 4 |
| `emu` | `make emu` with `EMU_JOBS=$(( $(nproc) * 2 / 3 ))` | all |
| `pr` | the three, `test` first (fast failure) | |

Each takes `--platform` (default the engine's own). Locally the engine runs
linux/arm64; `--platform=linux/amd64` runs the runner's architecture under
OrbStack's Rosetta, slowly. A golden that differs only there may be Rosetta's;
the runner decides.

`make smoke` (Digitakt phase 0) and `make emu-full` stay out: emu-full's
timed run measures the render margin, meaningless on a shared VM. Exact
replay (`DIGIEMU_EXACT=1`, ~2.7x slower) stays a Mac check for now.

## Workflow

`.forgejo/workflows/ci.yml`, oreades' copy: `on: pull_request` and
`push: branches: [main]`, `runs-on: microvm`, `actions/checkout@v4`
(the runner has no node24), `dagger call --progress=plain pr --src=.`.
A concurrency group per ref cancels a superseded run. The repo needs Actions
enabled in its Forgejo settings. No secrets: every download is public.

## Refs

`fetch-refs.sh` pins each clone to the commits above (fetch the commit,
not the head), so CI and a new checkout get what the Mac has. digikit and
digihealth are reference reading only; the build does not use them, but the
script fetches them anyway: one path, small.

## Open questions

- **[O] Golden parity on x86_64.** Goldens were recorded on ARM64 (Unicorn's
  ARM64 JIT). If x86_64 replays differ, that is a finding for
  `docs/findings/`, not a re-recording: the screens a user sees do not
  depend on the host.
- **[O] Runner time.** Estimate 12-20 min for `emu` at 2 sessions on 4 vCPU,
  more when the runner's second job runs. If too slow for PRs: `emu` on
  `main` only, PRs run `test` and `release`.
- **[O] Elektron's URLs.** Downloads come from `wp-content/uploads/<month>/`;
  a re-upload moves them. The cache volume hides that until it is evicted;
  the sha256 check then fails loudly, and the fix is a new month in the script.

## Build order

1. Pin the refs in `fetch-refs.sh`; check it in an empty clone on the Mac.
2. The Dagger module (`dagger init --sdk=typescript --source=src/dagger`),
   `test` first, then `release`, then `emu`; each run locally (arm64).
3. `emu --platform=linux/amd64` locally: golden parity before the runner.
4. The workflow; a first PR run on `microvm`.
5. Record the runner's time and golden parity in `docs/findings/ci.md`
   (tagged); settle the open questions above.
6. AGENTS.md: a CI line under "Build and test"; the module's README as
   oreades has.
