# pvperform: macros and scenes on pvbase's audio-block event (pv 0.11, DN OS 1.44)

Status: **works in digiemu on 1.44**, in the release image (pvbase + pveuclid + pvturing +
pvpunch + pvperform) and with pvbase alone underneath. Not on hardware. From the scenes spike
(shelves-spikes `ccr-8a9d42e6-q5zc37`, `spikes/digi-euclid`, mod `scenes` 0.3; its findings:
`docs/findings/scenes.md` and `macros-options.md` there). Tags: **[V]** two independent
checks, **[D]** read once, **[O]** open.

## Scenes as macro values (2026-10-13)

PV: recording a scene by leaving for the stock pages felt strange (arm on our page, tweak on
theirs, store back on ours, the sound jumping back), and held trig keys should edit the macros
on screen. So a scene is now a set of macro values, not of parameter locks:

- **The model**: 16 scenes, each a value 0..127 for any of the 8 macros. The base is the
  knobs as set; the fader morphs each macro from its knob to the value of the scene on B (a
  macro B does not set stays at its knob), and the macros drive their destinations as before.
  A is only a fade's: a DROP with a fade puts the scene it leaves on A and fades from it to the
  new one; at the fade's end, or when a hand takes the fader, A is cleared (fader 0 is the base
  again). Linear only: no per-lock modes.
