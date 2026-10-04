# Trying Live Euclid on a Mac (before the Digitone)

Everything here stays on the Mac: nothing is flashed. You need an Apple
silicon Mac (M1 or later) and the stock Digitone OS file.

## 1. The files

| file | what | where from |
|---|---|---|
| `Digitone_and_Digitone_Keys_OS1.44.syx` | stock OS 1.44 (sha256 `d4f200d0…9c659`) | elektron.se, Digitone support downloads |
| `dn144-live-euclid.syx` | **the easy way**: stock 1.44 + core-dn1 2.2 + Live Euclid 0.7, already built | sent with this guide |
| `leuclid-0.7-os1.44.elemod` | the mod, for OS 1.44 (needs core-dn1 2.2) | sent with this guide (or built: section 6) |
| `core-dn1-2.2-os1.44.elemod` | core-dn1 2.2 for OS 1.44, built from elekloader's source (`out/core-2.2-os1.44.elemod`, renamed) | sent with this guide |
| `leuclid-0.5.1-os1.44.elemod` | fallback: Live Euclid without saving, p-locks or Mod Menu, for the core-dn1 2.0a elekloader 0.4.0 has built in; its page opens from FUNC+TRIG (SOUND menu) > SEQUENCER | sent on request (`live-euclid-c20`; sha256 `a8c6edd8381b12993385db10882e5b161f82834812e4549f9a50cacf8a675052`). A rebuild from this tree gives 0.5.2: the same plus TRIG (not saved) |

**Why the core matters.** Live Euclid 0.7 is built for **core-dn1 2.2**
(parameter slots, mod pages, project data, the Mod Menu). elekloader 0.4.0
(the current release, Mac app and web) has **core-dn1 2.0a** built in; 0.7
does not link on it (the build check says so: it contributes to tables 2.0a
does not have). Until an elekloader release carries 2.2, use one of:

1. **The prebuilt `dn144-live-euclid.syx`** (recommended): nothing to build,
   go to section 2.
2. **elekloader with core 2.2 installed from file** (section 3).

Check the files against the sha256 given with them before using them
(`shasum -a 256 <file>` on the Mac). For the 0.7 build:

```
2c98d7ad4a5450dbb653148a6b4a86b74fad835be32403005a8070100e641e64  leuclid-0.7-os1.44.elemod
003e4962f7a8bb2bcd8e38ee803ece66e1bd7ffae03ab1daaaaa243442cedd09  dn144-live-euclid.syx
5f3ac58c8fce082b525d1050769a8fc48adba49d29772b35c5dce16b33d0d6b3  core-dn1-2.2-os1.44.elemod (out/core-2.2-os1.44.elemod, renamed)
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
   ticked: in 0.4.0 that is core-dn1 **2.0a**.
3. **+ Install from file…** -> `core-dn1-2.2-os1.44.elemod`. It is listed as
   a second **core**. **Untick the built-in core 2.0a and tick core 2.2**: a
   build links exactly one core.
4. **+ Install from file…** -> `leuclid-0.7-os1.44.elemod`, tick it.
5. Build, and save the `.syx`. Then section 2, step 3.

What is known about step 3 [D, not tried in the app]: elekloader 0.4.0's
source (`elekloader/gui.py`, `web/app.js`) lists an installed `.elemod`
whose id is `core` like any mod, next to the built-in one; a mod's
`requires: core` is met by whichever core is ticked, and when none is ticked
the loader picks the last core file by name (`core-dn1-2.2…` sorts after
`core-dn1-2.0a…`). Nothing in it stops you replacing the built-in core.
Not tested: the Mac app's or the web page's build with it; if the build
check complains, use the prebuilt `.syx`. On the command line (section 6)
the same link is `scripts/build-mod.sh`'s default and is verified.

## 4. What to try

Live Euclid does nothing until you switch a track on, so a fresh boot
looks and sounds stock.

On digiemu's panel: click a key to press it; **shift-click latches** a key
for combinations such as FUNC + TRIG (Esc releases); turn an encoder with
the mouse wheel or a drag.

1. **Play** the factory pattern (PLAY).
2. Open the page: **hold a track key** (T1-T4, about half a second) on its
   own: the **MOD MENU** opens; **1 EUCLID SEQUENCER** is selected, **YES**
   opens it. (Or press **TRIG twice** on the TRIG page.) The header shows the
   track, `T1`. A short press of T1-T4 while the page is open switches it to
   that track.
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
7. **NO** closes the page.
8. **RECORD** (grid recording): the trig keys show the live pattern in red;
   a stored trig the pattern skips shows half red.
9. **P-locks** (new in 0.6): press **AMP** until **Euclid (3/3)**. Knobs:
   **A DENS** and **B CLU** (offsets from the page's density and clustering,
   in 1/256: they move every part together), **C PART** (`--` = the page's
   part; 1-4 = hear that part, boolean mode). The value is the kit's, so it
   belongs to the pattern. **Hold a trig key and turn A/B/C** for a p-lock:
   only that step's gate follows the locked value (the step fires if the
   pattern with that value has a hit there).
10. **TRIG** (new in 0.7): on **GLOBAL** (SYN1), knob **H**, beside ON:
   how the generated pattern meets the track's own (stored) note trigs.
   **REPL** (default, as 0.6): only the generated pattern plays. **OR**: the
   stored trigs play too, plus the generated hits. **AND**: only stored
   trigs the generator also hits. **XOR**: a step plays when exactly one of
   them has a trig. Try it on the factory pattern's track 1 (it has trigs
   on steps 1, 7, 17, ...): ON 1, then TRIG OR / AND / XOR while playing.
   With RECORD (grid) on, add or clear a trig on a trig key while playing:
   in OR it plays from its next pass (close the page with NO first; the
   page takes the trig keys while open). The trig keys show what fires: red
   = plays, half red = a stored trig that stays silent in this mode.
11. **Saving**: SETTINGS > PROJECT > SAVE: the page's settings (TRIG too)
   are saved with the project (the kit values and locks are saved with the
   pattern/kit, as any stock parameter). A project saved with 0.6 loads with
   TRIG = REPL.

Stored trigs keep their own note and p-locks whenever they play (any TRIG
mode); a step that plays only because the generator hits takes the shift
register's note when PTCH is on, else the track's default note.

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
TARGET=dn1 scripts/build-mod.sh live-euclid   # core 2.2: out/leuclid-0.7-os1.44.elemod, out/dn144-live-euclid.syx
TARGET=dn1 scripts/build-mod.sh live-euclid-c20   # core 2.0a fallback: out/leuclid-0.5.2-os1.44.elemod, out/dn144c20-live-euclid-c20.syx
make test                                     # host tests (no firmware needed)
```

On a Mac the cross compiler is the hard part (Homebrew has no stock
ColdFire gcc); building in a Linux VM or container is the easy way.

## Known limits

- Saved with the project only on core 2.2 builds (0.6, 0.7); the 0.5.x
  fallback forgets them at power-off.
- Three lockable values only (DENS, CLU, PART): the Digitone has just
  three free Sound parameter slots (docs/findings/plocks.md).
- Synth tracks 1-4 only; MIDI tracks are untouched.
- The page shows plain numbers (no scale or note names yet); MUTATE and
  VIEW are placeholders.
- Not yet tried on a real Digitone. Recovery there: hold FUNC while powering
  on for the startup menu, then send the stock .syx.
