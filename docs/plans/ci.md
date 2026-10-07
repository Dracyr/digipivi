# Plan: CI on Forgejo, through a Dagger module

Status: plan (2026-10-06). PV: Dagger + Forgejo as in oreades and shelves;
runs on pull requests and on pushes to `main`. Releases publish the mods'
`.elemod` files, never a `.syx` (rule 1, amended: see "Releases").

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

- **Only `.elemod` files leave the engine**, and only through `mods`: the
  release, and `main`'s run artifact (30 days, to try a build before tagging). elekloader's format carries the author's bytes, hook fragments
  under 8 bytes and stock-byte hashes (its README), and its own releases ship
  `.elemod` files; the `.syx` is the stock OS patched and never leaves. No
  artifact upload: a failure reports text (the golden diff and log tails, as
  `make emu` prints them); screens stay in the engine.
- **The same toolchain as the Mac.** gcc from the devenv.lock nixpkgs, not
  Debian's (older: different code, sizes, maybe timing).
- **CI runs the Makefile.** The module sets up the machine and calls `make`
  targets and scripts; it holds no test logic. A check that matters runs the
  same way locally.
- **Cache only what a hash pins.** Layers order the work so source changes
  rebuild only what follows them (oreades' stale-beams lesson). No cache
  volumes: the downloads sit in a layer keyed by `fetch-refs.sh`, which
  pins every commit and file hash.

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
   changes.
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

## Releases

A tag `v<version>` (it must match `mods/pvbase/mod.json`) runs
`.forgejo/workflows/release.yml`: `dagger call publish` runs `pr`, then
`scripts/dist.sh` and `scripts/publish-release.sh`. The release holds the three
mods' `.elemod` files and `SHA256SUMS`; its notes name the OS and the core the
mods are built against (core-dn1 2.2, elekloader 6f378ce, with the core's
sha256), read from `fetch-refs.sh`. The core itself is not attached: users
build or fetch it. `publish-release.sh` refuses any other file. The token is
the workflow's own (`secrets.GITHUB_TOKEN`).

## Refs

`fetch-refs.sh` pins each clone to the commits above (fetch the commit,
not the head), so CI and a new checkout get what the Mac has. It fetches
only what a build or test uses: digikit, digihealth and the Digitone II OS
were reading references and left it.

## Open questions

- **[V] Golden parity on x86_64**, on the runner and under Rosetta
  (docs/findings/ci.md).
- **[D] Runner time.** 15m10s cold for `pr`; warm unmeasured
  (docs/findings/ci.md). Fine for PRs so far.
- **[O] Elektron's URLs.** Downloads come from `wp-content/uploads/<month>/`;
  a re-upload moves them. The layer hides that until it is evicted or the
  script changes; the download then fails loudly, and the fix is a new
  month in the script.
- **[O] The workflow token.** Whether Forgejo's automatic token may create
  releases is unchecked; if not, a repo secret with a scoped token.

- **[D] The suite as Dagger steps** (PV, 2026-10-07; done: src/dagger/README.md, a step per
  check, the boot cached by image, every set in `pr`, a test-runner report). `make emu` is one `withExec`: its output
  arrives only when the suite ends (and Dagger drops part of it), nothing in it caches, and one
  failure reruns all. Split it: fwcheck's boot to the settled snapshot as one step per image
  (cached by the image's hash), then each golden story, model check, cost and ABI run as its
  own step from that snapshot (parallel, their own logs, cached on image + story + tools), and
  the EMU_SETs as separate pipelines.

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