- **Keys**: hold trig n (yellow): the macro grid shows scene n ("--" where it sets nothing);
  A-H turned set its value (starting from the knob's), pushed clear it; let go, nothing more.
  Trig n alone: B (JUMP, the fader where it is) or armed (DROP). Trig n + NO clears it.
  FUNC + trig (A), trig + YES (RECORD) and trig + LEVEL push (the lock list) are gone.
- **Gone with RECORD**: the sound snapshots (790 bytes of RAM), writing the kit back through
  the stock setter, the REC badge, the lock pool and its room accounting, the scene view.
  pvperform's RAM: 59548 -> 55552 bytes in the release link.
- **What it costs a performer**: a scene moves only what a macro is routed to (32
  destinations at most); the knobs (the base) are live, not saved (the kit saves the sound).
- **Cost** (tests/cost-perform.ceil, executed bytes): the audio block's worst 13954 -> 9122
  (one fade instead of sets and fades per entry); a key 21206 -> 8216; a turn that edits a
  scene compiles (8908; a plain turn ~120).
- **Project data**: version 2, bit-packed, 208 bytes ("Project data" below); a version 1 block
  (scenes of locks) loads as a new project's. Nothing was released with version 1.

The sections below are the history up to this change; where they speak of locks, RECORD or
A as a side, that is the old model.

## Why pvbase grew again

The spike patched two sites: 0x4009dba0 (the audio ISR's `jsr` to its controller stage) and
0x40018332 (the key-LED frame). The LED frame is pvbase's (two mods cannot patch one site), so
pvperform sets its LEDs through `ev_key_leds`, as pvpunch does.

**The audio block is pvbase's too, as a new event, `ev_audio_block`** (src/pv.h). Choices:

- *pvperform's own site*: the same cost, but the first other mod that wants to move a sound
  parameter per block (an LFO, pvpunch's dub throw and FM shock as continuous throws,
  macros-options.md option B) could not install beside it.
- *pvbase's event* (taken): pvbase already owns every shared firmware hook of the family; the
  handlers chain (each sees what the one before left), and pvperform patches nothing
  (`pvperform 0.11: 0 sites`). With no handler the site costs a `tst.l` and a `jmp` per block
  (pvbase.s `pv_site_block`): the base set and every stock-path golden unchanged (below).

The site, 0x4009dba0, `jsr 0x4009c078` (stock `4eb94009c078`): `blk + 80` at 4(sp), the
voices' parameter words just smoothed. pvbase calls the handlers on them, then tail-jumps to
the controller stage, so the stock controllers (mod wheel, breath, aftertouch) and the LFOs
still ride on top of a scene or a macro [V: spike; the words below]. A handler gets `words`
(voice v's slot s at `words[79 v + s]`, the global FX at record 8) and the voice -> track
table (0x80003f8c). The firmware rebuilds the words from its smoothing every block, so a
change lasts one block and never accumulates; the kit is never written [V: `--kit-back`].

## The mod (mods/pvperform, src/perform.c)

The engine is the spike's sc.c (`perform_*`), with:

- **No writable initialized data, "none" as 0**: a lock's scene, A and B, a destination's slot,
  DROP's armed scene and RECORD's scene are stored + 1 (the spike started them at 0xff / -1).
- **Compiled by record** (tracks 1-4, the FX): the interrupt walks only the entries of each
  voice's track (the spike walked every entry per voice).
- **A plan, once a change**: when the list, the fader's glide or a knob's glide moves, the
  interrupt works out what each entry plays (a value set, the pattern's kept, a fade from the
  pattern for a linear lock on one side, a macro's offset); per voice it then runs three tight
  loops, inline. A compile flips the list index and then counts a generation; the interrupt
  replans when either moved, so two compiles between blocks are seen (host test). The worst
  case's steady block: 13615 -> 6768 executed bytes (cost below); 6504 after the lean pass
  (below), which replans only what moved (a knob: the macros' adds; the fader: the scenes').
- **Settled glides cost a test**: once the fader and every knob have glided onto their
  targets, a block compares the targets with those it settled on (a word and 8 bytes) instead
  of gliding all 9 (lean pass).
- **Idle costs a test**: with nothing compiled the interrupt returns before the glides
  (pvperform installed and unused: 0.15% -> 0.03% of the CPU, make load).
- **An FX lock's default mode by its range** as a voice's (a small range switches at the
  middle; the spike forced FX locks linear).
- **Room**: what plays is what the project saves (below): a new lock or destination that would
  not fit the block is refused (`perform_room`; RECORD counts `perform_refused`).
- `perform_locked`, a mask of the scenes with locks, built by the compile: the trig keys' LEDs
  read it (the spike's way, the pool counted for each of 16 keys every frame, ran 24.6 KB of
  code a frame here).

The glue (`glue.c`): the spike's scn.c on pvbase (pv_track, pv_func_held, pv_playing,
pv_clocks), with fixes:

- **The RECORD badge never showed**: the stock title row is drawn after ev_draw (a white box
  drawn there by our ev_draw stayed hidden; one drawn lower showed). Now the badge covers the
  stock pages' track box ("SYN 1", left of the parameters, on every parameter page): "REC"
  and the scene, black on white, while RECORD is armed off the page (`rec_badge`; golden
  `performscene` rec-tweak: tests/golden/performscene/rec-tweak.png) [V: the PNG in both
  sets]. Its trig key still blinks yellow.
- **NO in the LIST put the destination back but not its depth** (the preview's 32 stayed on an
  empty destination). It restores all three.
- **FX destinations were dropped on load** (`b[o + 1] < SC_TRACKS`); the block format is new
  anyway (below).
- **DROP lands where a queued pattern change does** (PV), and its fade counts master steps:
  "DROP and the pattern switch" below. The first glue read `DN_MASTER_STEP` (0x4138f20c) for
  the master step and fired when `step & 15` was 0: that byte is the bar's eighth notes
  (0..7, 12 ticks each, so it holds a value for two steps), not a step, and which of its
  two steps the polling UI tick caught moved with the build's per-tick cost: the same story
  dropped 2 steps apart in the pv and perform sets [D: read from the old glue and the
  byte's trace, 2026-10-08]. Then it fired on the active track's 16 steps (pvbase's clock).
- **The encoders**: the LIST, a depth, DROP's fade and the scene view's lock and mode move one
  per detent (4 counts in digiemu; the device [O]), so every list entry is reachable (the spike
  moved the list a count at a time: 4 entries a detent). FUNC + turn in the LIST: 5 a detent.
  The knobs (0..127) and the fader stay a count a step, as the spike's (continuous controls).
- **Keys the page does not take**: as the SEQUENCER page, any key it neither takes nor keeps
  for the firmware closes it at the first press (a stock popup would draw under it). Kept with
  the page open: PLAY, STOP, RECORD, FUNC, T1-T4 (the track; in the LIST, the list's track),
  PTN and BANK (and a trig key while one is held: a pattern), the arrows, FUNC + YES / NO. NO
  with nothing to undo closes the page and its release is taken (seqpage's rule).
- The LIST: the 66 controller destinations (PARAMS flag 0x200: SYN 30, FILTER 10, AMP 10,
  LFO1 8, LFO2 8) [V: spike], then every parameter of the CHORUS, DELAY, REVERB and MASTER
  groups (the FX's record 8) [V: the golden `fx-list`].

### Project data 'PVPF'

**Since 2026-10-13: 208 bytes, a bit stream** (glue.c): version 2 (8 bits); B + 1 (5), the
fader >> 4 (8), the fade (7), mode and scope (1 each); the count of patterns (8); the 32
destinations, each its slot + 1 (7) and, routed, its track (3) and depth (8); the 16 scenes,
each the macros it sets (8) and their values (7 each); then per-pattern B and fader (scope
PATTERN: pattern 7, B + 1 5, fader 8 bits) while room is left. Everything but the per-pattern
recall fits at its most: 1638 bits, 205 bytes, so nothing is ever refused. With pvpunch's block
at 4 bytes the gap holds it: 104 + 56 + 12 + 216 = 388 of 472 [V: golden `performsave` with
all five mods, the scene's value, B and the fader back after a reload]. A fader turn rewrites
the header's bits only (`pd_header`); a change of B too.

Before (version 1):


core's gap holds 476 bytes after 'ELKP'; a block takes its size + 8 and must leave 4 for the
end tag (projdata.s `stamp`, which leaves a block that does not fit out **silently**). pveuclid
(96), pvturing (48) and pvpunch (96) took 264 with headers, so **200 bytes were left, and
pvperform takes them all** (order 50, after the others). pvpunch's block is now 4 bytes (one
mask per project: punch.md), so 84 bytes are free; pvperform's block is still 200. The spike's block was 296 bytes.

Layout (glue.c): a 12-byte header (version, A, B, fader, fade, mode | scope, counts), then the
locks at 4 bytes each (scene, mode and track packed), the destinations at 3, then per-pattern
assignments (scope PATTERN) at 4 while room is left. Locks and destinations share 188 bytes
(`PERFORM_ROOM`): 32 locks and 15 destinations, or 32 destinations and 23 locks. The
per-pattern A/B of all 128 patterns live in RAM; the save keeps those that fit (the spike kept
the first 8 at most). Verified: save to slot 002, load 001 (empty: no block), load 002, the
macro's destination, scene 3's lock and B back, with all five mods installed (golden
`performsave`) [V].

### Keys, pages and pvpunch's FX mode

| order | ev_key | when it takes keys |
|---|---|---|
| 35 | pvpunch | FX mode on |
| 38 | pvperform | the PERFORM page open |
| 40 | pvbase | the SEQUENCER page open |

**At most one of them is on.** Each is opened from the Mod Menu (FUNC+TRIG twice, menukey.md), and each
takes holds while on (no menu over it; PV: the PERFORM page swallows a track-key hold, as FX
mode does; golden `perform` hold-menu: the page stays). So none opens over another. Opening
PERFORM also closes the SEQUENCER page itself (`seqpage_close`), in case another way in ever
appears. The order above still puts FX mode first.

LEDs (`ev_key_leds`, the first setter wins): the SEQUENCER page's section keys, then pvpunch
(50), then pvperform (55). On its page pvperform lights the trig keys: B red, A green, DROP's
armed scene red blinking with the active track's steps, a scene with locks grey, the others
dark. Off the page only RECORD's key (yellow, blinking); in FX mode pvpunch's trig keys win.
Since 2026-10-13: B red, DROP's armed scene red blinking, the scene held yellow, a scene with
values grey; nothing off the page.

**The sound**: pvpunch acts on the step fires (notes, velocity, locks per step), pvperform on
the parameter words per block, after the smoothing of what those fires set. So pvpunch's dub
throw and FM shock locks are part of the value a macro adds to (clamped). Verified on track
1's delay send (slot 74, tests/perform-punch.keys, performcheck `--watch 0:74`) [V]:

| setup | a dub-throw voice, in -> out | the other voices |
|---|---|---|
| macro +40 | - | 13650 -> 23890 (+40 units) |
| macro + DUB | 32512 -> 32512 (clamped at 0x7f00) | 13650 -> 23890 |
| + scene on B with the macro at 32, fader full | 32512 -> 32512 | 13650 -> 16230 (+10 units) |

(Before 2026-10-13 a scene lock was absolute: at 0x2000 it replaced the dub's value, 32512 ->
18432.)

### The setup page: stock's MODULATION SETUP (OS 1.44)

A macro's SETUP is laid out as the stock MODULATION SETUP (breath controller): the
macro's level on the left (LEVEL turns it there), then destinations 1-4 at stock's
column centres (x 31, 59, 87, 115), each its track and group, its parameter, a dial and
its depth. The dial and the meter are stock's sprites, not drawn by us:

- [D] The page's draw is `0x400c79b0` (the one reference to "MODULATION SETUP"). Its dials
  are 96 sprites of 19x17 (a full turn, 3.75 degrees a frame) in a `std::vector` the
  firmware builds at boot at **0x419ef410** (1.43: 0x419ee410); a sprite is 28 bytes, so
  frame i is `*(char **)0x419ef410 + 28 i`. A value 0..0x7f00 picks frame
  `(72 v + 0x3f80) / 0x7f00 + 12`: 12 at -135 degrees, 48 up, 84 at +135 (the helper
  `0x400859da` does the same). [V] called on the emulated CPU, the frames compared with
  the data; drawn through `fw_blit` (centred) in golden `performmacro`. Its mask is all
  ones: the blit clears the 19x17 box.
- [D] The level meter: 16 sprites of 15x17 at **0x419eeab4** (a bipolar set of 15 at
  0x419ef17c), blitted top-left at (1, 7), the number under it at (8, 0).
- Both addresses are cflags (`DIALS_AT`, `METERS_AT`); core3.h does not export them. The
  firmware's other sprites: docs/findings/sprites.md.

### DROP and the pattern switch (OS 1.44)

PV: DROP lands where a queued pattern change would, the moment a performer already knows.
Found in digiemu (tools in the session's scratchpad, `ptnprobe`: the pattern pointer, the
current pattern and the sequencer's RAM at every step fire of track 1, the factory project,
a pattern change queued with PTN + trig 2 while playing, PatternSettings poked per run):

- **[V] The master count**, u16 at 0x4138f1c8 (`DN_MASTER_COUNT`): the master step to play
  next, written just before that step's fires (~16 ms; the u16 at 0x4138f1cc is the one
  played, a u32 at 0x4138f244 counts steps since PLAY). It wraps at the master length and
  restarts at 0 on a pattern switch; with INF it counts on (64, 65, ... past every track's
  length). Seen in every run below, and at the switch: the count goes 15 -> 16 -> 0 and the
  pattern pointer moves in the same interrupt, so a UI tick sees both or neither.
- **[V] PatternSettings** (+0x160f8): +0x14 the master length, which in per-track mode is 1
  for INF (the factory pattern: 1, its tracks 64/16/16/64 running free); +0x16 the master
  change (CHG), 1 for OFF; +0x19 the scale mode (1 per-track).
- **[D] Where a queued change lands** (one run each): normal mode, length 32: at 32 (CHG
  ignored); per-track INF, CHG 16: at 16; CHG 32: at 32; length 32, CHG 16: at 16; length 16,
  CHG 32: at 16 (the wrap); length 32, CHG OFF: at 32; INF and CHG OFF: never (93 steps
  watched). So: where the count wraps, and in per-track mode every CHG master steps. The
  firmware's own test (its write of the count) was not disassembled [O].
- `switch_step` (glue.c) is that rule on the count the tick reads; with INF and CHG OFF
  there is no switch point, so DROP falls back to every 16 master steps (PV). The fade
  counts master steps.
- **[V] Same step**: golden `performswitch` (DROP armed, A02 queued; before the switch B
  empty and ">7"; after it A02's step-0 fires and B7), and a trace of the same story: DROP's
  `perform_fires` written at 8436.7 ms with the count 0 and the pattern A02, 16 ms before
  A02's step 0 fires. A pattern change no longer disarms DROP: queued together, the switch
  recalls the new pattern's A/B (scope PATTERN), then DROP lands over it in the same tick.
- The switch can be far: the factory pattern's CHG 16 is a bar, but a 64-step pattern in
  normal mode switches (and drops) every 64 steps, per-track mode up to CHG 1024. PV may
  want a bar option [O].

## Lean pass (2026-10-08; docs/findings/quality.md's method)

Gates on the final build: make test; make release (RAM 55524, stack and ucbug clean); `make
emu` 41 of 41 and `EMU_SET=perform make emu` 10 of 10; every pv-set golden (20) and every
perform-set golden (6) replays the same with `DIGIEMU_EXACT=1`. Goldens changed: `perform`
hold-menu (the page stays), `performscene` rec-tweak (the badge), new `performswitch`; every
changed PNG looked at.

PV: pvperform took the release's RAM from 40332 to 56796 bytes and ~0.5% CPU typical, ~2%
worst. Measured per symbol (m68k nm on pvperform.o), shrunk what was sized past the hardware
or copied, then measured again. Behaviour kept: test_perform (55 checks, 2 new on the
settled glides; two mutations of the settle test fail 11 checks), performcheck on every block
it samples, every golden but the three below.

RAM (bytes; the release link 56796 -> 55524; pvperform .run + .bss 16349 -> 15077):

| symbol | before | after | why |
|---|---|---|---|
| `lists` (2 compiled lists) | 1304 | 792 | an entry's range was a copy of `perform_low/high`: the plan reads them (set once, before the first compile; a project load no longer rewrites them: `perform_clear`) |
| `sets` + `fades` | 384 | 256 (`scene_ops`) | a scene entry is a set or a fade, never both: one pool of 32, sets from the start, fades from the end |
| `slot_rec` | 632 | 158 (`slot_id1`) | PARAMS record ids (182 < 256) as bytes, not pointers |
| `list_rec` | 448 | 112 (`list_id`) | the same |
| `short_dup` | 79 | 12 | a bit a slot |
| `acc` | 40 | 10 | counts below a detent |
| code (.run) | 10529 | 10829 | the badge, `switch_step`, the settle test, the split plan |

Kept at their size: `rec_snap` 790 (RECORD's 5 records x 79 words), `pattern_ab` 384 (128
patterns, A, B, fader), `perform_low/high` 632, `perform_locks` 192 (the pool: the room
allows 47), `perform_pd_data` 200 (core's copy).

CPU, share of the core's cycles (make load and tools/loadprobe.py on the goldens; digiemu's
cycle model, a model, not the device) [D]:

| run, segment | before | after |
|---|---|---|
| performmacro macros (2 destinations, knobs at 0) | 0.16% | 0.09% |
| performmacro kept | 0.12% | 0.08% |
| performmacro macro-up (2 destinations, knob 64): typical | 0.50% | 0.49% |
| performscene scene-b (a lock on B, fader at a quarter): typical | 0.55% | 0.50% |
| performscene drop-armed / dropped | 0.39% / 0.31% | 0.31% / 0.19% |
| cost-perform playing (worst case, steady) | 1.98% | 1.91% |
| cost-perform knobs (worst case, peak) | 2.15% | 2.09% |
| cost-s1 (installed, unused) | 0.03% | 0.03% |

Executed bytes per audio block on cost-perform (tools/costprobe.py) [D]: steady 6768 -> 6504;
while knobs turn, mean 7386 -> 6984, max 12406 -> 11100 (the adds replanned alone); a full
replan (a compile) 13266 -> 14544, as each op now looks its range up. Ceilings lowered:
perform_key 27620 -> 25450, perform_tick 285 -> 245.

The idle-with-a-list block is the glides (9 a block, settled or not) and a walk of the voices:
now a test. A full replan costs more (each op looks its range up), but runs once a list
change; a knob turn replans the adds only, the fader the scenes only. A busy block still walks
the voices of the tracks with ops whether they sound or not: the rest of the active cost (now
skipped when silent: "Silent voices").

Loops, per audio block / tick / draw / key:
- audio block: the glides (above); the plan split by what moved.
- tick: DROP's switch test reads PatternSettings only when the master count moves and a scene
  is armed.
- key: `fire` packed the project block twice (assign packs; now the header only).
- draw, LEDs: unchanged (a draw only when dirty; 16 LED calls a frame, the mask read).

## Silent voices (2026-10-08)

A busy block walked every voice of a track with ops, sounding or not: most of the worst case's
cost. Now a voice nothing can hear keeps the firmware's words.

### The amp envelope (OS 1.44)

The audio ISR (0x4009d120) fills block k (header, smoothed words, pvbase's site), then works a
stage behind on block k-1 (0x4009e056 flips back to the other buffer): packs its words for the
second CPU, filters each voice with them (0x400984d6), runs each voice's amp envelope with its
header (0x40096a8c, per voice 0x40096926), then mixes. So:

- **[V] Each voice's amp envelope**, 12 bytes at 0x4138f2f0 + 12 v (`DN_AMP_ENV`): s32 phase
  at +0, s32 level at +8 (0 silent, 0x80000000 full: the stage multiplies the voice's 32
  samples, 0x80004110 + 128 v, by it with `msac`). Phases: 0 never started since boot (the
  table is cleared at 0x400968fa), 5 a ramp down before a retrigger (ENV RESET, slot 76), 2
  attack (to 0x80000000, then 1), 1 decay and sustain, 4 release (toward 0). Its rates come
  from the block's slots 66-69 and 76 (the AMP page: ATK, DEC, SUS, REL, RESET). Checks: the
  code (0x40096926: the level scales the samples, the phase machine above), and a trace of
  every block of the factory pattern, 32 steps and a 4 s tail (15065 blocks, all 8 voices,
  Sounds as stored and with SUS and REL at max): every note-on went 0 or 4 -> 5 -> 2 -> 1,
  every release 1 -> 4, and a released voice's output after the stage fell with its level.
- **[V] A release never reaches 0**: the exponential settles at -354 (0xfffffe9e) and stays
  in phase 4; the voice's output there peaks at 1-6 (of 2^31). So "silent" is a level, not a
  phase: above -0x10000 (-90 dB, `DN_AMP_SILENT`), with the phase 0 or 4.
- **[V] The started mask**: blk + 8 (`DN_BLOCK_STARTED`, blk80 - 72), bit v when a note
  starts voice v in this block, and blk + 12 the released ones (upstream's `fw_gate_off`,
  0x80001f74, is its copy). The ISR copies blk + 8 to 0x80001f70 (`DN_VOICE_STARTED_LAST`)
  after the site, so at the site it holds the previous block's: equal in all 15065 blocks.
- **[V] A note reaches the envelope two blocks late at the site**: started in block k, the
  phase is still 0 or 4 at the sites of k and k+1 (the envelope runs after the site, a block
  behind) and moves at the end of ISR k+1. So the rule needs both masks: dropping the
  previous one fails performcheck's audibility check (below) on 4 blocks of cost-perform.

Upstream elekloader (core-dn1 3.0's exports) has none of these; `fw_voice_len` (0x80003f14,
the note's length left) is 0 through the release, so it cannot tell a sounding voice.

### The rule

A voice of a track with ops sounds (glue.c `sounding`, once `perform_plan` says a record has
ops this block) when a note starts it in this block or the last, or its envelope is neither
idle nor released, or its level is at or below -0x10000.
Otherwise its words of block k are filtered and enveloped in ISR k+1 and rendered by the
second CPU for ISR k+2, both under an envelope at the floor (a note started in k+1 is mixed
from k+3 on, from words this rule writes). So skipping keeps every word a listener hears; the
FX record is always written; the glides and the plan go on in every busy block.

The firmware rebuilds the words from its smoothing every block (0x4009bf86 writes them from
its own state at 0x800046b0, never reading them back), so a skipped block leaves nothing stale:
a voice that sounds again gets the plan from its first block (test_perform `silent`). Not
bit-exact while silent [D]: a skipped voice's filter state and free-running LFO phase move
under the pattern's words instead of the scene's, as they would under any change made while
it is silent; the envelope scales what they make to below -90 dB.

### Checks

- test_perform (60 checks): a silent voice keeps its words while the sounding one and the FX
  move; all voices silent, the fader still glides; a voice that sounds again gets the plan in
  its first block; `perform_plan` names the records with ops.
- performcheck models the skip: per checked block it works the mask out from RAM itself and
  hands it to the host engine, so a skipped voice must keep the firmware's words. And each
  skipped voice must not be heard: its peak after the envelope, in the ISR's mix and the two
  that use the block's words, stays below 2^16 (-90 dB). Every block (`--every 1`) of
  cost-perform (15238 blocks, 60951 voices skipped), cost-perform-voices (15238, 37731) and
  performscene (25337, 153319; `--kit-back`) matches. Mutations: a rule that skips released
  voices whatever their level fails (heard at peaks to 7.8M); one without the previous
  block's mask fails (4 blocks).
- Gates on core 3.0: make test; make release (RAM 59580); `EMU_SET=perform make emu` 11 of
  11; `make emu` 42 of 43: `performsave` after-002 caught 2 more stopped re-arm fires
  (12, golden 10): how long the project load takes moves with the audio interrupt's cost, and
  the story counts the fires between its snaps. With `DIGIEMU_EXACT=1` every golden of both
  sets replays the same, performsave too. No other golden changed.

### Cost

Executed bytes of pv_block per audio block (tools/costprobe.py; before on mrstvykx, after on
core 3.0) [D], with the mean voices sounding per block (the rule, from the trace):

| tests/cost-perform.keys (the factory pattern) | sounding | mean | max |
|---|---|---|---|
| setup (stopped) | 1.6 | 6885 -> 2475 | 14544 -> 8810 |
| playing | 3.5 | 6616 -> 3690 | 6712 -> 4790 |
| page | 4.8 | 6535 -> 4684 | |
| knobs (a replan of the adds) | 5.4 | 7184 -> 5792 | 11100 -> 9988 |
| fader | 5.1 | 6923 -> 5348 | |
| jump (a compile) | 5.0 | 5840 -> 4385 | 13608 -> 12072 |
| end (steady) | 4.3 | 6504 -> 4361 | |

| tests/cost-perform-voices.keys (every note held: SUS, REL at max) | sounding | mean | max |
|---|---|---|---|
| playing | 4.4 | 6616 -> 4321 | |
| knobs | 7.8 | 7184 -> 7500 | |
| fader | 8.0 | 6923 -> 7407 | |
| jump | 8.0 | 5840 -> 6298 | 13608 -> 14190 |
| end (steady, 8 sounding) | 8.0 | 6504 -> 6994 | |

With all 8 voices sounding the test costs what it adds: ~490 bytes a block (+7.5%), the
envelope reads of the voices whose track has ops. The worst over both runs: 14544 -> 14190
(ceilings pv_block 15920 -> 15400, perform_block 15880 -> 15360). The glue works the mask out
only after the plan says some record has ops, and only for voices of those tracks: a list with
nothing to write (a macro at 0) costs what it did.

pvperform's share of the core's cycles (make load, tools/loadprobe.py) [D]:

| run, segment | before | after |
|---|---|---|
| cost-perform playing | 1.91% | 1.01% |
| cost-perform knobs (peak) | 2.18% | 1.72% |
| cost-perform end (steady) | 1.88% | 1.22% |
| cost-perform-voices playing | 1.91% | 1.20% |
| cost-perform-voices knobs (peak, 8 sounding) | 2.18% | 2.23% |
| cost-perform-voices end (steady, 8 sounding) | 1.88% | 1.99% |
| performscene scene-b (a lock on B) | 0.51% | 0.29% |
| performscene dropped | 0.24% | 0.27% |
| performmacro macro-up (2 destinations, knob 64) | 0.50% | 0.36% |
| idle segments (a list, nothing to write; cost-s1) | 0.03-0.05% | 0.04-0.06% |

Typical setups halve; every voice sounding costs ~0.1% more than before (the worst case, 2.23%
at its peak). The idle rows moved by 0.01% with the base (core 3.0 relinks every mod).

`make load` now measures the worst case on tests/cost-perform-voices.keys (out/load-perform.json,
the resource report's) and the pattern's on tests/cost-perform.keys
(out/load-perform-pattern.json); `costvoices` (make emu) holds it to tests/cost-perform.ceil.

## Where else a scene could write (survey, 2026-10-08)

PV asked whether pvperform could set its values upstream of the block's words, once a change
instead of every block. What the firmware has, from the code ([D] unless tagged), with the
cost and how each would play against the rest:

- **(a) The voices' targets**, 0x800034c4 (upstream's `fw_voice_params`; slot s of voice v at
  +18 + 158 v + 2 s; the FX at +1282): what the smoother (0x4009bf86) glides the words to,
  per voice. A note start fills them from the track's Sound only when the voice last played
  another Sound (0x4009c286; 0x80003f5c[v] is the Sound it holds), else puts back the slots
  the last note p-locked (0x4009be06, target and smoother at once), then writes the note's p-locks into the targets *and*
  the smoother's state (0x4009bee8: a p-lock lands at once, no glide). A knob turn or CC
  (`DN_ENGINE_SET`, 0x4009c992) writes the target of every voice of the track. So the
  targets are a working copy: not the kit, not saved, not on the stock pages, not undone by a
  kit reload (but overwritten by one, by a knob, and slot by slot by p-locks). Rate: on a
  change (fader, knob, list) for the voices of the track, plus once per note start for the
  started voice; idle: the started-mask test. Cost: a voice's ops once per note start or
  change, instead of every sounding voice's every block (~1500 a second). Semantics: the smoother glides every change (no zipper, but a
  scene jump or DROP becomes a glide of the smoother's time), the LFOs and controllers still
  ride on top (they act on the words), a p-lock still lands first at each note start and a
  knob turn wins until the next change unless pvbase hooks `DN_ENGINE_SET` (and the FX path,
  0x800034c4 + 1282) to re-apply. A macro adds to "the pattern's value": with the target
  overwritten, the engine must keep each voice's base itself (the Sound's value or the note's
  p-lock), captured at note start and at the knob hook. Two writers of one word (the UI's
  knob path, the interrupt) need that hook to stay correct. [O] the best next step if the
  remaining cost matters; not small: a new pvbase site, a per-voice base, the FX path.
- **(b) A per-track stage**: none between the kit and the voices. The kit's Sound
  (0x80003f54 -> + 24 + 326 t; the project's own Sound object, which performcheck's
  `--kit-back` reads) is loaded into a voice at its note start as above; per block nothing is
  computed per track but the controllers' live values (`DN_LIVE_MW` etc., per track). Writing
  the Sound is RECORD's job: saved with the project, shown on the stock pages, undone by a
  kit reload, and heard only at a voice's next load or through `DN_ENGINE_SET`. Rejected for
  scenes and macros.
- **(c) The p-lock path** (pvbase's `ev_fire_locks` filter): per fire, ~free. A value lands
  at the note's start (target and smoother at once) and holds for the note: a fader or knob
  moved mid-note is not heard until the next trig, a pad or a long release never follows,
  and a voice already sounding keeps its old value. Wins over the trig's own p-lock only by
  replacing it in the list (the firmware's lock pool, `fw_lock_alloc`, bounds it); a knob turn
  overrides it mid-note; LFOs and controllers on top. Fits DROP and JUMP on a busy pattern,
  not the fader or the macros. Not saved.
- **(d) MIDI CC and the knob path** (UI task): writes the Sound (as (b): saved, on the page,
  the kit marked edited) and then `DN_ENGINE_SET` (as (a)). Per change, ≤ a tick's rate; the
  smoother glides it; the next note's p-locks win on their slots. This is a performer turning
  the knob: right for RECORD, wrong for a scene that must leave the kit alone.

Recommendation: keep the block words (the only place that composes a scene with every note's
own p-locks, the knob, and the controllers, each block, with no new site), now skipping silent
voices. (a) would make steady blocks nearly free, at the price of a pvbase hook on the knob
path, a per-voice base for the macros, and the smoother's glide on every scene move; worth it
only if the device's ISR headroom (Open) proves tight.

## What each gate showed

### make test

`tools/test_perform.py` (the spike's test_scenes.py on perform.c, in `make test`): 53 checks:
interpolation and modes, A/B and one-sided locks, ranges and the discrete default (FX too),
the glide, the pool and the room, macros (clamp, glide, depth 0), the FX record, two compiles
between blocks; a ColdFire cross-compile: no calls out, no `.data` [V].

### make release

- `-Wextra -Werror`, ucbug, opsweep: clean.
- Sizes (-Os): pvperform .run 10529, .bss 5820 bytes (10829 and 4248 after the lean pass), no sites; pvbase .run 5536 (17 sites,
  was 16). RAM of the release: 40332 -> 56796 of 131072. The glue is most of it (the page's
  four views, the list built from PARAMS, RECORD's snapshot of 5 x 79 words).
- Stack (tools/stackcheck.py): pvbase:pv_block 132 of 256 (the audio interrupt, + the stub's
  8; abicheck measured 140 at the site); pvperform's UI entries 40-404 of 1024 (menu_open 404:
  it closes the SEQUENCER page, whose sections' close runs).

### make emu (every set)

Every set green: `pv` 40 checks and `perform` 9 (new: pvbase + pvperform; `plain` the stock
recording, copied from golden-base) on the final build; `base` 2, `rhythm` 14, `pitch` 3,
`punch` 7 on its pvbase (pvperform is not in them).

- **Goldens**: new `perform` (the menu, the page, JUMP/DROP, scope, fade, T2 stock, leaving by
  a page key, by NO, by a hold), `performmacro` (setup, LIST, preview, T2, NO restores, YES
  keeps, depth, an FX destination, a knob up), `performscene` (RECORD armed, the stock FLTR
  tweak with its key yellow, stored, JUMP to B, the fader, FUNC + trig to A, the lock view and
  its mode; then playing: DROP armed and blinking, dropped on the bar, a scene cleared, NO
  twice), `performsave` (above). In the pv and perform sets; they differ only in the menu's
  screen and the stopped re-arm fires pveuclid and pvturing add. Every PNG looked at. The
  stories turn knobs while stopped: a turn is delivered a detent at a time, waiting out the
  firmware's knob guard, so its length in steps moves with the build's timing (a fader turn
  while playing moved the fires between snaps from one build to the next).
- **Existing goldens**: unchanged but the Mod Menu's screens, which list PERFORM fourth:
  `page` mod-menu and mod-menu-2, `punch` menu (the JSON diff is those three hashes). And
  `nav`: its ptn-closes and no-closes snaps caught the stock title scrolling in, 1 s after a
  page change, and the frame they caught moved with the per-tick cost of our code (it
  differed in some builds, matched in others). They now wait 3 s, as page.keys' `end`; the
  new golden is what the release *before* pvperform plays too (rebuilt and run: the same 14
  snaps), so pvperform changes nothing there [V]. A build without pvperform's menu entry
  matched page and nav exactly [V].
- **Model checks** (`tools/performcheck.py`, new): every 15th audio block, the words as
  pvperform left them vs the host engine on the same words and settings, and the settings the
  list was compiled from (taken when the compile flips the list) vs RAM at every snap (a change
  not compiled fails): pv set `perform-macro` 2005 blocks, `perform-scene` 2847 (`--kit-back`:
  the kit at the end as at the start), `perform-stress` 1525 (tests/cost-perform.keys),
  `perform-punch` 817; perform set 1965, 2847, 1518. Every block matches [V].
- **Cost** (tests/cost-perform.ceil, new; executed bytes of our code per call, max):
  pv_block 13266 (6768 steady at the worst case; 13230 when a plan is redone), perform_key
  23016 (a jump: compile and pack), perform_draw 3078, perform_leds 1714, pv_leds 1850,
  perform_tick 214 (238 in the perform set), perform_enc 208. tools/costprobe.py now leaves
  interrupts out of a UI call: an audio block that interrupted perform_draw counted in it
  (30072 bytes for a 3040-byte draw); code run at another interrupt mask than the entry's is
  not its callee. The other ceiling files pass unchanged.
- **ABI** (tools/abicheck.py, pv set, tests/cost-perform.keys added): 18 sites, 138821 calls;
  `pv_site_block` 124086 calls, only C scratch registers changed, deepest stack 140 bytes [V].
- `DIGIEMU_EXACT=1`: every golden of the pv set (19) and the perform set (5) replays the same.
- `dagger call emu --src=. --sets=perform` (CI's Dagger steps, Linux): 9 passed, the goldens
  and the model checks as on the Mac (run with `ref` and `firmware` moved aside: punch.md) [V].
- keyscript.py gained `call FN ARGS` (any function of the build, in the UI task, as `set`)
  and `mem SYM OFF N V` (a variable): the stress and punch scripts preset the engine with the
  engine's own setters.

### make load

Share of the core's cycles on digiemu's cycle model **[D]** (a model, not the device), before the lean pass (after it: "Lean pass" above). `make
load` now also runs tests/cost-perform.keys (out/load-perform.json; tools/resources.py takes
pvperform's figures from it).

| run | pvperform | pvbase | firmware busy |
|---|---|---|---|
| cost-s1 (pvperform installed, unused) | 0.03% (0.15% before the idle test) | 0.06% | 62.9% |
| one scene lock, B at a quarter (performscene) | 0.55% | 0.05% | 59.4% |
| two macro destinations, knob at 64 (performmacro) | 0.50% | 0.05% | 59.2% |
| worst case, playing (cost-perform) | 1.98% (2.39% before the plan) | 0.05% | 62.4% |
| worst case, peak (knobs turning) | 2.15% | 0.05% | 66.7% |

The fixed part dominates a small setup: a busy block walks 8 voices whether they sound or
not, ~1500 times a second. The other mods run per step or per tick (pveuclid 0.06%, pvturing
0.28% at their peaks).

## Open


- [O] Hardware: the feel of the knobs and the fader (a count a step), the encoders' counts per
  detent, the screen on the OLED, the CPU share on a unit.
- [O] The audio ISR's headroom: the share above is digiemu's cycle model; how close the ISR
  runs to its 667 µs block on the device is unmeasured. The worst case is now every voice
  sounding (tests/cost-perform-voices.keys); silent voices are skipped ("Silent voices").
- [O] Writing the voices' targets once a change instead of the words every block (survey (a)):
  steady blocks near free, at the price of a hook on the knob path and a per-voice base.
- [O] No fade curve per macro (min/max, invert: macros-options.md's Drop model).
- [O] PATTERN scope: per-pattern B and fader beyond the room are kept in RAM but not saved
  (about 60 patterns fit with 2 scenes and 4 destinations set; none in the worst case).
- [O] The macro grid shows the knobs, not what plays while the fader is up (a scene's values
  show while its trig key is held).
- [O] Digitakt: not built.
