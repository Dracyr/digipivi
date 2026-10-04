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
| Digitone mk1 | 1.44 | **`core-dn1-2.2-os1.44.elemod`** (built from ref/elekloader e4d8ba8: `out/core-2.2-os1.44.elemod`; not in an elekloader release yet). Fallback: `core-dn1-2.0a-os1.44.elemod` (elekloader 0.4.0's built-in core) |

Mods are pinned to one OS by hash; elekloader refuses a mismatch.

Live Euclid: `mods/live-euclid` is leuclid 0.8 for core-dn1 2.2 (project
data, Mod Menu, p-lockable DENS/CLU/PART on AMP 3/3:
docs/findings/plocks.md; per-track TRIG combine REPL/OR/AND/XOR with the
stored trigs: docs/findings/trig-combine.md; PV's page layout, LOCKED
default, NOTE/keyboard key and scale, FIFT, a saved per-track seed, project
data version 2: docs/findings/seqpage08.md). `python3 scripts/mk-test-mods.py` generates the
test variants (2.2) and `mods/live-euclid-c20` (leuclid 0.8-c20 = 0.8's
engine and page, unsaved; core 2.0a, the SOUND-menu opener). `scripts/build-mod.sh` builds Digitone mods on core
2.2 by default; `CORE=2.0a` (automatic for `*-c20`) for the fallback.

## Setup

```bash
# cross compiler (Debian/Ubuntu)
apt install binutils-m68k-linux-gnu gcc-m68k-linux-gnu
# references (not vendored), and the stock OS from elektron.se, into ./ref and ./firmware
scripts/fetch-refs.sh
# digiemu (irpina/digiemu >= 0.3.0, cloned as ref/digiemumac): its patched Unicorn, a few minutes
(cd ref/digiemumac && uv sync && bash tools/install-patched-unicorn.sh)
```

## Build and test

```bash
python3 tools/euclid_ref.py   # the generator's tests (no firmware needed)
make smoke                    # Phase 0: core + hello-marker, booted in digiemu vs stock
make test                     # every host test (generators, parts, live engine, pitch)
TARGET=dn1 scripts/build-mod.sh live-euclid        # leuclid 0.8 on core 2.2 -> out/dn144-live-euclid.syx
TARGET=dn1 scripts/build-mod.sh live-euclid-c20    # leuclid 0.8-c20 on core 2.0a -> out/dn144c20-live-euclid-c20.syx
```

Emulator: one digiemu run at a time (wait with
`pgrep -f '^\S*python\S* -m emu'`); a mod must leave idle UI ticks cheap,
or fwcheck's first-boot settle (which skips idle time) runs out of budget
(docs/findings/plocks.md, "Idle cost").

Emulator tools for 0.8 (DNOS=1.44, a settled fwcheck work folder):
`tools/livecheck.py` (every step of a track vs the model of the engine's
settings read from RAM, plus notes), `tools/srcheck.py --pitch` (the
pitch-test preset; the quantizer read from RAM per note, `poke` lines in the
script), `tools/trigcheck.py`, `tools/dnfires.py`, `tools/ledsnap.py`,
`tools/kbdtable.py` (the firmware's keyboard scales vs the mod's copy); livecheck
and srcheck take `--png DIR`, `tools/runkeys.py` writes PNGs for the rest. Note: `ref/digiemumac`
resolves to a path outside the repo, so pass fwcheck absolute paths (a
relative `../../out` lands elsewhere).

`make smoke` writes `out/dt154-hello.syx` and `out/check-hello/`, whose
`compare/` holds the screens that differ from stock as PNGs.
