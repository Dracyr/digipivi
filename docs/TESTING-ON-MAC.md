# Trying Live Euclid on a Mac (before the Digitone)

Everything here stays on the Mac: nothing is flashed. You need an Apple
silicon Mac (M1 or later) and the stock Digitone OS file.

## 1. The files

| file | what | where from |
|---|---|---|
| `Digitone_and_Digitone_Keys_OS1.44.syx` | stock OS 1.44 (sha256 `d4f200d0…9c659`) | elektron.se, Digitone support downloads |
| `leuclid-0.5-os1.44.elemod` | the mod, for OS 1.44 | sent with this guide (or built: section 6) |
| `dn144-live-euclid.syx` | optional shortcut: stock 1.44 + core-dn1 2.0a + the mod, already built | sent with this guide |

Check the files against the sha256 given with them before using them
(`shasum -a 256 <file>` on the Mac). For the build handed over on 2026-10-04:

```
b994f580c1f11acc6c704d7c2485fe5c22030b3469f45c11fe6803d42618c7c4  leuclid-0.5-os1.44.elemod
d035f88d3061bd10f7bbf5f387e8730bc8e905e367e4c26746c373d4482aa186  dn144-live-euclid.syx
```

## 2. digiemu (the emulator)

1. Download `digiemu-macos-arm64-<version>.dmg` (0.3.0 or later) from
   <https://github.com/irpina/digiemu/releases>, open it, drag **digiemu**
   to Applications. It is signed and notarized; macOS asks once whether to
   open it.
2. **Add firmware** -> the stock `Digitone_and_Digitone_Keys_OS1.44.syx`.
   Setup takes about a minute. This is your reference.
3. **Add firmware** -> the custom `.syx` (from section 1 or 3). digiemu
   calls it an *untested release* (it is a custom build, 144x): confirm to
   set it up anyway.
4. Select it and **Play**.

The digiemu README notes that playing a firmware in the *Mac* app had not
been tested by its author at 0.3.0 (it passes its self-test). Everything
in this project was tested with the same emulator from source on Linux.

## 3. Build the .syx yourself (instead of the shortcut)

1. Download `elekloader-<version>-macos.dmg` (0.4.0 or later) from
   <https://github.com/irpina/elekloader/releases> and install it. Or use
   the browser version, <https://irpina.github.io/elekloader/>: nothing to
   install.
2. The first time, give it the stock OS 1.44 file. **core** is built in and
   ticked (core-dn1 2.0a in elekloader 0.4.0).
3. **+ Install from file…** -> `leuclid-0.5-os1.44.elemod`, tick it.
4. Build, and save the `.syx`. Then section 2, step 3.

## 4. What to try

Live Euclid does nothing until you switch a track on, so a fresh boot
looks and sounds stock.

On digiemu's panel: click a key to press it; **shift-click latches** a key
for combinations such as FUNC + TRIG (Esc releases); turn an encoder with
the mouse wheel or a drag.

1. **Play** the factory pattern (PLAY).
2. Open the page: **FUNC + TRIG** (the SOUND menu), scroll down to
   **SEQUENCER**, **YES**. (TRIG pressed twice on the TRIG page also opens
   it.) The header shows the track, `T1`.
3. **EUCLID** (TRIG key): turn **ON** (H) to 1. Track 1 now plays a
   generated pattern instead of its trigs (main density 64/256 = 4 hits per
   16 steps, Euclid).
4. **GLOBAL** (SYN1): **DENS** (C) changes the hits; **CLU** (D) morphs
   from clustered-at-the-start (0) through Euclid (128) to clustered-at-the-
   end (256); **ROT** (E) rotates. Changes are heard from the next step.
5. **SHIFT REG** (SYN2): set **SRC2** (B) to 1 and **LSTN** (H) to 1: track
   1 now plays part 2, the shift register. **PROB** (F): 256 locks the
   pattern, 128 makes it change every loop, 0 inverts it every loop.
6. **PITCH** (FLTR): **PTCH** (A) to 1: generated trigs play the register's
   melody. **SCAL** (C), **ROOT** (D), **RNGE** (F), **DLTA** (G, walk <->
   hop), **RHO** (H, fall <-> rise).
7. **NO** closes the page (and NO again the menu).
8. **RECORD** (grid recording): the trig keys show the live pattern in red;
   a stored trig the pattern skips shows half red.

Stored trigs stay as they were: where the generated pattern fires on a step
that has a stored trig, that trig's note and p-locks play.

## 5. Check the build (optional)

In digiemu, **Check firmware…** -> the custom `.syx`, compared with the stock
1.44 you set up. It boots both under a stricter emulator and compares every
screen and sample; with nothing switched on, the mod should look and sound
like stock. (A read of address 0x12a in the run stage is stock 1.44's own and
is not counted against the build.)

## 6. Building the mod from this repository

Needs Python 3.9+, `m68k` binutils and gcc (ColdFire), and the stock OS
files:

```bash
scripts/fetch-refs.sh                         # elekloader, digiemu, stock OS files
TARGET=dn1 scripts/build-mod.sh live-euclid   # -> out/leuclid-0.5-os1.44.elemod and out/dn144-live-euclid.syx
make test                                     # host tests (no firmware needed)
```

On a Mac the cross compiler is the hard part (Homebrew has no stock
ColdFire gcc); building in a Linux VM or container is the easy way.

## Known limits

- Settings are not saved: power-off (or digiemu's Rebuild) forgets them.
- Synth tracks 1-4 only; MIDI tracks are untouched.
- The page shows plain numbers (no scale or note names yet); MUTATE and
  VIEW are placeholders.
- Not yet tried on a real Digitone. Recovery there: hold FUNC while powering
  on for the startup menu, then send the stock .syx.
