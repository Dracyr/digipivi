# Digitakt mk1 OS 1.54: sequencer, pattern data and UI hooks

Static analysis of the stock 1.54 main OS (section 3, loaded at 0x40000400,
sha256 `5c58bf9e…31a2`), plus bounded headless runs in digiemu from a
first-boot snapshot of stock 1.54. The snapshot is the factory first-boot
project: track 1 already holds trigs. No firmware bytes are reproduced here.
Short instruction quotes are evidence only.

Tags: **[V]** verified two independent ways (usually disassembly plus an
emulator watch or call hook), **[D]** read once in disassembly, **[O]** open
or hypothesis.

How the evidence was gathered:

- **RTTI.** `tools/rttiscan.py` from digiemu found 981 typeinfos and 1667
  vtables. The class names come from those: `Track`, `Pattern`,
  `PatternSettings`, `PatternParamLocks`, `ProjectSettings`,
  `PatternGridView`, `MainScreenView`, `TrackStepChangedInfo` and others.
  This was the fastest way in.
- **Emulator.** `emu.session.Session` (hle on, ddr=128 MB) ran from a
  snapshot made with `emu.fwcheck`'s prepare, bootloader and boot stages in
  the scratchpad. Two kinds of probe:
  - `UC_HOOK_CODE` at function entries, logging the stack arguments;
  - `UC_HOOK_MEM_WRITE` on the step words and the active-track word,
    logging the writer's PC.

  Every run was bounded to a few emulated seconds.

## 1. Data model

### 1.1 Object graph

| what | where | tag | evidence |
|---|---|---|---|
| `Project*` singleton | `*(u32*)0x421fab90` | [V] | getter `0x40138882` allocates 0x3a070 bytes and stores the pointer there. At run time it held the object whose vtable is Project's (0x401807c8). |
| `ProjectSettings` object | `Project + 0x30` | [V] | `0x400157bc` passes `a2@(48)` to the active-track getter. At run time `proj+0x30` held the ProjectSettings vtable (0x40180cdc). |
| `Pattern` objects (128) | `Project + 0xafc + 0x64c*n`, n = 0..127 | [V] | `0x40015786` does `mulsl #1612`, `addil #2812`. At run time the Pattern vtable 0x4017f878 sits at all 128 strides. |
| `Track` objects (16) | `Pattern + 0x70 + 0x58*t`, t = 0..15 (0-7 audio, 8-15 MIDI) | [V] | `0x40012a02` does `moveq #88`, `lea a0@(70,d0)`. objdump prints that displacement in hex, so it is 0x70. At run time the Track vtable 0x40181f70 is at those offsets, and +0x38 holds t. |
| `PatternSettings` object | `Pattern + 0x2c` | [V] | `0x40012b12` returns `this+44`. Checked at run time. |
| `PatternParamLocks` object | `Pattern + 0x5f0` | [V] | `0x40012b1e` returns `this+1520`. Checked at run time. |

**Data pointers.** Every model object (the `Value<T>` / `ValueWithMirror<T,S>`
template) keeps its data pointer at **obj+0x10**. Vtable slot 10 (`jsr
a0@(40)`) returns it, for example `0x401434e2: move.l a0@(16),d0`. [V]: the
run-time pointers matched the offsets below.

**Track object fields.** [D], and the values were seen at run time:

| offset | holds |
|---|---|
| +0x10 | `track_t*` |
| +0x2c | `PatternParamLocks*` |
| +0x38 | track index |
| +0x3c | owning `Pattern*` |

### 1.2 The working pattern buffer

**`*(u32*)0x4199ec38` points to the active (edited and playing) `pattern_t`.**
[V]: the sequencer reads it everywhere, and at run time Pattern+0x10 and
Track(t)+0x10 point into it at the offsets below.

