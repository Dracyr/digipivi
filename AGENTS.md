# digi-euclid: notes for agents

A Euclidean-sequencer mod for the Elektron Digitakt mk1 (then the Digitone
mk1), built as an elekloader format-2 mod on top of `core`.

## Rules (non-negotiable)

1. **Never commit Elektron firmware** or anything derived from it: no `.syx`,
   `.bin`, extracted sections, snapshots, `.elemod` builds. `firmware/` and
   `out/` are gitignored; check `git status` anyway.
2. **Never flash anything.** We produce `.elemod` files and build
   instructions. PV decides what goes on hardware.
3. **Main OS only.** Never touch the bootloader, bootstrap or updater.
4. **Verify in an emulator before handing over**: a boot to the main screen,
   the feature exercised, and panel PNGs as evidence (`emu.fwcheck`).
5. **Tag findings** in `docs/findings/`: **[V]** verified (two independent
   checks), **[D]** read once, **[O]** open.

## Targets

| unit | OS (PV's units are up to date) | core |
|---|---|---|
| Digitakt mk1 | 1.54 | `core-2.1-os1.54.elemod` |
| Digitone mk1 | 1.44 | **`core-dn1-2.2-os1.44.elemod`** (elekloader 6f378ce: `out/core-2.2-os1.44.elemod`; not in an elekloader release; upstream is at 2.3). Fallback: `core-dn1-2.0a-os1.44.elemod` (elekloader 0.4.0's built-in core). `scripts/fetch-refs.sh` builds both into `out/` from worktrees of `ref/elekloader` and checks their hashes |

Mods are pinned to one OS by hash; elekloader refuses a mismatch.

Live Euclid: `mods/live-euclid` is leuclid 0.9 for core-dn1 2.2 (project
data, Mod Menu; PV's page layout, NOTE/keyboard key and scale, FIFT, a
saved per-track seed, project data version 2: docs/findings/seqpage08.md;
0.9: MODE SPLT1-4/BOOL1-4, a part source TRK (the track's own trigs) in
place of 0.7's TRIG combine (docs/findings/trig-combine.md), DENS as
hits/pulses, ON as a switch, FUNC + EUCL off freezes the loop into trigs, CLUS as a slider, no track ROT (parts'), the pattern under EUCLID and PART (SPLT bounds, BOOL rows, only the page's part with a baseline), EUCLID E-H = part DENS (FUNC: CLUS; a tap resets), PTCH OFF/TRIG/REPL, KBD root from the
keyboard, stock keys pass through (PAGE with the page open), section-key
LEDs, generated trigs blue, VIEW and the register strip, the arp plays
generated trigs, a live Turing-style register (SR parts diverge from
pv.wtf's loop snapshot): docs/findings/seqpage09.md. 0.6-0.8's
p-lockable DENS/CLU/PART on AMP 3/3 (docs/findings/plocks.md) are dropped
in 0.9; the engine's offsets and locks stay, unused). `python3 scripts/mk-test-mods.py` generates
`mods/live-euclid-c20` (leuclid 0.9-c20 = 0.9's engine and page, unsaved;
core 2.0a, the SOUND-menu opener). The page is a frame (`seqpage.c`) and
section descriptors (`sec_euclid.c`, `sec_turing.c`): split steps 1-2,
docs/findings/split.md.

**The split** (docs/plans/split.md, docs/findings/split.md; steps 1-4):
`mods/pvbase` (the step sites as events, the step clocks, the pattern's
per-track data, the SEQUENCER page frame), `mods/pveuclid`
(the rhythm: `src/euc.c`), `mods/pvturing` (the register and melody:
`src/tur.c`), each 0.1, each with its Mod Menu entry; their interface is
`src/pv.h` (tables pvbase declares). Each works without the other. leuclid 0.9 stays as it is
(and live-euclid-c20 with it) on `src/live.c`, a facade with 0.9's API over
the two engines, which the host tests use too. `scripts/build-mod.sh` builds Digitone mods on core
2.2 by default; `CORE=2.0a` (automatic for `*-c20`) for the fallback.

## Setup

```bash
# cross compiler: devenv (Mac or Linux; `devenv shell`, or direnv), or on Debian/Ubuntu:
apt install binutils-m68k-linux-gnu gcc-m68k-linux-gnu
# references (not vendored) into ./ref, the stock OS from elektron.se into ./firmware,
# the Digitone cores into ./out (needs the cross compiler)
scripts/fetch-refs.sh
# digiemu (irpina/digiemu >= 0.3.0, cloned as ref/digiemumac): its patched Unicorn, a few minutes
(cd ref/digiemumac && uv sync && bash tools/install-patched-unicorn.sh)
```

## Build and test

```bash
python3 tools/euclid_ref.py   # the generator's tests (no firmware needed)
make smoke                    # Phase 0: core + hello-marker, booted in digiemu vs stock
make test                     # every host test (generators, parts, live engine, pitch)
# with the ColdFire size checks, outside `devenv shell` (it has no host gcc):
PATH="$PATH:$PWD/.devenv/profile/bin" ELEKLOADER_CROSS=m68k-unknown-linux-gnu- make test
# the split mods (pvbase + pvturing + pveuclid, 0.1): each built against the ones it needs;
# the last one's .syx holds all three -> out/dn144-pveuclid.syx
TARGET=dn1 scripts/build-mod.sh pvbase
TARGET=dn1 scripts/build-mod.sh pvturing out/pvbase-0.1.elemod
TARGET=dn1 scripts/build-mod.sh pveuclid out/pvbase-0.1.elemod out/pvturing-0.1.elemod
TARGET=dn1 scripts/build-mod.sh live-euclid        # leuclid 0.9 on core 2.2 -> out/dn144-live-euclid.syx
TARGET=dn1 scripts/build-mod.sh live-euclid-c20    # leuclid 0.9-c20 on core 2.0a -> out/dn144c20-live-euclid-c20.syx
make emu      # the emulator suite: goldens + model checks, ~4 min (~2.5 booted)
EMU_SET=rhythm make emu       # one combination: base, rhythm (+pveuclid), pitch (+pvturing), pv (all; default)
make emu-full # after a bigger change, before handing over: + strict boot, timed run, cost probe
scripts/emu-suite.sh --golden-only euclid split    # some features only
scripts/emu-suite.sh --update [names]              # a changed feature: record its golden, review its PNGs
```

Tests run on the release build only (no test builds). A key script presets
the engine with `set T NAME V` / `setpart T K NAME V` lines (the mod's own
setters, called on the emulated CPU: `tools/keyscript.py`) and can
`include` another. **Goldens** (`tests/golden/NAME.keys`, one per feature,
written as what a user does; `tools/golden.py`): per snap the screen, the
key LEDs and the steps fired with their notes, against
`tests/golden/NAME/golden.json` (its PNGs are for review). Start a story
with `include tests/golden/_open.keys` (a fixed seed: the first ON
otherwise takes one from a hardware counter, which moves with the code's
timing). While the sequencer plays, wait in steps (`steps N`), not
milliseconds: golden.py keeps events and snaps mid-step and warns when one
could land on either side of a step. Turn one detent at a time with
~300 ms after it (a fast many-detent turn loses detents in the firmware's
encoder dead zone); put a value in place with a `set` line (skipped when
its engine is not installed). Goldens must replay the same with
`DIGIEMU_EXACT=1` (docs/findings/split.md).

`scripts/build-mod.sh` runs `tools/ucbug.py`: it refuses code that Unicorn's
ARM64 JIT (digiemu on a Mac, stock Unicorn too) dies on with SIGILL, a `subx`
borrowing from a constant, which gcc makes of `((u64)1 << n) - 1`. Use
`gen_low(n)` (gen.h) for such masks.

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
the quantizer read from RAM per note), `tools/freezecheck.py`,
`tools/costprobe.py` (executed bytes per call of the mod's entry points), `tools/dnfires.py`, `tools/ledsnap.py`,
`tools/kbdtable.py` (the firmware's keyboard scales vs the mod's copy); livecheck
and srcheck take `--png DIR`, `tools/runkeys.py` writes PNGs for the rest. Note: `ref/digiemumac`
resolves to a path outside the repo, so pass fwcheck absolute paths (a
relative `../../out` lands elsewhere).

`make smoke` writes `out/dt154-hello.syx` and `out/check-hello/`, whose
`compare/` holds the screens that differ from stock as PNGs.
