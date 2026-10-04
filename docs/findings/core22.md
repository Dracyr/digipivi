# Live Euclid on core-dn1 2.2 (elekloader e4d8ba8)

Status: investigation done; (a)-(c) prototyped and run on 1.44; (d) built
and verified: [plocks.md](plocks.md). **Core 2.2 is now the main target**
(PV, 2026-10-04: no waiting for an elekloader release): `mods/live-euclid`
is leuclid 0.6 (LE_CORE22), `mods/live-euclid-c20` (leuclid 0.5.1, generated)
the core 2.0a fallback. Tags: [V] verified twice, [D] read once, [O] open.

Sources read: ref/elekloader docs/ADAPTING.md ("The hook bus", "Parameter
slots", "Mod pages", "Project data", "The Mod Menu"), mods/core-dn1/README.md,
params.s, pages.s, projdata.s, menu.s, voice.s, mod.json. No mod in the
elekloader repo uses these features yet (the "macro mod" the docs cite is not
in the repo) [D].

## 1. What 2.1/2.2 offer, and what each costs us

### Parameter slots (2.1) [D]
- **Three ids, 182-184, for all mods together** (`params.s` SLOTS = 3, claimed
  as `param:<id>`). A second mod that wants one competes for the same three.
- Each id is a full stock parameter: knob, pop-up `Name=value`, value text via
  our formatter, MIDI CC (descriptor +28), copy/paste and **p-locks**.
- The value lives in **a sound parameter slot (0-78) that no stock parameter
  of that kind uses** ("e.g. 26 on a synth track"): so the base value is in
  each track's Sound, in the kit, saved and loaded with the kit like any
  stock value; the lock is the stock per-step lock table
  (`pattern_t + 0x1e80 + t*10319 + s*160 + slot*2`, s16, -1 = none,
  dn1-144-sequencer.md 1.4 [D]).
- Values are 8.8 fixed point in an s16: whole values -128..127 (density 0..256
  would need a /2 scale: 0..128 = 0..256/256). The formatter gets the 8.8
  value: `f(value, buf)`, as the stock ones (0x40013c9e: `sprintf(buf,
  "%d", value >> 8)`) [D].
- No LFO: the LFO/controller destination lists are built from slots 0-78 by
  descriptor flags (dn1-144-sequencer.md 4.3); core's records have flags 0 and
  the engine on the second CPU would modulate a value nothing reads.
- Cost: we need the Sound's parameter array offset to read the base value
  ourselves: **sound_struct + 0x14 + 2*slot** (s16 8.8, slots 0-78; the
  Sound object is `KitActive + 0x60 + 0x328*t`, its data at +0x10) [V],
  plocks.md.

### Mod pages (2.1) [D]
- **Four pages, 27-30, for all mods together** (`page:<idx>`).
- A page = 44-byte record: short + long title, **eight parameter ids** (A-H;
  0 empty), kind 9. Its knobs can only be **stock ids or the three slots**,
  so a mod page carries at most three mod parameters; the other knobs are
  stock parameters or empty. It is placed after a stock page in a page key's
  list (e.g. after 9 = AMP 2 -> AMP 3/3), drawn, turned and p-locked by the
  stock UI; `core_page_open(brain, ev, key, page)` opens it,
  `core_page_shown` tests it.
- So mod pages cannot replace our 6-section SEQUENCER page (8 tracks x ~25
  params + 4 parts x 8 fields); they can only host the 3 slot parameters.

### Project data (2.1) [D]
- 480 bytes between the project header (32 bytes) and its first record
  (+0x200), **one area per project, not per pattern**, shared by all mods:
  'ELKP' + per block (tag, size, bytes) + a zero tag, so **472 bytes of
  blocks, each with an 8-byte header**. A block that does not fit is left
  out silently, in `core_projdata` order (`stamp`).
- The macro mod the docs cite keeps `TBL1`, 320 bytes: with it installed, 144
  bytes remain (136 of data).
- `loaded(found)` runs after every deserialize (slot load, boot/SysEx import)
  and after a new project (found 0, our RAM zeroed). Saves copy our RAM as it
  is at serialize time (every save: slot, temp, the power-up working copy).
- A project saved with the data loads on stock (the gap is ignored), and
  stock keeps a gap it loaded when it saves.

### The Mod Menu (2.2) [D]
- Hold T1-T4 alone (~0.4 s): `ev_hold` handlers first, else the menu of
  `core_menu` entries (name, `open(brain, ev, track)`).
- Core's key site now runs core-dn1's `core_dn_key` **before** core.s's mods'
  `ev_key`: while the menu is open it takes every key but PLAY, STOP, FUNC,
  the track keys and page keys (a page key closes it and goes on to the
  mods/stock). So a track-key hold opens the menu even over our SEQUENCER
  page (our ev_key never sees the 0x9 hold); an `ev_hold` handler that takes
  the hold while our page is open avoids that.
- TRIG twice (trigkey.c) and the page's key handling are otherwise unchanged:
  the menu is closed in normal use, and core_dn_key passes everything else on.

### ev_hold vs TRIG twice
- ev_hold is a track-key gesture, TRIG twice a page-key gesture; both can
  coexist. The Mod Menu entry replaces the SOUND-menu row (a firmware site
  of ours in the SOUND menu builder) as the discoverable opener.

### ev_voice_on (2.1) vs our note-buffer site [D]
- ev_voice_on can only rewrite a voice's pitch word after the voice started;
  it cannot make a step with no stored notes play, and the step's locks and
  sound load after it. Our `le_notes` site supplies the notes of a forced
  fire (an empty step) at the sequencer, so it stays. No gain for us now
  (possibly later: per-voice microtuning).

## 2. Sites

Core-dn1 2.2: 79 sites per OS. Ours (1.44): 0x40094580, 0x400945f2,
0x4009461e (step fire), 0x40048954 (grid LEDs), 0x4007dee2 (SOUND menu). No
core 2.2 site in 0x40048000-0x40049000, 0x4007d000-0x4007e100 or
0x40094000-0x40095600 [D: by address, from both mod.json files]; lint/link
check below.

## Build switch

Now (leuclid 0.6): `TARGET=dn1 scripts/build-mod.sh <mod>` builds on core
2.2 (out/core-2.2-os1.44.elemod) and writes out/dn144-<mod>.syx;
`CORE=2.0a` (the default for a mod named `*-c20`) uses core 2.0a and writes
out/dn144c20-<mod>.syx. (Before: 2.0a was the default and 2.2 builds were
out/dn144c22-<mod>.syx; the c22/c22test variants are gone: the main mod and
the test variants are 2.2.) out/core-2.2*.elemod built from ref/elekloader e4d8ba8
(sha256 5f3ac58c... 1.44, 29e41968... 1.43); lint OK (RAM 3324 bytes).

## 3. Recommended design (draft)

**Keep our SEQUENCER page as the editor of everything** (6 sections, 4
synth tracks x 23 params + 4 parts x 8). Mod pages cannot carry it: 8 knobs
of stock ids or the 3 shared slots.

**Project data: the whole engine state, sparse** (prototyped, `lepd.c`):
block `LEUC`, 128 bytes, only values that differ from the defaults (3 bytes
each: track<<6|field, s16), up to 42 changed values over the 4 synth tracks;
fits beside the macro mod's 328-byte TBL1 (472 - 328 = 144 >= 136). One
block per project: the settings stay per project as today (not per
pattern). Forced steps (live_force) are not saved: no UI sets them yet.

**Mod Menu entry "EUCLID SEQUENCER"** replaces the SOUND-menu row (and its
firmware site) in 2.2 builds; TRIG twice stays; an `ev_hold` handler keeps a
track-key hold from opening the menu over our own page. 2.0a builds keep the
SOUND-menu row (compile-time: `-DLE_CORE22`, generated variant
mods/live-euclid-c22).

**Parameter slots + one mod page: the "perform" trio as offsets** (design,
not built):
- Three slots: DENS, CLU, ROT, each **an offset from the project value**
  (bipolar, 0 = none: a kit made without the mod holds 0 in an unused slot,
  so it plays the project's settings unchanged). This is ideas.md's
  `effective = clamp(base + lock(step) + ...)` with base = our page, the slot
  = the kit's (so per pattern, since each Digitone mk1 pattern has its own
  kit, dn1-144-sequencer.md 4.1), lock = the stock p-lock.
- One mod page, "EUCLID" (e.g. after AMP 2, AMP 3/3, the documented
  example; the stock page index list is [O]): A DENS, B CLU, C ROT, the rest
  empty. MIDI CC through the descriptor if PV wants (a CC no stock parameter
  uses).
- **What a lock means: "this step's gate only"** (stock semantics: a lock
  belongs to its step and does not carry on): step s fires iff the pattern
  built with the step's locked values has a hit at s. Locking DENS up on a
  step adds a hit there when the denser rhythm has one; down removes it;
  ROT picks the rotated rhythm's bit. Alternative, as a per-track option
  on our page: "from this step to the loop's end" (a fill: the rest of the
  loop uses the locked values). Both are pure functions of (base, slot
  value, the lock column), so **live_tick (UI task) builds them into the
  mask** and the gate stays a bit test:
  - the gate decides at the trig test, before the firmware resolves the
    step's locks (dn1-144-sequencer.md 2.4), so it cannot use the loaded
    value; it does not need to: locks are stored data, `s16 @ pattern_t +
    0x1e80 + t*10319 + s*160 + slot*2` (-1 none), which live_tick reads
    for 64 steps x 3 slots x 4 tracks each tick (and marks the track dirty
    when the column changed);
  - cost: one extra `parts_pattern` per distinct locked value per rebuild,
    UI task only.
- Not possible: LFO modulation (destination lists come from slots 0-78 by
  descriptor flags; the engine would modulate a value nothing reads).
- Needs: three sound slots no synth-track parameter uses (26 is the
  documented one; two more [O]); the Sound's s16 parameter array offset to
  read the slot value (the Sound is `KitActive + 0x60 + 0x328*t` [V]; the
  array [O]); the three `param:` resources, which other mods may want too.
  **All resolved, and built as leuclid 0.6: [plocks.md](plocks.md)** (slots
  26, 65, 0; array at sound_struct + 0x14; defaults changed by PV to DENS,
  CLU, PART; the glue reads only gated tracks, with an inline compare, not
  every column every tick).

## 4. Prototype results

### (a) leuclid 0.5 unchanged on core 2.2, OS 1.44 [V]
`CORE=2.2 TARGET=dn1 scripts/build-mod.sh live-euclid-test` -> lint/link OK
(no overlaps; RAM 31.4 KB with core) ->
`out/dn144c22-live-euclid-test.syx` (sha256 7f4e893a...).
- fwcheck (smoke-dn1.keys): boot pass, **settled at 1400M** (stock 1.44:
  1400M); run stage: only stock's documented 0x12a read (as every 1.44 build,
  dn144-emulator.md). So core 2.2's 1.44 port boots in digiemu 0.3.0 with a
  mod on it — the first run of that port in an emulator.