| offset in pattern_t | size | content | tag |
|---|---|---|---|
| `0x00000 + 911*t` | 911 (0x38f) | `track_t` for track t, 16 of them (0x38f0 bytes) | [V] |
| `0x038f0 + 6965*t` | 6965 | p-locks of track t: `PatternParamLocks` data | [V] base pointer, [D] layout |
| `0x1ec40` | ? | `PatternSettings` data | [V] base pointer |
| `0x1ec64` | s32 | current pattern number, 0..127. `0x4006f40c` reads it; `0x40092890` clamps it. | [D] |

### 1.3 track_t (911 bytes)

| off | type | meaning | tag |
|---|---|---|---|
| 0x000 | u16[64] | **step flags**, one word per step (bits below) | [V] |
| 0x080 | s8[64] | velocity lock (-1 = use 0x380) | [D] the step-fire code falls back to 0x380 on -1 |
| 0x0c0 | s8[64] | length lock (-1 = use 0x381) | [D] |
| 0x100 | s8[64] | micro timing, stored as ±23 (the API takes 64 ± 23) | [D] setter 0x40024c1e, getter 0x40024524 |
| 0x140 | s8[64] | 0..127, default 46 on a new trig | [O] retrig length? |
| 0x180 | s8[64] | 0..16, default 9 | [O] retrig rate? |
| 0x1c0 | s8[64] | -128..127, default 0 | [O] retrig velocity offset? |
| 0x200 | s8[64] | **trig condition** (-1 = none; the step then uses the probability at 0x38c) | [D] the step-fire code calls 0x400ead38 when it is not -1, and 0x400eacf0(prob) when it is |
| 0x240 | u8[64] | 0..128, 0xff = none | [O] probably a sample lock |
| 0x280, 0x2c0, 0x300, 0x340 | s8[64] each | note locks 1-4 (-1 = use 0x384..0x387). Audio tracks read only the first. | [D] |
| 0x380 | u8 | default velocity (100 in the snapshot) | [D] |
| 0x381 | u8 | default length index (14 in the snapshot) | [D] |
| 0x382 | u16 | default trig bits: 0x80, 0x200, 0x400 (see the step bits) | [D] |
| 0x384..0x387 | u8[4] | default notes 1-4 | [D] |
| **0x388** | s16 | **per-track length** (16 in the snapshot); used when the pattern's scale mode is per track | [D] `Track::length` 0x40024700 |
| **0x38b** | s8 | **per-track scale / speed** index (into the table at 0x4018ed20) | [D] the tick ISR and the step-fire code |
| 0x38c | s8 | default trig probability (100 in the snapshot) | [D] |

**Step-flag word bits.** These are [V] from the grid-press watch and the
`setStepFlags` calls; the meaning of 0x80/0x200/0x400 is [O].

| bit | meaning |
|---|---|
| 0x0001 | **trig present**. This is what the sequencer tests: see 2.4. |
| 0x0080, 0x0200, 0x0400 | three per-trig booleans. The defaults come from track 0x382, and a new note trig takes them. Most likely sample (SYN) trig, FLTR trig and LFO trig. [O]: I have not checked which bit is which. The step-fire code ORs bit 16 into its working copy when 0x81 are both set, so 0x80 is probably "the sound trigs". |
| 0x0800, 0x2000, 0x4000 | "overridden on this step" flags for 0x80, 0x200 and 0x400. When one is clear, the sequencer takes the track default (`btst #11` → `0x382 & 0x80`). |
| 0x0010, 0x0004, 0x0008, 0x0020, 0x8000 | read by the one-bit getters at 0x40023bb6.. (masks 0x8000, 0x4, 0x8, 0x20, 0x10). 0x10 is left on steps without trigs in the factory pattern. | [O] |

What a press writes:

- **Note trig** (grid press): 0x0281 = trig + 0x80 + 0x200, with no
  overrides.
- **Lock (trigless) trig** (FUNC + grid press): 0x6801 = trig plus all three
  overrides with the three booleans cleared. A lock trig is therefore a trig
  whose sound, filter and LFO triggers are all forced off. [V]

