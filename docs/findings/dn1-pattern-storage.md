# Digitone mk1 OS 1.44: pattern storage, and room for per-pattern mod data

Question: can a mod keep 25-54 bytes per synth track per pattern (100-216 per
pattern) inside the pattern data, so its settings travel with the pattern the
way the Digitone II's Euclid settings do?

Answer, short:

- **The RAM pattern (`pattern_t`) has no free byte.** Every byte of it is
  saved and loaded, and the candidate `track_t + 0x180` is the per-step
  **sound lock**, used on synth tracks. Nothing a mod writes into RAM pattern
  data is both kept by the stock OS and ignored by it.
- **The saved pattern (`patternStorage_v11_t`) and kit (`kitStorage_v11_t`)
  have free bytes**: 187 per pattern after PatternSettings, 128 in lock
  column 79, 242 at the end of each kit, 4 x 78 inside each kit. The stock
  converters never write or read them, and a project carrying data there
  loads and plays on stock 1.44 exactly as one without [V].
- **The stock OS does not carry them**: it serializes into a zeroed buffer
  and deserializes field by field, so a stock save writes zeros there and a
  load never looks. A mod must write its data after the pattern save and read
  it after the pattern load. Hooking the two converters (`0x400091a0`,
  `0x40009022`) covers every save and load of a pattern: slot save and load,
  the working copy at boot, and FUNC+YES / FUNC+NO. Pattern copy/paste works
  on RAM and needs its own hooks.

Tags: **[V]** verified two independent ways (disassembly and an emulator run,
or two different emulator checks), **[D]** read once, **[O]** open. All
emulator work is stock 1.44 in digiemu 0.3.0, folder
`out/check-gcc13/work/baseline/dn1-d4f200d044/`. No firmware bytes here.

## 1. Names, versions, sizes

From the image's type names (`strings`; `Pattern::updateMirror(patternStorage_v11_t*, …)` etc.):

| type | version | size | where | tag |
|---|---|---|---|---|
| `projectStorage_v14_t` | 14 | 2782212 (0x2a7404) | the file / the mirror | [V] magics checked by the deserializer, sizes by the converters |
| `patternStorage_v11_t` | 11 (u32 at +0) | 0x4800 | 128 at project +0x200 | [V] |
| `trackStorage_v4_t` | 4 | 976 (0x3d0) | 8 at pattern +0x4 | [V] |
| `patternSettingsStorage_v0_t` | 0 | 0xdc slot, 0x21 used | pattern +0x4724 | [V] |
| `kitStorage_v11_t` | 11 (u32 at +0) | 0xa00 | 128 at project +0x240200 (kit n = pattern n) | [V] |
| `soundStorage_v6_t` | 6 | 302 (0x12e) | 4 per kit at kit +0x1c; 128 in the pool at project +0x290204 | [D] |
| also | | | `projectSettingsStorage_v8_t`, `songStorage_v1_t`, `fxSetupStorage_v2_t`, `voiceConfigStorage_v2_t`, `midiSetupStorage_v0_t`, `soundPoolStorage_v6_t`, `globalParamsStorage_v0_t`, `patternStorageContainer_t`, `patternKitStorageContainer_t` | [D] names only |

Older versions (`patternStorage_v1_t` … `v10_t`, `projectStorage_v1_t` … `v13_t`)
have their own shared-pointer types: the loader upgrades old projects.

### 1.1 projectStorage_v14_t [D, partly V]

