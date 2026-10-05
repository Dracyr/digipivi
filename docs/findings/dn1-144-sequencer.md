# Digitone mk1 OS 1.44: sequencer, pattern data, UI hooks and controller modulation

Static analysis of the stock 1.44 main OS (section 3, loaded at 0x40000400,
sha256 `fce648a9…68e4`), checked at run time on **OS 1.43** (sha256
`3831a477…7414`) in digiemu, which supports only 1.43. Stock 1.44 boots in
digiemu to the main page but its DSP never comes up ("DSP BOOT FAILURE", the
`dsp_boot_task` signature does not resolve) and fwcheck never settles, so all
emulator work is on 1.43. No firmware bytes are reproduced here.

Tags: **[V]** verified two independent ways (disassembly plus an emulator
watch or call hook, in 1.43), **[D]** read once in disassembly, **[O]** open.
A 1.44 address is [V] only when the same code is at the same address in 1.43
(true for nearly all of 0x40016fc0..0x4004ffff) or the 1.44 value follows from a
[V] 1.43 value by a rule checked elsewhere (RAM globals: 1.44 = 1.43 + 0x1000,
checked on Project**, pattern_t*, transport). Everything else ported by
signature is [D]. src/dn1_144.h is the header; src/dn1_143.h has the 1.43
values used for tests.

How the evidence was gathered:

- `tools/rttiscan.py` (digiemu) on both images: 989 typeinfos, 1809 vtables.
  Class names below come from there (`Project`, `Pattern`, `Track`,
  `PatternSettings`, `PatternParamLocks`, `KitActive`, `Sound`,
  `SoundModConf`, `ModSetupView`, `ModDestListView`, `SMStates`, …). Data
  vtables moved by −0x350 in 1.43.
- A masked byte-signature porter (`$S/re-dn1/port.py`, scratch) maps each 1.44
  routine to 1.43: 0x40016fc0..0x4004ffff did not move; 0x4009xxxx moved
  −0x20, 0x400abxxx −0x90, 0x400cxxxx −0x1a8, 0x400e5xxx and 0x4014xxxx −0x274.
- Emulator: `emu.session.Session` (hle off) on the settled stock 1.43 work
  folder `out/check-dn143/work/build/dn1-c5a54cc05b/`, with `UC_HOOK_CODE`
  call hooks, `UC_HOOK_MEM_WRITE/READ` watches. Probes are in `$S/re-dn1/p*.py`.
  Each run was a few emulated seconds. The sequencer only advances with the
  audio model on (`audio=True`): the DN's sequencer clock follows the audio DMA.

## 1. Data model

### 1.1 Object graph

| what | 1.44 | 1.43 | tag | evidence |
|---|---|---|---|---|
| `Project*` singleton | `*(u32*)0x419f0de0` | `0x419efde0` | [V] | getter `0x40149fba` (1.43 `0x40149d46`) allocates 0x37590 bytes and stores it; at run time the object has Project's vtable |
| `ProjectSettings` object | Project+0x30 | same | [V] | Project ctor `0x4002a788` passes +48 to the PS ctor; vtable at run time |
| `KitActive` object | Project+0x250 | same | [V] | ctor `0x4001e682`; vtable at run time |
| `Pattern` objects (128) | Project+0x1184+0x38c·n | same | [V] | `0x40025c56` does `mulsl #908; addil #4484`; Pattern vtable and data pointer at run time |
| `Track` objects (8) | Pattern+0x70+0x58·t, t=0..7 | same | [V] | Pattern ctor loops 8×88; `0x4002325e`; vtable, +0x38 = t at run time |
| `PatternSettings` | Pattern+0x2c | same | [V] | ctor call; data pointer = pattern_t+0x160f8 at run time |
| `PatternParamLocks` | Pattern+0x330 | same | [V] | data pointer = pattern_t+0x1e80 at run time |
| `Sound` objects (4) | KitActive+0x60+0x328·t, t=0..3 | same | [V] | KitActive ctor loops 4×808; Sound vtable at run time |