### 1.4 P-locks (PatternParamLocks data, pattern_t + 0x38f0)

[D] from `0x40013964` and `0x400139f2`:

- word at `base + t*6965 + step*108 + p*2` (s16; -1 = no lock), for p = 0..52;
- `base + t*6965 + step*108 + 0x6a` is a per-step word read by 0x400139f2;
- the track stride 6965 = 64*108 + 53. What the 53 extra bytes per track are
  is [O]. The stride is odd, so tracks 1, 3, … sit at odd addresses; the
  firmware reads them with plain `move.w`.

### 1.5 PatternSettings data (pattern_t + 0x1ec40)

| off | meaning | tag |
|---|---|---|
| +0x12 | u16 tempo × 120. 11760 = 98 BPM, the project tempo digiemu's notes give. Clamped to 3600..36000. | [D] |
| +0x14 | s16 master length. 2..64 in normal mode; 1..1024 in per-track mode, where it is the master change length. It read 1 in the snapshot. | [D] |
| +0x18 | s8 0..30 | [O] |
| +0x19 | s8 scale mode: 1 = per track. When it is non-zero, `Track::length` uses track 0x388. | [D] |
| +0x1a | s8 master scale index | [D] |

### 1.6 Active track

| what | where | tag |
|---|---|---|
| `ProjectSettings` data | static, **0x4197c6ac** | [V] |
| **active track index** | s32 at **0x4197c6b4** (data+8), 0..15 | [V] |

The active-track index was checked two ways:

- disassembly: getter `0x4001d24e` reads data+8 through slot 10;
- runtime: TRK+trig3 changed it 0→2, and the write came from PC 0x40020534.

The user-level setter is **`0x400204e0(ProjectSettings*, int t)`**
(TrackSelectionView calls it at 0x4003bc64). It clamps t to 0..15, writes
the index and posts `ProjectSettingsActiveTrackChangedInfo`. [V] by the
write watch. `0x4001d2ae` is a near-identical setter that the key path does
not use. [D]

**`Track* 0x400157bc(Project*)`** returns the active track of the current
pattern. [V]: the grid handler passes its result straight to `setTrig`, and
the `Track*` that `setTrig` got after TRK+3 was Pattern+0x70+2*0x58.

## 2. Routines

### 2.1 Trigs

All of these take `Track*` (cdecl, arguments on the stack).

| routine | address | tag |
|---|---|---|
| `setTrig(Track*, int step, bool on)` | **0x400261c2** | [V] |
| `setLockTrig(Track*, int step, bool on)` | **0x4002622a** | [V] |
| `clearTrig(Track*, int step, bool keepLock)` | 0x400262c8 | [D] |
| `setStepFlags(Track*, int step, u16 mask, bool set)` | 0x40026050 | [V] |
| step reset | 0x40025f36 | [D] |
| `Track::length(Track*)` | 0x40024700 | [D] |
| `Track::stepFlag(Track*, step, mask)` | 0x40023b32 | [D] |

What each does:

- **`setTrig`** does `setStepFlags(1, on)`, then clears overrides 0x800,
  0x2000 and 0x4000.
  - Static: the grid handler `0x40033c24` / `0x40034ec0` calls it.
  - Run time: a press in grid record called it with
    (Track(active), step, 1), and the step word went 0→0x0281.
- **`setLockTrig`** is the FUNC + step path. At run time FUNC+trig7 made
  0x6801.
- **`clearTrig`** is the grid's "existing trig" path (mode 1 of 0x40093522).
- **`setStepFlags`**:
  - setting bit 0 on an empty step runs the step reset 0x40025f36 (defaults
    and default bits);
  - clearing bit 0 calls 0x40024e52 and 0x400247f0, which clear that step's
    locks;
  - it posts `TrackStepChangedInfo` (vtable 0x40181c70) through vslot 16.