- `DNOS=1.44 tools/dnfires.py out/check-c22t/work/build/dn1-* tests/live-euclid-v05.keys`:
  track 1 fires 4 7 10 13 16 | 20 23 26 29 32 36 ... 48 (E(5,16), 0-based),
  the page's DENS +2 through the SOUND-menu row, then 51 54 56 59 62, 0 3 6
  (E(6,16)), step 0 prepared once at STOP; track 4 as stock (8 16 ...).
  **Identical to 2.0a's** (dn144-emulator.md, live-euclid-v01.md).

### Host check of lepd.c [V]
Built on the host with the engine: pack -> new project (defaults/presets
back) -> load restores every one of the 55 x 4 fields; 51 changed values ->
42 kept, 9 counted in `le_pd_full`.

### 2.0a builds unchanged [V]
`TARGET=dn1 scripts/build-mod.sh live-euclid` (default CORE=2.0a) gives a
byte-identical out/dn144-live-euclid.syx (d035f88d...): lepd.c and the
`LE_CORE22` parts are not in it (only the .elemod's source hash of le.c
changed: comments).

### (b)+(c) project data and the Mod Menu: leuclid 0.6 / leuclidt22 [V]
`python3 scripts/mk-test-mods.py` now also writes mods/live-euclid-c22
(leuclid 0.6) and mods/live-euclid-c22test (leuclidt22, test preset 1):
`lepd.c` + `-DLE_CORE22`, no SOUND-menu row or its site (4 sites),
`ev_hold`, `core_menu` and `core_projdata` contributions, resource
`projdata:LEUC`. Builds and lints on 1.44 and 1.43 with core 2.2 (RAM 32.7
KB with core); they do not link on 2.0a (no core_menu/core_projdata), by design.

