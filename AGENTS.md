# digipivi: notes for agents

A Euclidean-sequencer mod for the Elektron Digitakt mk1 (then the Digitone
mk1), built as an elekloader format-2 mod on top of `core`.

## Rules (non-negotiable)

1. **Never commit Elektron firmware** or anything derived from it: no `.syx`,
   `.bin`, extracted sections, snapshots, `.elemod` builds. `firmware/` and
   `out/` are gitignored; check `git status` anyway. **Distribute only
   `.elemod` files** (they carry our bytes, hook fragments and hashes), and
   only through CI (`out/dist` of `make release`/`make prerelease`: releases,
   `main`'s artifacts); never a
   `.syx` or `.bin`.
2. **Never flash anything.** We produce `.elemod` files and build
   instructions. PV decides what goes on hardware.
3. **Main OS only.** Never touch the bootloader, bootstrap or updater.
4. **Verify in an emulator before handing over**: a boot to the main screen,
   the feature exercised, and panel PNGs as evidence (`emu.fwcheck`).
5. **Tag findings** in `docs/findings/`: **[V]** verified (two independent
   checks), **[D]** read once, **[O]** open.
6. **Commit messages** follow `docs/commit-messages.md`: imperative
   subject of 50 characters or fewer, no prefix, a body saying why; fold
   fixes into the commit they fix.

## Style

TigerStyle, applied to C on the ColdFire: `docs/tiger-style.md`. In
short: static allocation sized to the hardware, a named bound on every loop,
no recursion, one writer per shared word, `PV_ASSERT` on invariants, limits
(stack, cost, RAM) that fail the build; compute in the tick what hooks read
many times; one source of truth per value.

## Targets

| unit | OS (PV's units are up to date) | core |
|---|---|---|
| Digitakt mk1 | 1.54 | `core-2.1-os1.54.elemod` |
| Digitone mk1 | 1.44 | **core-dn1 5.4 and seq-events 0.1**, elekloader's (ec10b58): `out/core-5.4-os1.44.elemod`, `out/seq-events-0.1-os1.44.elemod`; releases ship our mods only. `EMU_SET=fork` alone builds on 5.4-pv1, our fork of 5.4 (+ `core_menu_show`/`core_menu_shown`, nothing else: branch `pv/core-menu-show` on github.com/Dracyr/elekloader, docs/findings/menukey.md), where dulcarnon opens the Mod Menu with FUNC+TRIG. core-dn1 gives the key-LED frame (`ev_key_leds`), each audio block's sound parameters (`ev_render_params`), variable-size project data (`CORE_PROJDATA_VARIABLE`, 4.2) and the firmware's locations as exports (`fw_fillrect`, `fw_textbox`, `fw_pattern`, `fw_transport`, libgcc's shifts, ...: elekloader's `digitone-mk1/core3.h`, which `src/base/pv.h` includes); seq-events the step fire as events (`digitone-mk1/seq.h`). The mods need core-dn1 3.3 (`pvpunch`, `pvremote`, `bactmacro`) or 4.2 (`dulcarnon`, `pvperform`, for `CORE_PROJDATA_VARIABLE`), and seq-events. `scripts/fetch-refs.sh` builds the cores into `out/` from a worktree of `ref/elekloader` and checks their hashes |

Mods are pinned to one OS by hash; elekloader refuses a mismatch.

The sequencer: three mods, 0.13 (continuing leuclid 0.9's numbering;
docs/plans/split.md, docs/findings/split.md), each standalone, none
declaring a table (TELOS's store refuses a mod that does: E7), each with its
Mod Menu entries. Every one loads from TELOS's store on a build with
seq-events flashed.

- `mods/dulcarnon` (EUCLID SEQ and TURING MACHINE), on seq-events' step
  fire (its events: generators, then effects, every track; its step clocks
  `sq_clock` and the pattern's facts `sq_track_info`, `sq_stored`:
  docs/plans/upstream.md) and core-dn1's key LEDs:
  - the SEQUENCER page frame (`seqpage.c`; section keys: open one green,
    the others blue; a turned knob's full name and value in the title bar,
    as stock's `Frequency=105.50`: docs/findings/seqpage.md, "The parameter
    popup");
  - the Mod Menu's key (`base.c`): on 5.4-pv1, FUNC+TRIG twice (over
    stock's SOUND menu, back with FUNC+TRIG again; a track key held alone
    opens nothing): docs/findings/menukey.md; on another core (its
    `core_menu_show` a weak import that resolves to `core_zero`: `PV_HAVE`)
    a held track key opens it, as core has it;
  - the rhythm (`euclid.c`, `sec_euclid.c`), `src/rhythm/rhythm.c`: pv.wtf-style
    parts (splits in the UI, layers in BOOL), SPLT1-4/BOOL1-4, sources
    EUC/SR/TRK (SPLT1 by default), DENS in pulses, CLUS, freeze, firing trigs
    blue and silenced ones dark; EUCLID and SPLIT sections;
  - the register (`shift.c`, `sec_turing.c`): a live Turing-style register and its
    melody, `src/turing/turing.c`: PTCH OFF/TUR/WALK/TUR+/WALK+ (TUR, WALK: a rhythm's
  trigs, or every trig on a track with none; +: every trig), WALK back to
  the root as the pattern restarts (master length; INF never), in the
  keyboard's key (SCALE, ROOT; NOTE the octave), RNGE up from the root or below it
  (-5..5, 1/2; 0 the root only; default 1; WIN FOLD by default); WALK's SPRD and DIR
  (our own interval table, even per knob step) drawn as a ladder in column
  D/H; one section, SHIFT REG (KILL).
- `mods/pvpunch` (PUNCH FX): 16 performance effects on the trig keys,
  `src/punch/punch.c`, a pipeline over what each fire reads and plays (repeat,
  fragment, reverse, half-time; gate, thin, thicken, force conditions;
  octaves, Camelot, scale swap; harmonize, velocity ramp, dub throw, FM
  shock), held or latched, on the tracks of one mask (FUNC + T1-T4, MIDI for
  the MIDI tracks; one per project, saved) or of T1-T4 held; FX mode, its own
  screen (the 8 tracks, the quantize, a legend of the 16 effects, the
  running ones inverted) and T1-T4/MIDI LEDs, no page section; a page
  key peeks at its stock page, FUNC+TRIG leaves FX mode
  with the latches playing on (an FX tag).
  Wraps the rhythm and the register: docs/findings/punch.md.
- `mods/pvperform` (PERFORM): 8 macros and scenes over the synth tracks'
  sound parameters and the global FX, `src/perform/perform.c`, applied every audio
  block (never written to the kit); its own page: macros A-H with setup
  (stock's MODULATION SETUP layout, a destination list by name), 16 scenes
  on the trig keys, each a value for any macro (hold a trig, turn A-H;
  LEVEL fades from the knobs, the base, to the scene on B; JUMP/DROP),
  project data 'PVPF' (up to 212 bytes, `CORE_PROJDATA_VARIABLE`, bit-packed:
  56 bytes empty, all of it always fits). docs/findings/perform.md.

Beside them, a tool: `mods/pvremote` (REMOTE): the panel's raw messages out of MIDI OUT
as SysEx, for digiemu to play the emulated unit from the real one (MIRROR, or REMOTE: the
unit ignores its own keys until MIDI+BANK), `src/remote/remote.c`; digiemu's side is the
`panel-remote` branch of ref/digiemumac. docs/findings/remote.md.

Beside them, `mods/bactmacro` (BACT MACROS: BC and AT of tracks 1-4 as 8
macros). A release (`make release`, the shop's too) is dulcarnon and
bactmacro; a prerelease (`make prerelease`) adds pvpunch and pvperform.

What they share is `src/base/pv.h` (constants, the transport, the active
track) and `src/base/overlay.h` (stock's popups over a mod page: a copy per
mod, as a shared global would clash between mods). A key script's
`include tests/_menu.keys` holds a track key instead where FUNC+TRIG twice
opens nothing (`tools/keyscript.py`, `menu_by_keys`). `tests/harness/live.c` is a
facade with leuclid 0.9's API over the two engines, for the host tests. The
0.9 history: docs/findings/seqpage08.md, seqpage09.md, plocks.md.

## Setup

```bash
# cross compiler: devenv (Mac or Linux; `devenv shell`, or direnv), or on Debian/Ubuntu:
apt install binutils-m68k-linux-gnu gcc-m68k-linux-gnu
# references (not vendored) into ./ref, the stock OS from elektron.se into ./firmware,
# the Digitone cores into ./out (needs the cross compiler)
scripts/fetch-refs.sh
# digiemu (irpina/digiemu >= 0.4.1, cloned as ref/digiemumac): its patched Unicorn, a few minutes
(cd ref/digiemumac && uv sync && bash tools/install-patched-unicorn.sh)
```

## Build and test

```bash
python3 tools/euclid_ref.py   # the generator's tests (no firmware needed)
make smoke                    # Phase 0: core + hello-marker, booted in digiemu vs stock
make test                     # every host test (generators, parts, live engine, pitch, punch, perform), built
                              # with $CC (default cc); ColdFire size checks with the cross compiler
make release     # every mod once on core 5.4, two images: dulcarnon + bactmacro -> out/dn144-release.syx,
make prerelease  # + pvpunch + pvperform -> out/dn144-prerelease.syx; out/dist/: what that kind publishes
                 # one mod: TARGET=dn1 scripts/build-mod.sh NAME [deps]
make emu      # the emulator suite on the prerelease image: goldens + model checks + cost ceilings + ABI
              # (tests/cost-s1.ceil), ~4 min (~2.5 booted)
EMU_SET=punch make emu        # one set: pv (the prerelease; default), release, fork (FUNC+TRIG on 5.4-pv1),
                              # punch, perform, remote, macro (each mod alone)
make emu-full # after a bigger change, before handing over: + strict boot, timed run, cost table, load
make load     # each mod's CPU share on digiemu's cycle model, pvperform's worst case too (~25 min; releases run it)
scripts/emu-suite.sh --golden-only euclid split    # some features only
scripts/emu-suite.sh --update [names]              # a changed feature: record its golden, review its PNGs
```

CI (Forgejo, `.forgejo/workflows/`) runs the same targets in a Dagger module
(`dagger/README.md`): `dagger call pr --src=.` locally, on every pull
request and push to `main`. The emulator suite is three scripts both use:
`scripts/emu-build.sh SET` (the image), `scripts/emu-boot.sh` (fwcheck's boot,
cached in CI by the image's bytes), `scripts/emu-check.sh SET NAME` (one check,
its result in `out/emu-results/`; `--list SET` the set's checks), and
`tools/emu-report.py` prints the results as a test runner does; a push to `main` uploads the mods' `.elemod` files
as an artifact (30 days). A tag `v<version>` runs the checks, then publishes
`make release`'s out/dist on Forgejo and the GitHub mirror (the shop reads it;
secret `MIRROR_GITHUB_TOKEN`); `v<version>-pre<n>` `make prerelease`'s, marked a
prerelease (`scripts/publish-release.sh`).

Tests run on the release build only (no test builds). A key script presets
the engine with `set T NAME V` / `setpart T K NAME V` lines (the mod's own
setters, called on the emulated CPU: `tools/keyscript.py`; `call FN ARGS` any
function, `mem SYM OFF N V` a variable) and can `include` another. **Goldens** (`tests/golden/NAME.keys`, one per feature,
written as what a user does; `tools/golden.py`): per snap the screen, the
key LEDs and the steps fired with their notes, against
`tests/golden/NAME/golden.json` (its PNGs are for review). Start a story
with `include tests/golden/_open.keys` (a fixed seed: the first ON
otherwise takes one from a hardware counter, which moves with the code's
timing). **Scripts wait on state, not time** (`tools/awaits.py`): after an
input, `await screen` (it changed, then held still 250 ms), `await leds`,
`await still` (nothing changed for 250 ms: a key that shows nothing),
`await hold` (the firmware's hold repeat: the Mod Menu, a grid: stories move
through it with RIGHT, a tile each, stopping at the last), `await mem SYM OP V`
(RAM at a map symbol, e.g. `dulcarnon:open_`, `sw_shown`, or `fw:title`, the
stock header's title timer), `await fire T [S]`, `await ticks N`; each fails
the run after 5 s, saying what it saw. Key lines have no after-time (each
key is waited for at the UI's dispatch). While the sequencer plays, wait in
steps (`steps N`), not milliseconds (our page redraws every step: no
screen await holds still): golden.py keeps events and snaps mid-step and
warns when one could land on either side of a step. A turn takes its
own time (the knob guard), not steps: turn knobs stopped where the fires
between snaps matter (melody). A `wait` stays only
where time is the point (a measured stretch), with a comment saying so.
Input is deterministic:
`tools/keyscript.py` feeds only when the CPU would take the UART's
interrupt, delivers a turn a detent at a time outside the firmware's knob
guard, and fails the run if a detent or key is not delivered
(docs/findings/quality.md, "Why emulator input was flaky"; "Awaits"); a value can
also go in place with a `set` line (skipped when its engine is not
installed). Goldens must replay the same with
`DIGIEMU_EXACT=1` (docs/findings/split.md).

`make release` also bounds each entry point's stack (`tools/stackcheck.py`, from gcc's call
graphs: budgets in `tests/stack.budget`, indirect calls resolved in `tests/stack.calls`; a new
one fails until listed), and writes the resource report modwerk asks for
(`tools/resources.py`: memory, stack, load).

`scripts/build-mod.sh` runs `tools/ucbug.py`: it refuses code that Unicorn's
ARM64 JIT (digiemu on a Mac, stock Unicorn too) dies on with SIGILL, a `subx`
borrowing from a constant, which gcc makes of `((u64)1 << n) - 1`. Use
`gen_low(n)` (`src/rhythm/pattern.h`) for such masks.

Emulator: sessions run in parallel (`make emu` runs 8; a session takes ~1.5
cores and only reads its work folder). Our tools run digiemu with
`fast_idle` (an idle spin ends the step, as digiemu's own window runs:
~2.7x faster, the same fires and screens; `DIGIEMU_EXACT=1` for digiemu's
exact default, tools/snapcompare.py). A mod must leave idle UI ticks cheap,
or fwcheck's first-boot settle (which skips idle time) runs out of budget
(docs/findings/plocks.md, "Idle cost").

Emulator tools (DNOS=1.44, a settled fwcheck work folder; scripts as
`tools/keyscript.py`): `tools/golden.py`, `tools/livecheck.py` (every step
of a track vs the model of the engine's settings read from RAM, plus notes),
`tools/srcheck.py --pitch` (the register's rhythm and melody vs the model;
the quantizer read from RAM per note), `tools/freezecheck.py`, `tools/punchcheck.py`
(each effect, fire by fire, synth and MIDI tracks, vs `src/punch/punch.c`), `tools/performcheck.py`
(audio blocks, every voice's and the FX's words, vs `src/perform/perform.c`),
`tools/costprobe.py` (executed bytes per call of the mod's entry points, against
`tests/cost-s1.ceil`, `tests/cost-fires.ceil`, `tests/cost-perform.ceil`), `tools/loadprobe.py` (each mod's share of core cycles), `tools/abicheck.py`
(each patch site keeps the registers, SR and stack its caller relies on), `tools/ledsnap.py`,
`tools/kbdtable.py` (the firmware's keyboard scales vs the mod's copy); livecheck
and srcheck take `--png DIR`, `tools/runkeys.py` writes PNGs for the rest. Note: `ref/digiemumac`
resolves to a path outside the repo, so pass fwcheck absolute paths (a
relative `../../out` lands elsewhere).

`make smoke` writes `out/dt154-hello.syx` and `out/check-hello/`, whose
`compare/` holds the screens that differ from stock as PNGs.