Track object fields (same as the Digitakt): +0x10 `track_t*`, +0x2c
`PatternParamLocks*`, +0x38 index, +0x3c owning `Pattern*` [V] (setters
`0x40034a1e/30/3c`, values at run time). Every model object keeps its data
pointer at +0x10 (vtable slot 10) [V].

**Tracks:** 8 per pattern: 0-3 synth (FM) tracks, 4-7 MIDI tracks [V]: the
main ISR calls the synth step fire for t ≤ 3 and the MIDI one for t > 3, and
at run time tracks 4-7 went only to the MIDI fire.

- `Track* 0x40025c8c(Project*)` = active track of the current pattern [V]
  (the MIDI-record path passes it to `setTrig`; same address in 1.43).
- `Pattern* 0x40025c56(Project*)`: current pattern number comes from
  `0x4009446a` (reads pattern_t+0x16119) [D].

### 1.2 The working pattern buffer

**`*(u32*)0x4138f214` (1.43 `0x4138e214`) = the active `pattern_t`** [V]:
getter `0x4009447c`; the main ISR passes it to the step fire; at run time
Pattern+0x10 and every Track+0x10 point into it at the offsets below.
`0x4138f21c` is a second pattern_t pointer the ISR uses for some tracks [O]
(queued pattern?).

| offset | size | content | tag |
|---|---|---|---|
| 0x00000 + 976·t | 976 (0x3d0) | `track_t`, 8 of them | [V] |
| 0x01e80 + 10319·t | 10319 | p-locks of track t | [V] base, [D] layout |
| 0x160f8 | | `PatternSettings` data (layout as Digitakt: +0x12 tempo×120, +0x14 master length, +0x19 scale mode, +0x1a master scale) | [V] base, [D] fields |
| 0x16119 | s32, unaligned | current pattern 0..127 | [V] (0 on A01, 1 after PTN+2) |

### 1.3 track_t (976 bytes)

| off | type | meaning | tag |
|---|---|---|---|
| 0x000 | u16[64] | **step flags** | [V] |
| 0x080 | s8[64] | lock, −1 = none (velocity?) | [D] reset to −1 on a new trig |
| 0x0c0 | s8[64] | lock, −1 = none (length?) | [D] |
| 0x100 | s8[64] | micro timing ±23 (setter `0x40035a30` takes 64±23) | [D] |
| 0x140 | s8[64] | **trig condition**, −1 = none (then probability 0x3c8) | [D] the step fire branches on it |
| 0x180 | s8[64] | **sound lock**, −1 = none; synth tracks only (setter `0x40035754`, 0..127) | [V] dn1-pattern-storage.md |
| 0x1c0 | s8[64][8] | 8 bytes per step: byte 0 from default 0x3c0 on a new trig, bytes 1-7 cleared (notes / chord?) | [O] |
| 0x3c0..0x3c2 | u8 | defaults (0x3c0 velocity?) | [D] |
| 0x3c3 | u16, unaligned | bit 9 / bit 10 = default FLT.T / LFO.T | [D] |
| **0x3c5** | s16, unaligned | **per-track length** (64 on T1 and T4, 16 on others in the factory A01) | [V] |
| 0x3c7 | s8 | per-track scale index | [D] (2 at run time) |
| 0x3c8 | s8 | default trig probability | [V] 100 |
| 0x3ca..0x3cf | | 0..8 (def 4), 0..115 (def 60), ±36, 0/1, −1..34, bool | [O] |

**Step-flag word bits** [V] (write watch + call hooks):

| bit | meaning |
|---|---|
| 0x0001 | **note trig**. A grid press: `setTrig(Track, step, 1)` → `setStepFlags(1,1)`, word 0x0010 → 0x0011. |
| 0x0002 | **lock (trigless) trig**. FUNC+grid press: `setLockTrig` → `setStepFlags(2,1)`, word 0 → 0x0002. Setting bit 0 on a step with bit 1 clears bit 1. |
| 0x0010 | set on every other step of the factory pattern without trigs; kept through a set/clear | [O] |
| 0x2000, 0x4000 | per-step overrides; the step reset clears them (`andi #~0x6000`) | [D] |

The step fire passes a step when `word & 3` is non-zero (note or lock trig).

### 1.4 P-locks (pattern_t + 0x1e80) [D]