| offset | content |
|---|---|
| +0x000 | 0xBEEFBACE, u32 14, name[16] at +8, u32 at +0x18 |
| +0x020..+0x1ff | the 480-byte gap (core-dn1's `projdata`) |
| +0x200 | 128 x `patternStorage_v11_t` [V] |
| +0x240200 | 128 x `kitStorage_v11_t` [V] |
| +0x290204 | 128 x `soundStorage_v6_t` (sound pool) |
| +0x299a00 | 0x2e00 bytes of project settings |
| +0x29c800.. | song / other blocks (16 x 0xa00 at +0x29d400) |
| +0x2a7400 | 0xBACEF00C (end magic) |

### 1.2 RAM side

`Project` (`*(u32*)0x419f0de0`) holds **two** copies of the project [V]:

| what | where | |
|---|---|---|
| `project_t` (RAM model, ~12 MB) | `*(Project+0x10)` (0x407fd3f8 at run time) | 128 patterns at +0x1c, stride **0x1611d** (90397); 128 kits at +0xb08e9c, stride 0x988 |
| **the storage mirror**, a full `projectStorage_v14_t` | `*(Project+0x20)` (0x40555ff4) | every model object keeps a pointer into it at +0x20 (Pattern: block n; Track t: block + 4 + 976·t; PatternSettings: +0x4724; PatternParamLocks: +0x1e84) |

**All 128 patterns are expanded in RAM**: Pattern n's data is
project_t + 0x1c + 0x1611d·n, and the active pattern pointer
`*(u32*)0x4138f214` is simply pattern n's [V]. A pattern change switches the
pointer; nothing is loaded [V: no converter ran on PTN changes].

The `updateMirror` lambdas convert each change into the mirror at once (a
trig: the track converter on that step; a lock: `0x4000922c`; a kit change:
the kit converter) [V: write watch, section 4].

## 2. The converters

| routine | args | does | tag |
|---|---|---|---|
| `SERIALIZE` 0x4000eb10 | (storage, project_t, ?, mask, cb) | header; per mask bit: patterns (`patSave` x128), kits (`kitSave` x128), pool, settings | [V] |
| `DESERIALIZE` 0x4000e7f4 | (project_t, storage, cb) | checks magics and version 14; `patLoad` x128 (arg 3 = n), `kitLoad` x128, … | [V] |
| `patSave` 0x400091a0 | (patternStorage*, pattern_t*, 0) | PatternSettings (memcpy 0x21), 8 x `trkSave`, `lockSave` 0x400090f2, version 11 | [V] |
| `patLoad` 0x40009022 | (pattern_t*, patternStorage*, n) | version 11 check; PS 0x400089de; 8 x `trkLoad`; `lockLoad` 0x40008ee6; writes n to pattern_t+0x16119 | [V] |
| `trkSave` 0x40008db2 | (trackStorage*, track_t*, ?, mask lo, mask hi) | the steps in the 64-bit mask, then the track fields | [V] |
| `trkLoad` 0x40008c3c | (track_t*, trackStorage*) | all 64 steps verbatim, fields clamped | [V] |
| `kitSave` 0x400095f4 / `kitLoad` 0x400093d0 | (kitStorage*, kit, 0) / (kit, kitStorage*) | | [V] |

Callers [D] (pc-relative included):

- `patSave`: SERIALIZE 0x4000ec4e; 0x400114fc, 0x4001173e (SysEx / container
  paths); 0x400228f8, 0x400234ca (Pattern mirror updates); **0x400274fa**
  (FUNC+YES).
- `patLoad`: DESERIALIZE 0x4000e8ee; 0x4000f0a6, 0x4000f60a (container
  loads); **0x40026f2a** (FUNC+NO).
- SERIALIZE: 0x40017204 (full rebuild of the mirror), 0x40024ede (mirror
  update by mask), **0x400277b2** (slot save and working copy).
- DESERIALIZE: 0x40010cfc (block in RAM: boot, SysEx), 0x400accd0 (slot load).

### 2.1 patternStorage_v11_t vs pattern_t

| storage | size | RAM (pattern_t) | |
|---|---|---|---|
| +0x0000 | 4 | (none) | u32 version 11 |
| +0x0004 + 976·t | 976 | +0x0000 + 976·t | `track_t`, see 2.2 |
| +0x1e84 | 80 x 130 | +0x1e80 + 10319·t | **lock pool**: per column u8 param (0..78), u8 track (0..7), s16[64] values; unused = 0xff 0xff. RAM keeps per track 64 x 160 (79 s16 + a count word) and 79 column flags at +0x2800 |
| +0x4724 | 0x21 written, 0x1e read | +0x160f8 | PatternSettings (name[16], +0x10 …, +0x12 tempo, +0x14 length, …, +0x1d) |
| **+0x4745..+0x47ff** | **187** | (none) | **never written, never read** |
| (none) | | +0x16119 | s32 pattern number (set by `patLoad` from its arg 3) |

`lockSave` packs the RAM columns into the pool in parameter order and stops
at 79 columns (index 0..78); `0x4000922c`, the incremental lock update, also
takes a new column only while fewer than 79 are used. **Column 79's header is
always 0xff 0xff and its 128 value bytes are never written or read** [V:
disassembly of both, and the fill test]. Columns past the used count keep
whatever the buffer held (stale data; not usable: the next lock takes them).

### 2.2 trackStorage_v4_t vs track_t (976 bytes each) [V]

A bijection: every RAM byte has a storage byte and back.

| track_t (RAM) | trackStorage_v4_t | content |
|---|---|---|
| +0x000 u16[64] | +0x000 | step flags |
| +0x080, +0x0c0, +0x100, +0x140 s8[64] | same | velocity?, length?, micro timing, condition |
| **+0x180 s8[64]** | **+0x380** | **sound lock** (below) |
| +0x1c0 u8[64][8] | +0x180 | note + 7 more bytes per step |
| +0x3c0, +0x3c1, +0x3c2 | +0x3c2, +0x3c3, +0x3c4 | defaults |
| +0x3c3 u16 | +0x3c0 | default FLT.T / LFO.T bits |
| +0x3c5 u16 | +0x3cb | length |
| +0x3c7, +0x3c8 | +0x3cd, +0x3ce | scale, probability |
| +0x3c9 | +0x3ca | |
| +0x3ca .. +0x3ce | +0x3c5 .. +0x3c9 | |
| +0x3cf | +0x3cf | |

`trkLoad` copies every per-step array verbatim (no clamping) and clamps the
track fields (length 2..64 else 16, +0x3ca 0..8 else 4, +0x3cb 0..115 else
60, +0x3cc ±36, +0x3cd 0..1, +0x3ce −1..34, +0x3cf 0..1, scale 0..6 else 2,
probability 0..100) [D].

**`track_t + 0x180` is the sound lock** [V]: its setter `0x40035754(Track*,
step, 0..127)` stores the value only when `0x40025b76(track)` = 1, which is
**t <= 3, the synth tracks** (MIDI tracks get −1); the step reset for a new
trig (`0x400357ec`, write at `0x4003582c`) sets it to −1 [V: write watch on a
grid press]; the synth step fire reads it into the event (`0x400946fa`) [D];
the factory project has values 1..78 on trigs of synth tracks (A02 T4, A03
T1, A05 T4, A07 T3/T4, A14 T1-T3, …) [V: RAM dump]. So it is **not free**.
This closes the [O] row in dn1-144-sequencer.md.

## 3. Candidates

| candidate | bytes | stock writes | stock reads | carried by stock save/load | verdict |
|---|---|---|---|---|---|
| track_t +0x180 | 64 per track | sound lock setter, step reset | step fire, save/load | yes | **in use** [V] |
| track_t +0x1c0 bytes 1-7 per step | 7 per step | cleared on every new trig | | yes | per step, wiped by trig edits; **unusable** [D] |
| track_t +0x3c0..+0x3cf | | all mapped and clamped | | yes | **in use** [V] |
| unused p-lock slots in RAM | | | | | each slot is a parameter of a step; the 79 column flags decide; **in use** |
| pattern_t +0x16116..+0x16118 | 3 | `patSave` copies them | `patLoad` does not set them | no | too small |
| **patternStorage +0x4745..+0x47ff** (PS tail) | **187 per pattern** | never | never | **no (zeros)** | **best** [V] |
| **patternStorage +0x46a4..+0x4723** (lock column 79 values) | **128 per pattern** | never | never | no | good [V] |
| **kitStorage +0x90e..+0x9ff** (kit tail) | **242 per pattern** | never | never | no | good [V] |
| kitStorage +0x59e + 0xac·i, i = 0..3 | 4 x 78 | never | never | no | usable [V]; inside four 172-byte per-track entries at +0x548 (MIDI-track setups?) [O] |
| soundStorage holes (+0x111, +0x120..+0x129 per sound) | 11 per synth track | never | never | no | too small [D] |
| the project gap (+0x20..+0x1ff) | 480 per project | never | never | no | today's home; too small for 128 patterns |

"Stock writes / reads" is for the converters, by the fill test: storage
filled with 0xa5 then 0x5a and `patSave`/`kitSave` called on it; for the
loads, a copy of a live block with a read hook (`tools/storageprobe.py map`).
At run time, read/write watches on the four areas of patterns and kits 0-1 in
the mirror saw **no access** over a slot save, a slot load, 3 s of PLAY, a
pattern change A01 → A02 → A01, trig edits, FUNC+YES and FUNC+NO [V, twice:
scratch probe p13 and `storageprobe carry`].

**Per track**: only the kit holes come per track, and 78 bytes in what may
be MIDI-track entries. The PS tail (187) gives **46 bytes per synth track**
(4 x 46 = 184 + 3 spare), inside the 25-54 asked. With lock column 79 (128)
there are 315 bytes per pattern; with the kit tail 557.

### 3.1 Stock compatibility [V]

`storageprobe carry --markers`: a hook after SERIALIZE (slot save) fills
**every** candidate area of all 128 patterns and kits in the slot buffer with
markers (the PS tail, lock column 79, the kit tail, the four kit holes); the
project is saved to slot 2 and loaded back on stock 1.44. The buffer the
loader read held all 896 marker areas. Against a run without markers:

| | without | with markers |
|---|---|---|
| project_t (patterns + kits) after the load | sha256 b2562b04… | **identical** |
| 3 s PLAY audio (422400 samples, RMS 1591) | sha256 1836024e… | **identical** |

So a project carrying mod data there loads and plays on stock as if it had
none. Saved again by stock, the areas become zeros (the stock serializer's
buffer is zeroed: all areas read 0 at SERIALIZE's entry [V, p10]).

## 4. Save and load paths

| operation | what runs (stock 1.44) | carries the PS tail if a mod hooks `patSave` / `patLoad` | tag |
|---|---|---|---|
| SAVE PROJECT AS (slot) | SERIALIZE(mirror, mask 0x20) for the name; SERIALIZE(**fresh zeroed buffer** 0x41641a94, all); write; then SERIALIZE(0x4139a684, all) | yes (`patSave` x128 per SERIALIZE) | [V] |
| LOAD PROJECT (slot) | read the file into 0x41641a94; DESERIALIZE from it; SERIALIZE(0x4139a684, all); SERIALIZE(mirror, 0x80, then all) | yes (`patLoad` x128, arg 3 = n) | [V] |
| boot (working copy) | DESERIALIZE via 0x40010cfa | yes (same `patLoad`) | [D] |
| FUNC+YES (`savePattern` 0x40027a00) | 0x40027466: `patSave`(temp block 0x41c2a0a0, pattern) and its write **into the project file at the pattern's block**; 0x400278f0: `kitSave`, the same for the kit | yes | [V] |
| FUNC+NO (`reloadPattern` 0x40027e4a) | 0x40026e60: read the pattern's block **from the file**, `patLoad`(pattern, block, **0**); 0x40027d3a: the kit | yes; note arg 3 is 0 here, take the index from the pattern_t pointer | [V] |

FUNC+YES / FUNC+NO round trip [V] (`storageprobe temp`): after a slot save, a hook
after FUNC+YES's `patSave` wrote a marker into the temp block's PS tail; the
block's tail in RAM was then zeroed; on FUNC+NO the block `patLoad` read
back (from the card file) held the marker. So the tail survives the write to
the file and the read back.
| pattern change | the active pointer moves; a `kitSave` into the mirror | nothing to carry (the data is per pattern index) | [V] |
| pattern copy / paste (PTN, FUNC+RECORD / FUNC+STOP) | **RAM only**: copy 0x4002882a memcpys pattern_t (0x1611d) and the kit (0x988) to a clipboard (0x400288b8, 0x400288dc); paste 0x40028012 saves an undo copy, memcpys back (0x40028138, 0x4002815a), then `trkSave`/`kitSave` into the mirror | **no**: hook copy and paste (and undo 0x400281e6, clear 0x40028698 [D]) | [V] memcpy sites, [D] entries |
| track copy/paste/clear | RAM, then `trkSave` | no (per track; the PS tail is per pattern) | [D] |

Mirror tails: stock never clears or copies them, and a slot load leaves them
stale (the previous project's) [V, p11]. So a mod should not treat the mirror
as the truth after a load; it should take the data from the buffer `patLoad`
reads.

## 5. How a mod would use it

1. Keep its per-pattern data in its own RAM: 128 x 184 bytes = 23 KB (or 128
   x 4 x the record it needs).
2. Hook `patSave` 0x400091a0 at its exit (or core's SERIALIZE exit for full
   saves plus the FUNC+YES site 0x400274fa): write pattern n's record into
   `storage + 0x4745` with a tag and a checksum; n = (pattern_t − project_t −
   0x1c) / 0x1611d. Pointers outside project_t (container paths) → write
   nothing (zeros).
3. Hook `patLoad` 0x40009022 at its exit: n as above (arg 3 is 0 for
   FUNC+NO); if the tag and checksum match, take the record, else defaults
   (a stock-saved project has zeros there).
4. Hook pattern copy/paste/undo/clear to copy/reset the record, if the
   settings should follow a pasted pattern.

This is the gap mechanism of core-dn1 2.1 (`projdata.s`) at pattern
granularity; the stock side is the same (it ignores the bytes, and drops them
on its own saves).

## Reproduce

```bash
F=out/check-gcc13/work/baseline/dn1-d4f200d044      # a settled stock 1.44 fwcheck folder
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py map   $F   # converter coverage
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py carry $F --out /tmp/ctl
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py carry $F --markers --out /tmp/mk
cmp /tmp/ctl/project.bin /tmp/mk/project.bin && cmp /tmp/ctl/play.raw /tmp/mk/play.raw
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/storageprobe.py temp  $F   # FUNC+YES / FUNC+NO
```

Static reading: `m68k-unknown-linux-gnu-objdump -D -b binary -m m68k:cfv4e
--adjust-vma=0x40000400` on the folder's `sections/section_3_MAIN_OS.bin`
(extract to a gitignored place). A linear sweep was enough here; Ghidra was
not needed (the callers above that are pc-relative show their absolute
target in objdump's output).

UI paths used (1.44, first-boot project): SETTINGS is the key labelled
GLOBAL. SAVE: GLOBAL, YES (PROJECT), DOWN, YES (SAVE PROJECT AS), DOWN (slot
002; 001 is write protected), YES, YES. LOAD: GLOBAL, YES, UP (the menu
remembers SAVE PROJECT AS), YES, YES (the list opens on the current slot).
FUNC+YES/NO need a project saved to a slot first ("Prj must be re-saved!"
otherwise).

## Open

- **[O]** What the four 172-byte kit entries at +0x548 are (MIDI-track setup?
  their RAM side also leaves 78 bytes unwritten), and whether any later OS
  uses the holes; same for the PS tail and lock column 79 (a future OS can
  always change the format: version 11 / 14 is checked on load).
- **[O]** The container paths (SysEx pattern send/receive,
  `patternKitStorageContainer_t`, 0x400114fc / 0x4000f60a): do they move the
  whole 0x4800 block? Not exercised (digiemu has no SysEx input).
- **[O]** The working copy at boot was read only statically (0x40010cfa).
- **[O]** Not run on hardware.