**Calling `setTrig` from outside the grid works and refreshes the UI.**
[V, emulator]: probe p8 hooks KEYDISP 0x400084fe. On an UP press it
redirected the CPU into `setTrig(Track(active), 0, !current)` and returned
into the stock dispatcher. Trig 1 of track 1 went 0x2281→0x0280. The change
notification alone then caused `0x400c9a72` (LEDs dirty) on the grid view
and `0x400c9a3a` (invalidate) on four views. Without the redirect, only the
two usual invalidates followed the press.

### 2.2 Redraw

| routine | address | tag |
|---|---|---|
| `View::invalidate(View*)` | 0x400c9a3a | [D] |
| `View::setLedsDirty(View*)` | 0x400c9a72 | [D] |
| popup message | 0x400c9b3e | [D] |
| status message | 0x40093ab0 / 0x40093a56 | [V] |

- `View::invalidate` sets view+0x14 and tells its controller (0x400ca57e).
  digihealth `os154.inc` calls it `INVALIDATE`.
- `View::setLedsDirty` sets view+0x15 and tells the controller (0x400ca594).
  The grid calls it after every trig edit.
- The popup takes (View*, std::string*, 0). It shows "COPY TRACK",
  "CLEAR TRACK" and the like.
- The status message takes (obj, const char* / std::string*). At run time it
  showed "Prj must be re-saved!".
- From a mod: the model's change notification already invalidates the views
  that observe the track (see 2.1), so a mod that edits through `setTrig`
  needs no explicit redraw. In `ev_tick`, `ctrl+0x20 = 1` (ADAPTING.md)
  forces a frame.
- **Writing step words directly** (bypassing `setTrig`) would skip the
  notification. [O]: it is not known what refreshes then. Avoid it.

### 2.3 Copy, clear, paste and undo track

These are the grid keys: FUNC+RECORD, FUNC+PLAY and FUNC+STOP while grid
record is on. [V] by call hooks, and the step words were cleared and
restored.

| routine | address |
|---|---|
| `PatternGridView` copy | 0x40034520 (vtable slot 12) |
| `PatternGridView` clear | 0x40035650 (slot 13) |
| `PatternGridView` paste | 0x4003556c (slot 14) |
| `Track copy(Track*)` | 0x400268c4 |
| `Track clear(Track*, 1)` | 0x400279e6 |
| `Track paste(Track*, 1)` | 0x400277f2 |
| `Track undo(Track*, kind)` | 0x40027360 (kind 1 = undo clear, 2 = undo paste; tried first) |

Strings: "COPY TRACK", "CLEAR TRACK", "PASTE TRACK", "UNDO CLEAR",
"UNDO PASTE".

### 2.4 Sequencer

| what | address | tag |
|---|---|---|
| tick ISR (transport start, MIDI clock 0xf8) | 0x4006e75a, the same as 1.53; `pea 0xf8` still at 0x4006e992 | [D] |
| transport start (writes 1 to the state words) | 0x4006e8fe; digiemu `symbols.resolve` gives `transport_start` = 0x4006e8fe | [V] |
| main sequencer tick ISR (saves d0-a6, ends in `rte` at 0x4007147e) | 0x4007041c | [D] |
| **audio-track step fire** `(t, pattern_t*, ?, step, ?, ?)` | **0x4006f4be** | [V] |
| MIDI-track step fire (4 notes) | 0x4006f846 | [V] |

The main tick ISR calls 0x4006f4be for t ≤ 7 and 0x4006f846 for t > 7, once
for every step of every track.

How the audio step fire decides:

- it tests `step word & 1`, then the trig condition (+0x200) or the
  probability (+0x38c);
- it then resolves the locks against the track defaults.

The [V] check: during 3 s of PLAY, the code past the `& 1` test (0x4006f52e)
was reached for exactly the (track, step) pairs whose step word had bit 0
set, 28 of 28, though every step was entered.

**Euclid hook point.** The per-step decision is in 0x4006f4be, at interrupt
level. A generator should not run there. It should rewrite step words
through `setTrig` from the UI task: `ev_tick` or `ev_key`.