`0x40023c90` / `0x40023d22`: s16 at `base + t·10319 + step·160 + p·2`, p =
0..78 (79 lockable parameters), −1 = none; word 79 (+158) is a per-step word.
10319 = 64·160 + 79 [O for the tail].

### 1.5 Active track

| what | 1.44 | 1.43 | tag |
|---|---|---|---|
| ProjectSettings data | 0x41368cd8 | 0x41367cd8 | [V] 1.43 |
| **active track** s32 (data+8), 0..7 | **0x41368ce0** | 0x41367ce0 | [V] 1.43 |

- Getter `0x4002c6ba(ProjectSettings*)` [D].
- Pressing T2 called `0x4002ffae(PS*, 1)` then `0x4002ff18(PS*, 1)` (identical
  bodies: clamp 0..7, write, post `ProjectSettingsActiveTrackChangedInfo`);
  the write came from 0x40030000 inside the first [V]. `0x4002c71a` is a
  third setter (no extra work) [D].

## 2. Routines

### 2.1 Trigs (all take `Track*`, same address in 1.43 and 1.44)

| routine | address | tag |
|---|---|---|
| `setTrig(Track*, int step, bool on)` | **0x400369a2** | [V] |
| `setLockTrig(Track*, int step, bool on)` | **0x400369e0** | [V] |
| `clearTrig(Track*, int step, bool keepLocks)` | 0x40036a1e | [V] |
| `setStepFlags(Track*, int step, u16 mask, bool set)` | **0x4003673a** | [V] |
| step reset (defaults for a new trig) | 0x4003666c | [D] |
| `Track::length(Track*)` | 0x40035618 | [D] |
| `Track::stepFlag(Track*, step, mask)` | 0x40034a4a | [D] |

- Unlike the Digitakt, **`setTrig` is just `setStepFlags(1, on)`**: it does
  not clear override bits [V]. A second press on an existing trig goes through
  `clearTrig(t, s, 0)` = `setTrig(off)` + `setLockTrig(off)` [V].
- `setStepFlags` posts `TrackStepChangedInfo` (vtable 0x40196b5c) through
  vslot 16; clearing both trig bits calls 0x40035ac4 / 0x40035708 / 0x400357ec
  (lock and step-data resets) [D]. One grid press caused ~10 `invalidate` and
  ~11 `setLedsDirty` calls [V], so a mod that edits through these needs no
  explicit redraw.

### 2.2 Redraw

| routine | 1.44 | 1.43 | tag |
|---|---|---|---|
| `View::invalidate(View*)` (sets +0x14) | 0x400e539e | 0x400e512a (digihealth `INVALIDATE`) | [V] hooked |
| `View::setLedsDirty(View*)` (sets +0x15) | 0x400e53d6 | 0x400e5162 | [V] hooked |
| popup (View*, std::string*, 0) | 0x400e54a2 | 0x400e522e | [D] |

### 2.3 Copy / clear / paste / undo track [D]

`PatternGridView` (vtable 0x401990bc) slots 12-14 = 0x40046fce copy,
0x400482e6 clear, 0x40048202 paste. They call `Track copy 0x4003718c(Track*)`,
`clear 0x4003879a(Track*, 1)`, `paste 0x400385a6(Track*, 1)`, and try
`undo 0x40037cc2(Track*, 1 clear | 2 paste)` first.

### 2.4 Sequencer

| what | 1.44 | 1.43 | tag |
|---|---|---|---|
| transport state u32 (1 = playing) | 0x4138f208 | 0x4138e208 | [V] (digiemu `transport_state`; read 1 after PLAY) |
| master step u8 / tick u8 | 0x4138f20c / 0x4138f20d | 0x4138e20c / 0x4138e20d | [V] moved while playing |
| **per-track step u8[8]** | **0x4138f1f0** | 0x4138e1f0 | [V] ran 0..63 on the 64-step tracks, wrapped at 16 on the others |
| per-track tick u8[8] | 0x4138f1f8 | 0x4138e1f8 | [D] |
| transport start | 0x4009393a | 0x4009391a | [D] digiemu `transport_start` |
| main sequencer ISR (saves d0-a6, `rte`) | 0x40095538 | 0x40095518 | [D] |
| **synth-track step fire** `(t, pattern_t*, ?, step, …)` | **0x4009451e** | 0x400944fe | [V] |
| first instruction past the `(word & 3)` test (d4 = t, d3 = step) | **0x40094594** | 0x40094574 | [V] |
| MIDI-track step fire | 0x400948c0 | 0x400948a0 | [V] called for t = 4..7 only |

