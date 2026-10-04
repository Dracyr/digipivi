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
| Digitone mk1 | 1.44 | `core-dn1-2.0a-os1.44.elemod` |

Mods are pinned to one OS by hash; elekloader refuses a mismatch.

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
```

`make smoke` writes `out/dt154-hello.syx` and `out/check-hello/`, whose
`compare/` holds the screens that differ from stock as PNGs.