### 2.5 Temp save / reload pattern (FUNC+YES / FUNC+NO)

`MainScreenView::consumeKeyEvent` = **0x4002dea6** (vtable 0x40183260, slot
2). It switches on the key id (`0x400c33a4` → ev+12): YES = 12, NO = 13.
These match digiemu's measured panel map.

| combo | calls | tag |
|---|---|---|
| FUNC+YES | **`savePattern(Project*, toTemp=1, pattern, seq=1, kit=1)` = 0x40016b16** | [V] dispatch: hook seen on FUNC+YES with (proj, 1, 0, 1, 1) |
| FUNC+NO | **`reloadPattern(Project*, fromTemp=1, pattern, seq=1, kit=1)` = 0x40017c16** | [V] dispatch |

- `toTemp` selects slot 128, the "Temp Area". Strings: "Ptn saved to ",
  "Ptn reloaded from ", "Temp".
- The effect of the reload is [O] in the emulator. Both calls showed "Prj
  must be re-saved!", because the first-boot project fails the version
  check (0x400e3c26 != 16). The step data did not change.
- Without FUNC, YES and NO call 0x400938a8 and 0x400938e8 instead. [D]
- Menu versions: `PatternSaveMenuView`, `PatternReloadMenuView` ("SAVE
  PATTERN TO", "RELOAD PATTERN FROM SAVED", "RELOAD SEQ. FROM SAVED"), and
  `ProjectManager::userCopy/userClear/userPaste`. [D] (RTTI only)

## 3. UI

### 3.1 Key events and FUNC combos

`KeyEvent`: +12 is the key id and +16 the flags. [V]: the accessors at
0x400c33a4.. agree with ADAPTING.md.

| bit of +16 | meaning |
|---|---|
| 0 | pressed |
| 1 | FUNC held (`0x400c3438`) |
| 3 | repeat |

`0x400c3448` = "fresh press" (pressed and not repeat).

- Key ids follow digiemu's map: trig 1-16 = 24..39, YES 12, NO 13, FUNC 1,
  RECORD 9 and so on.
- FUNC combos are not a table. Each view's `consumeKeyEvent` (View vtable
  slot 2) tests `isFunc(ev)` inline after switching on the id. Examples:
  MainScreenView 0x4002dea6, PatternGridView 0x400345a0.
- The top-level dispatcher is KEYDISP 0x400084fe (core's `ev_key` site
  0x4000b770 calls it).
- A mod sees every key first through `ev_key`.

### 3.2 Parameter pages

[D]. The formatter is [O].

- A page view (`AmpPageView` ctor 0x40037286, `FilterPageView`, …) calls the
  base `ParameterPageView` ctor 0x40031d14 with a `std::vector<int>`. The
  vector holds one page/group id from the small table at 0x40183040..
  (AmpPageView, ctor 0x40037286, gets {8}; FilterPageView, ctor 0x4003747c, gets {6}).
- The per-parameter descriptors are a table of 52-byte (0x34) records near
  0x401aa000..0x401ac000. For example, the FREQ record starts at 0x401aa6e8.
- Fields, as far as read:

| off | field | tag |
|---|---|---|
| +0x00 | group (6 here) | [D] |
| +0x04 | index | [D] |
| +0x08 | min | [D] |
| +0x0c | max, 8.8 fixed (0x7f00 = 127) | [D] |
| +0x10 | default | [D] |
| +0x14 | flag | [O] |
| +0x18 | high half = MIDI CC (FREQ 0x4a = 74, RESO 75, TYPE 76, ATK 70, matching the manual's CC chart) | [D] |
| +0x1c, +0x20 | [O] (NRPN?) | [O] |
| +0x24 | flags / formatter id? (0xe00) | [O] |
| +0x28 | long name ("Frequency") | [D] |
| +0x2c | group name ("Filter") | [D] |
| +0x30 | short name ("FREQ") | [D] |

How an encoder is bound to a record, and where the value formatter lives,
are open.

### 3.3 Hook bus (core 2.1) and what a Euclid mod lacks

Core 2.1 provides these events (ADAPTING.md): `ev_tick` (30 Hz, UI task),
`ev_draw`, `ev_key`, `ev_enc`, `ev_settings`, `ev_render_in`,
`ev_render_out`, plus SRC machine slots.

A Euclid mod still lacks:

1. **A sequencer-step or bar event.** There is no event when a step or the
   pattern wraps. It can be approximated by polling the master step
   0x4199ec30 in `ev_tick` (30 Hz is coarser than 16ths above ~112 BPM), or
   by hooking 0x4006f4be, which is at interrupt level.
2. **Pattern-changed / pattern-loaded / track-selected events.** These could
   be polled: 0x4197c6b4, and pattern_t+0x1ec64 behind 0x4199ec38.
3. **A parameter-page API.** Defining a page with 8 encoders, names, ranges
   and a formatter is not exposed (3.2 is open).
4. **A view or overlay API.** Only `ev_draw` (draw over the frame) and the
   popup routine 0x400c9b3e are available.

## 4. Mod memory

[D] from elekloader `devices/digitakt_mk1.py` and `mods/core/core.s`.

| area | range | holds |
|---|---|---|
| DDR `ddr` | 0x47BE0000-0x47C00000 (128 KB, below the audio DMA ring) | every mod's `.run` + `.bss` |
| SRAM `sram-tail` | 0x8000F700-0x80010000 | `.fast` (2304 bytes in all) |
| SRAM `sram-block` | 0x80003360-0x80008000 | FAST AUDIO's copy |

- Core's `boot` replaces the `jsr` at 0x40000538. It copies the blob that
  the build appends at the end of the main OS (0x4025DA40 on 1.54) to
  `__run_start`, zeroes `.bss`, and goes on with the displaced call.
- The linker places every mod's sections, so a mod never hard-codes its own
  addresses.

## 5. The 1.53 anchors in 1.54

| 1.53 (tools/seqtest.py) | 1.54 | tag |
|---|---|---|
| 0x4199dc2c transport flag | **0x4199ec2c** | [V]: `symbols.resolve` → `transport_state`; it read 1 after PLAY |
| 0x4199dc30 current (master) step | **0x4199ec30** | [V]: the code writes it at 0x4006e816 / 0x40071358; it moved after PLAY |
| 0x4199dc31 tick in step | **0x4199ec31** | [V]: incremented at 0x40071306; it moved after PLAY |
| 0x4006e75a tick ISR | 0x4006e75a (unchanged) | [D]: the same prologue; `pea 0xf8` still at 0x4006e992 |
| 0x4006edf4 SEQ_START | 0x4006edf4 (a function entry in 1.54 as well) | [D] |

0x4199ec30 is a global step counter: it wraps at `0x4197c6e4`, with ticks per
step from the table at 0x4018ed0c. Per-track playheads are bytes at
0x4199ebfc[16]. [D]

## Open

- **[O]** What the step-flag bits 0x80, 0x200 and 0x400 are (SYN, FLTR or
  LFO trig), and bits 0x4, 0x8, 0x10, 0x20 and 0x8000.
- **[O]** The step arrays at 0x140, 0x180, 0x1c0 and 0x240, and the
  53-byte tail of each track's p-lock block.
- **[O]** Whether FUNC+NO reload restores the step data. It is blocked in
  the emulator by "Prj must be re-saved!". A saved project, or the hardware,
  is needed.
- **[O]** The parameter-page encoder binding and the value formatter.
- **[O]** Thread safety of `setTrig` from `ev_tick` while playing. It ran
  safely from the key path (the same task the stock grid uses), but the
  sequencer ISR reads the same words unlocked. The stock code does the same,
  so the risk is probably benign.
- **[O]** What +0x18 in PatternSettings is, and why the master length read 1
  in the snapshot.