[V] check: 3 s of PLAY on the factory A01 (audio on). The step fire was
entered 72 times for t = 0..3; the hook past the test fired only for trig
steps (T1: 6, 16; T4: 8, 16; their step words have bit 0 set there). Step 0 at
PLAY start is not seen, as on the Digitakt. The audio had a 6243 peak (the FM
engine on the second CPU plays the factory pattern).

The step fire then tests the condition (+0x140) or the probability (+0x3c8)
and resolves locks. **Live Euclid hook point:** 0x40094594 (interrupt level).
As on the Digitakt, a generator should edit step words through `setTrig` from
`ev_tick`/`ev_key` instead.

### 2.5 Temp save / reload (FUNC+YES / FUNC+NO) [D]

`MainScreenView::consumeKeyEvent` = 0x4003f3c8 (jump table on key id 1..73).
FUNC+YES posts a job that calls `savePattern 0x40027a00(Project*, 1, ptn, 1,
1)`; FUNC+NO `reloadPattern 0x40027e4a(Project*, 1, ptn, 1, 1)`. At run time
both show "Prj must be re-saved!" (first-boot project), as on the Digitakt.

## 3. UI

### 3.1 Keys

KeyEvent: +12 key id, +16 flags (bit 0 pressed, bit 1 FUNC = `0x400ded70`,
bit 3 repeat) [D], the Digitakt layout. **Firmware key ids equal digiemu's
measured panel codes** [V] (MainScreenView's jump table has YES 13, NO 14,
page keys 20-25, T1-T4 42-45, and the keys pressed by those codes did what
the table says): FUNC 1, RECORD 10, PLAY 11, STOP 12, YES 13, NO 14, UP 15,
DOWN 16, LEFT 17, RIGHT 18, PAGE 19, TRIG 20, SYN1 21, SYN2 22, FLTR 23, AMP
24, LFO 25, trig n = 25+n, T1-T4 42-45. KEYDISP (core `ev_key` site) =
0x40016fc0 in both [D].

### 3.2 Combos and page repeats (stock 1.43, from the TRIG page) [V]

One fresh session per combo (`$S/re-dn1/p3.py`), screens compared by hash
and looked at.