fwcheck of out/dn144c22-live-euclid-c22test.syx: settled 1450M, run: only
the stock 0x12a read. Then `tests/core22-projdata.keys` (runkeys + dnfires,
screens in [core22/](core22/)):

| step | result |
|---|---|
| hold T1 | MOD MENU, "1 EUCLID SEQUENCER"; YES opens our page ([modmenu](core22/modmenu.png)) |
| GLOBAL DENS +2 | 80 -> 96 ([page-changed](core22/page-changed.png)) |
| SETTINGS (GLOBAL) > PROJECT > SAVE PROJECT AS > 002 > YES | SAVE OK (001 PRESETS is write-protected) |
| LOAD PROJECT 001 PRESETS (saved without our block) | loaded(0): test preset back, DENS 80 ([page-after-001](core22/page-after-001.png)) |
| LOAD PROJECT 002 | loaded(1): **DENS 96 restored** ([page-after-002](core22/page-after-002.png)) |
| PLAY | track 1 fires 3 6 8 11 14 0 3 6 (0-based) = **E(6,16)**, track 4 as stock; STOP prepares step 0 once |

Also ([hold.keys run](core22/hold-over-page.png)): trig key 1 in the menu
picks entry 1; holding T1 while our page is open keeps the page (ev_hold);
the menu opens again and NO closes it.