| combo | stock opens |
|---|---|
| FUNC+TRIG | **SOUND menu** (key scaling, portamento, … PITCH BEND, VELOCITY MOD, MODULATION WHEEL, BREATH CONTROLLER, AFTERTOUCH) ![](dn1/func-trig.png) |
| FUNC+SYN1 | Arpeggiator ![](dn1/func-syn1.png) |
| FUNC+SYN2 | Chorus ![](dn1/func-syn2.png) |
| FUNC+FLTR | Delay ![](dn1/func-fltr.png) |
| **FUNC+AMP** | **Reverb** (so DN2's Euclid combo is taken on DN1) ![](dn1/func-amp.png) |
| FUNC+LFO | Internal Mixer ![](dn1/func-lfo.png) |
| FUNC+PAGE | track/pattern length (scale) page ![](dn1/func-page.png) |
| FUNC+YES / FUNC+NO | temp save / reload ("Prj must be re-saved!") |
| FUNC+UP / FUNC+DOWN | "Octave: +1/−1" header |
| FUNC+LEFT / FUNC+RIGHT | **no visible change** |

| key pressed 1, 2, 3 times | 2nd press | 3rd press |
|---|---|---|
| **TRIG** | **nothing (same screen)** | nothing |
| SYN1, SYN2, FLTR, LFO | second sub-page | back to the first |
| AMP | second sub-page "Amplitude (2/2)" ![](dn1/amp-2nd-press.png) | back to the first |

So, unlike the Digitakt, AMP has two pages on the DN; **TRIG pressed again on
the TRIG page is the only free page-repeat**, and every FUNC+page combo is
taken. Recommendation: the same as the Digitakt, TRIG→TRIG for the Euclid
page (a mod sees every page key in `ev_key`), FUNC+LEFT/RIGHT as spare.

**The TRIG repeat changes no model state** [V]: `tools/ramdiff.py` on the 1.43
folder with `tests/ramdiff-trig-control.keys` vs `tests/ramdiff-trig-twice.keys`
(unchanged, they use the TRIG label), 128 MB of DDR at 2100 ms: 25 ranges,
2826 bytes, none inside the Project object (0x41a710a0..+0x37590 in that run),
the active pattern_t (0x407fc414..), the ProjectSettings data (0x41367cd8) or
the kit's sound data (0x413052ac..). They are task stacks, queues and heap
bookkeeping. One run.

## 4. Controller modulation

### Summary

| question | answer | tag |
|---|---|---|
| sources | velocity, pitch bend, mod wheel, breath controller, aftertouch | [V] menu + RTTI |
| slots per source | **4**, each {destination, depth} | [V] |
| depth range | s16 8.8 fixed, clamped −128.00..+127.00 (setter clamps −32768..32512) | [V] display 22.00 = 0x1600 |
| scope | **per Sound, i.e. per synth track 1-4, stored in the pattern's kit** | [V] |
| persistence | changes with the pattern: A02's kit has different routing, and the Sound data pointer moves when the pattern changes | [V] |
| destination list | **not the same as the LFO lists**: every track parameter whose descriptor has mod flag 0x200. That is the LFO1 list (0xe00: SYN, FILTER, AMP parameters) plus LFO1's and LFO2's own parameters; LFO2's list (0x600) is LFO1's plus LFO1's parameters | [V] masks hooked on all three pages |
| setter (UI + engine) | `SoundModConf::setDest 0x400ab800` / `setDepth 0x400ab6c2` (1.43 0x400ab770 / 0x400ab632) | [V] called by the setup page |
| live controller values | s16 per synth track, value = MIDI value·256, in SRAM: mod wheel 0x80004640/0x80004690, breath 0x80004638/0x80004680, aftertouch 0x80004630/0x80004670 (set / read-back, +2·t); written through `SMStates` | [V] for MW, BC, AT (poked, the setup page's bar followed) |
| mod reads live breath/MW | **feasible**: read 0x80004680+2·t (breath) or 0x80004690+2·t (MW) in `ev_tick` | [V] the stock page reads the same word |
| mod adds its own destination | not feasible as a new entry; only existing parameters (by flag) | [D] |

### 4.1 Where the routing is stored

- Each `Sound` (KitActive+0x60+0x328·t) holds one `SoundModConf` per source
  (RTTI: `SoundModConf : ValueWithMirror<modTarget_t[4], modTargetStorage_v1_t[4]>`):
  MOD WHEEL at Sound+0xb0, PITCH BEND +0x148, BREATH CONTROLLER +0x1e0,
  AFTERTOUCH +0x278 (names from the Sound ctor `0x4003259a`), plus a velocity
  mod object at +0x2c [V: the MODULATION WHEEL page called the setters on
  Sound0+0xb0, PITCH BEND on +0x148].
- Their data are 16 bytes each inside the Sound's `sound_struct` (kit data):
  velocity +0xbb, PB **+0xcf**, MW **+0xdf**, BC **+0xef**, AT **+0xff**
  (`Sound::setData 0x40030d90`) [V: the objects' data pointers at run time].
- Slot i at +4·i: s16 depth (8.8), s16 destination (the descriptor's +4
  "logical parameter id"; 0 = none). Factory A01 track 1 MW: slot 2 = FILT
  FREQ 22.00, slot 3 = SYN DTUN 85.00, which is what the page shows [V].
  ![](dn1/modwheel-setup.png)
- **Per pattern.** DN mk1 patterns carry their own kit. Switching A01 → A02
  moved Sound0's data pointer (0x413052ac → 0x41305c34) and its MW bytes
  changed to A02's own routing; back on A01 they were A01's again [V]. So a
  routing set in A01 does not follow to A02; it is saved with the kit.

### 4.2 The setters

| routine | 1.44 | 1.43 | tag |
|---|---|---|---|
| `SoundModConf::setDepth(this, slot 0..3, s32 depth8.8)` | 0x400ab6c2 | 0x400ab632 | [V] |
| `SoundModConf::setDest(this, slot, descriptor index)` | 0x400ab800 | 0x400ab770 | [V] |
| `getDest(this, slot)` / `getDepth(this, slot)` | 0x400ab66e / 0x400ab760 | 0x400ab5de / 0x400ab6d0 | [D] |

Both write the kit data and post a change (info vtable 0x40195dfc) through the
model's notify slot, which is what updates the UI and re-sends the sound to
the engine [D]. The engine copy: `0x4009c286` (1.43 `0x4009c266`) copies
`sound_struct+0xb2` (148 bytes, which includes all mod slots) into SRAM
(0x80003a64 + 148·n) [V: memcpy hook during PLAY]; the render then copies it
again every block. A mod should call the two setters (on
`KitActive+0x60+0x328·t + {0xb0,0x148,0x1e0,0x278}`) rather than poke bytes.

The SOUND menu (FUNC+TRIG) items open `ModSetupView` (MODULATION SETUP, four
columns: destination on A-D, depth on E-H, a live-value bar on the left) and
the destination encoder opens `ModDestListView`, which previews each entry by
calling `setDest` while scrolling and restores it on NO [V].
![](dn1/modwheel-destlist.png)

### 4.3 Destination list vs LFO [D, partly V]

`0x40021cec(ParameterSet*, mask)` builds the list: every logical parameter
0..78 of the track whose descriptor flags (+0x24 in the 60-byte table at
0x4018d454; 1.43 0x4018d104) contain all bits of `mask`. Callers:

| list | mask |
|---|---|
| controllers (`ModSetupView`, 0x400c8190) | **0x200** [V] |
| LFO1 DEST (descriptor 52 has flag bit 17) | 0xe00 [V] (LFO page 1/2) |
| LFO2 DEST (descriptor 61 has flag bit 16) | 0x600 [V] (LFO page 2/2) |

[V]: a hook on `0x40021cec` saw mask 0x200 every time the MOD WHEEL list was
scrolled, 0xe00 when the DEST encoder turned on LFO page 1/2, 0x600 on page
2/2.

Descriptor flags: SYN (algorithm, ratios, offsets, envelopes A/B, levels,
detune, feedback, mix, …), FILTER (freq, reso, ADSR, env depth, env delay,
base, width), AMP (ADSR, drive, pan, volume, three sends) all have 0xe00;
LFO1 SPD/MULT/FADE/WAVE/SPH/MODE/DEP have 0x600; LFO2's have 0x200. So:

- LFO1 can modulate SYN, FILTER and AMP parameters;
- LFO2 additionally LFO1's parameters;
- **the controllers additionally LFO2's parameters**. Their list is a superset
  of both LFO lists; nothing else differs.
- On screen the MOD WHEEL list runs META:None, LFO1 (Speed, Multiplier,
  Fade In/Out, Waveform, Start Phase, Trig Mode, Depth), LFO2 (the same),
  SYN, FILTER, AMP. A setDest hook while scrolling to the end visited
  descriptors from all five groups in that order (54, 60, 107…141, 27…37,
  38…47) [V]; the encoder accelerates, so not every entry was captured.

### 4.4 Live controller values

`SMStates` (a `StaticSingleton`, getter 0x4014a4a4, 1.43 0x4014a230, 0x20
bytes) has a set/get pair per source; each set clamps, writes the engine
array with `0x4009c250(base, track 0..3, value)` (1.43 0x4009c230) and
notifies observers:

| SMStates set / get (same in 1.43) | engine set array / read-back array (SRAM, s16[4], same in 1.44) | which | tag |
|---|---|---|---|
| 0x40030b92 / 0x40030bba | 0x80004640 / 0x80004690 | **mod wheel** | [V] |
| 0x40030bc6 / 0x40030bee | 0x80004638 / 0x80004680 | **breath controller** | [V] |
| 0x40030af4 / 0x40030b1c | 0x80004630 / 0x80004670 | **aftertouch** | [V] |
| 0x40030b28 / 0x40030b82 | 0x80004648 (bipolar) / shadow 0x40555a00 (1.43 0x40554a00) | **pitch bend** (`AnalogControllersView`) | [D] |
| 0x40030bfa / 0x40030c22, 0x40030c2e / 0x40030c56 | 0x80004628 / 0x80004660, 0x80004620 / 0x80004650 | two more sources | [O] |

[V] for the first three: with each setup page open (1.43, track 1), writing
0x5000 to each array pair in turn moved the page's live-value bar for exactly
one array: MOD WHEEL ↔ 0x80004640/90, BREATH CONTROLLER ↔ 0x80004638/80,
AFTERTOUCH ↔ 0x80004630/70; the bar read **80** for 0x5000, so the value is
the MIDI value ·256 (0..127·256). The page reads the read-back array through
the SMStates getter; the set array is what `0x4009c250` writes. All were 0
at rest. Index = synth track 0..3 (the SMStates setters take the active
track).

`AnalogControllersView` is the Digitone Keys' wheel view: it reads and writes
pitch bend and mod wheel for the active track through SMStates
(`PitchBendSetupView`, `ModWheelSetupView` strings; COPY/CLEAR/PASTE
PITCH BEND / MODWHEEL MODULATIONS). digiemu does not model the Keys' wheels
or MIDI input, so no live value could be injected from outside [O].

### 4.5 Feasibility for a mod

- **(a) Read the live breath / mod-wheel value to drive its own parameter:
  feasible.** The values are plain s16 words in SRAM, per synth track:
  breath `0x80004680 + 2·t`, mod wheel `0x80004690 + 2·t`, aftertouch
  `0x80004670 + 2·t` (value = MIDI·256), the same words the stock setup page
  shows; 1.44 uses the same SRAM addresses [D]. Read them in `ev_tick` (30 Hz)
  and apply the mod's own effect.
- **(b) Add its own entry to the destination list: not feasible in the
  ordinary sense.** The list is computed from descriptor flags over the
  track's 79 existing parameters; a destination is stored as one of those
  parameter ids, and the engine (second CPU) applies it. A mod could set flag
  0x200 on another existing descriptor (the table is in RAM) to expose an
  existing parameter the stock list leaves out, but a mod-defined target has
  no engine code behind it. The workable version is (a): read the controller
  and drive the mod's parameter itself; optionally leave the controller's
  own slots at None.
- **For a per-track "layer" screen** that edits breath/aftertouch routing: call
  `setDest` / `setDepth` on the active track's SoundModConf (the UI and engine
  both update). The routing lives in the pattern's kit, so it changes with the
  pattern; to re-apply the mod's own settings after a pattern change, poll
  pattern_t+0x16119 (current pattern) and `*0x4138f214` in `ev_tick`, or
  watch Sound(t)+0x10 (the data pointer moves on a pattern change) [V for the
  pointer move].

## 5. Mod memory and hook bus

core-dn1 2.0a for 1.44 (elekloader `mods/core-dn1/mod.json`): KEYDISP
0x40016fc0, ENCDISP 0x40017012, DRAWALL 0x400e5f0e; the sites are listed
there. A Euclid mod lacks the same things as on the Digitakt: no step or bar
event (poll 0x4138f1f0 or hook 0x40094594), no pattern-changed event (poll
pattern_t+0x16119), no parameter-page API.

## Open

- **[O]** The two remaining SMStates/engine arrays (0x80004620/28), and pitch
  bend at run time (its page reads a RAM shadow, not the SRAM array).
- **[O]** Whether a real MIDI CC 2 lands in 0x80004638 the same way (no MIDI
  input in digiemu); the stock page reading the word is the evidence.
- **[O]** track_t arrays 0x080/0x0c0/0x1c0 (0x180: sound lock, dn1-pattern-storage.md) and the defaults
  0x3c0..0x3cf; step bit 0x0010.
- **[O]** The `setTrig` toggle from `ev_key` (the Digitakt probe p8) has not
  been run on the DN; the routines are the same kind and were [V] by grid
  presses.
- **[O]** 1.44 at run time: digiemu cannot run its DSP; everything 1.44-only
  is ported.