Not exercised [O]: the power-up working copy (boot import at 0x40010cfa:
reboot with the card kept), SysEx load, CREATE NEW, loading a 2.2-saved
project on stock or on a 2.0a build (docs: the gap is ignored and kept).
A load while playing re-inits the engine from the UI task while the gate
runs (masks rebuilt on the next tick) [O].

### (d) built: leuclid 0.6
See [plocks.md](plocks.md): slots 26, 65 and 0 (the only Sound slots no
synth parameter uses and every factory kit holds at 0), the parameter
array at sound_struct + 0x14, the lock layout verified, defaults DENS /
CLU / PART (PV), per-step semantics.

## 5. Summary for PV

| feature | for us | verdict |
|---|---|---|
| project data | all settings, sparse, 128 B, per project | **take it** (done, [V]) |
| Mod Menu + ev_hold | discoverable opener without our SOUND-menu site | **take it** (done, [V]) |
| parameter slots + 1 mod page | DENS/CLU/ROT offsets per kit (so per pattern), stock knob/pop-up/CC, p-locks as "this step's gate" | worth it, ~1-1.5 days; 3 slots shared by every mod |
| mod pages for the rest | no: 8 knobs of stock ids or the 3 slots | keep our page |
| ev_voice_on | cannot make an empty step play | no gain now |

2.0a (the Mac app's elekloader v0.4.0) keeps leuclid 0.5 as is
(SOUND-menu row, no persistence); 0.6 needs core-dn1 2.2, which is not in a
release yet. The 1.44 port of core 2.2 had never been run; it now has
(boot, Mod Menu, project save/load, our step-fire sites alongside).

Effort for (d): locate 2 more free synth sound slots and the Sound's s16
parameter array (ramdiff while turning a stock knob, ~2 h); descriptors,
formatters and the page (~1 h); per-step lock masks in live.c +
tools/live_ref.py + tests (~3 h); an emulator test that p-locks a step (hold
trig + turn) (~2 h). Risks: the slots are unknowingly used by the engine or
by another mod (resource clash), kits made without the mod hold 0 (hence
offsets), lock storage layout [D] only, and LFO can never reach them.
