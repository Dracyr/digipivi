# Plan: upstreaming to elekloader

Status: **landed** (2026-10-15). Upstream merged seq-events 0.1 (#85) and folded the key-LED,
audio-block and export branches into core-dn1 3.3 (#87, from #83 and #84); `core_menu_show` was
not proposed (PV: not needed). digipivi builds on core-dn1 4.0 and seq-events 0.1 (elekloader
f0b008a): pvbase keeps only the SEQUENCER page, the transport and `ev_hold`. The rest of this
plan is how it got there. Drafted 2026-10-10, when upstream was elekloader `main` 3acac10 (core-dn1 3.2, a pre-release);
our fork is github.com/Dracyr/elekloader. Replaces the "Upstream" section of
docs/plans/split.md. The firmware routines' exports are in docs/plans/fwlib.md.

## Why

Five mods of ours share 15 step-fire sites, a key-LED site and an audio-block site through
pvbase. elekloader refuses two mods on one site, so today any other sequencer mod is locked out
by pvbase, and ours are locked out by any mod that patches the fire first. A home for these
sites upstream lets other people's mods compose with ours.

## Where each part goes

| part | where | why |
|---|---|---|
| firmware exports: `fw_memcpy` ..., `fw_crc32`, libgcc's shifts, `fw_textbox`, `fw_view_leds`, transport, pattern, project (fwlib.md) | core-dn1 | data and routines, no sites: what 3.0's exports are |
| `ev_key_leds` | core-dn1 | one UI site, for any mod that shows state on the keys, as `ev_draw` |
| `ev_render_params` (our `ev_audio_block`) | core-dn1 | one render site, the parameter words beside 3.1's `ev_render_voices` samples |
| `core_menu_show`: the Mod Menu from a key handler | core-dn1 | core's menu; 3.1's `core_menu_open` works only from an entry's open() |
| the step fire's events, the step clock, the pattern's per-track facts, re-arm | `seq-events`, a shared mod in elekloader's `mods/` | 15 sites and ~2.5 KB that only sequencer mods need; machine-pages is the precedent |
| the SEQUENCER page frame (`pv_sections`, the popup, `seqpage_*`), `pv_register`, `pv_func_held` | ours, pvbase | our UI framework and our mods' own protocol |
| a voice's audibility (perform.md: started and released masks, envelope phase and level) | ours, pvperform | one user; 3.1's `fw_gate_on` covers the started mask |

pvbase then keeps the page frame and requires `seq-events`.

**Size [V]**: seq-events (elekloader branch `seq-events`, ebc1d84) is 2476 bytes of code and
172 of RAM, pvbase 0.11's fire half about the same (gcc-nm: dispatch 1010, the sites' assembly
~660, the clock 68, the pattern reads 370). In core-dn1 that is +55% on 3.2's 4508 bytes of
`.run` for every Digitone build; in a mod, only for builds that want it.

## Order: two phases, not order ranges

Generators (what the step is) must run before effects (what is done to it). Order ranges in
the docs (machine-pages' 10-49 / 50-89) depend on every author picking the right number, and
nothing checks them. Two tables per stage do: the owner runs every `ev_gen_` handler, then every
`ev_fire_` handler, whatever their `order`. `order` sorts within a phase only.

Only the trig and the notes have a generator phase: pveuclid and pvturing need no more. A
generator table for velocity or locks (an accent generator, a parameter sequencer) can come
later as a new table, breaking nothing.

## The pattern's facts: read when called

What a handler or a mod's UI reads of the pattern (length, NOTE, the keyboard's key, the stored
trigs). The options, against TigerStyle (docs/tiger-style.md):

| | one source of truth | fresh at the fire | build on change |
|---|---|---|---|
| a copy the owner takes each UI tick (pvbase 0.11) | a mirror | up to a tick late: a pattern change or a ROOT edit, then a step | a copy every tick |
| a context struct per fire | yes | yes | the UI still needs a copy |
| a call per fact, or one call filling the caller's struct | yes | yes | n/a: a few loads |
| raw `fw_pattern` and offset macros (as `fw_kit`) | yes | yes | n/a, but every mod repeats the checks (no pattern at boot, the length) |
| change events (`ev_pattern_change`) | a mirror per mod | no, unless the firmware's setters are hooked | yes |

Chosen: one call filling the caller's struct, `size` bounding what it writes (old and new mods
mix both ways), over raw data that core exports: cheap facts are read when needed, never
mirrored. Derived state (pveuclid's rhythm from the stored trigs, pvturing's quantizer from the
key) is the engines' to build on change, from what they saw last tick; `sq_stored` loops over
the steps, so it is for the UI task.

## The API

Upstream's conventions (docs/ADAPTING.md, core3.h): `ev_` names in lower snake case, a
collection the owner declares and handlers `subscribe` to, `int32_t` and `track`, "interrupt
level: keep it short". Handlers change in place, as `ev_voice_on` changes the pitch word and
`ev_render_voices` the samples.

### core-dn1 (core3.h)

```c
/* ev_key_leds: the key-LED frame, UI task, before the stock views set theirs: the first setter wins */
typedef void (*ev_key_leds_fn)(void *mgr);

/* ev_render_params: each block, the sound parameter words (8.8) before the controllers and LFOs:
 * voice v's slot k at words[79 * v + k], the global FX at record 8. Refilled every block, so a change
 * lasts one block; the kit is untouched. fw_voice_track[v]: the voice's track. Interrupt level. */
typedef void (*ev_render_params_fn)(int16_t *words);

/* the Mod Menu, opened from a key handler; track 0-3 */
extern void core_menu_show(void *brain, void *event, int32_t track);
```

The exports: fwlib.md's table, as `fw_` names in fw.s and core3.h.

### seq-events (seq.h)

```c
/* The Digitone mk1's step fire as events. Interrupt level (the sequencer's): keep it short, no
 * firmware calls. Tracks: the SQ_AUDIO audio tracks first, then MIDI, SQ_TRACKS in all (Digitone: 4 + 4;
 * Digitakt mk1: 8 + 8). Two phases: every ev_gen_ handler of a stage runs before
 * every ev_fire_ handler. Each handler changes in place what the one before left; the owner checks
 * after each. first: 1 at the trig test, 0 at the fire's second read; both reads of a step must get
 * the same answer. */

#define SQ_TRIG  1u                      /* *trig bit 0: a note trig */
#define SQ_LOCK  2u                      /* bit 1: a lock trig; the owner keeps only these two */

/* the step the fire reads: -> step; one outside 0..len-1 is ignored */
typedef int32_t (*ev_fire_step_fn)(int32_t track, int32_t step, int32_t len);

/* does it fire: *trig starts as the stored step's bits */
typedef void (*ev_gen_trig_fn)(int32_t track, int32_t step, int32_t first, uint32_t *trig);
typedef void (*ev_fire_trig_fn)(int32_t track, int32_t step, int32_t first, uint32_t *trig);

/* the trig condition or probability: *pass 1 or 0, -1 the probability decides */
typedef void (*ev_fire_cond_fn)(int32_t track, int32_t step, int32_t *pass);

/* what it plays: notes[0] the note (-1 none), [1..7] intervals added to it (a chord). The owner's
 * buffer: the stored notes, or the track's NOTE for a generated trig (it fires with no stored note
 * trig; the owner computes that). */
typedef void (*ev_gen_notes_fn)(int32_t track, int32_t step, int32_t generated, int8_t notes[SQ_NOTES]);
typedef void (*ev_fire_notes_fn)(int32_t track, int32_t step, int8_t notes[SQ_NOTES]);  /* DN 8, DT 4 */

/* the velocity, 0-127 */
typedef void (*ev_fire_vel_fn)(int32_t track, int32_t step, int32_t *vel);

/* locks added to the step (audio tracks): -> entries written to out, at most room. The owner drops a
 * slot outside 0..SQ_SLOTS-1 (DN 79); of a slot written twice, the later wins. */
struct sq_lock { uint16_t slot; int16_t value; };   /* the sound slot, 8.8 */
typedef int32_t (*ev_fire_locks_fn)(int32_t track, int32_t step, struct sq_lock *out, int32_t room);

/* the clock, at interrupt level */
/* the parity is written before the step, each as a whole word (one writer: the fire) */
struct sq_clock { volatile uint32_t parity; volatile uint32_t last; };   /* last: SQ_CLOCK_NONE before
                                                                          * a step; parity flips on a wrap */
extern struct sq_clock sq_clock[8];

/* the active pattern's track 0..SQ_TRACKS-1, read when called: UI task or interrupt level, a few loads.
 * Fills at most size bytes (a mod built against a shorter struct gets its fields).
 * -> 0, or -1: no pattern yet (out untouched) */
struct sq_track {
    int32_t len;            /* 1-64, as it plays now */
    int32_t master;         /* the steps after which the pattern restarts; 0 never (per-track INF) */
    uint8_t note, root;     /* NOTE; the keyboard's ROOT, a MIDI note */
    int8_t scale, _pad;     /* the keyboard's SCALE: -1 chromatic, 0-34 */
};
int32_t sq_track_info(int32_t track, struct sq_track *out, uint32_t size);
/* the stored note trigs, bit s = step s; 0 with no pattern. UI task: a loop over the steps */
uint64_t sq_stored(int32_t track);
/* UI task: these tracks' next steps changed; while stopped, the sequencer prepares the first step
 * again */
void sq_rearm(uint32_t tracks);
```

Where each stage's handlers run, per fire (1.44 sites as pvbase's):

| stage | phases | sites |
|---|---|---|
| step | fire | 0x40094532 synth, 0x400948d4 MIDI |
| trig | gen, fire | 0x40094580, 0x400945f2 synth; 0x40094926, 0x4009499c MIDI |
| cond | fire | 0x400945d4, 0x400945de synth; 0x4009497a, 0x40094984 MIDI |
| notes | gen, fire | 0x4009461e synth, 0x400949c4 MIDI |
| vel | fire | 0x4009480a synth, 0x40094bc2 MIDI |
| locks | fire (synth) | 0x400947ce |

pvbase runs the generators on the synth tracks only; seq-events on every track (a generated MIDI
trig fires as a stored one, and both firmwares' re-arm takes any track: digiemu, 1.44 and DT 1.54).
Locks stay synth-only: a MIDI lock is a CC, not a sound slot.

### From pvbase's API

pvbase has the shapes and event names (step 2); the `sq_` names and `seq-events` wait for the
split from pvbase.

| pvbase 0.11 | seq-events |
|---|---|
| `ev_step_gate`: -1 / 0 / 1, the first answer decides | `ev_gen_trig`, in place: generators combine |
| `ev_step_note`: a pointer, the first non-0 wins | `ev_gen_notes`, in place, in the owner's buffer |
| `ev_fire_word` | `ev_fire_trig` |
| `ev_fire_cond`, `_vel`: return the value | in place |
| `ev_fire_notes`: return a pointer, the first gets one into the pattern | in place, in the owner's buffer |
| `trk` (the firmware's track_t) passed | gone: `sq_track_info` has what handlers read (pvpunch: the root) |
| a lock's slot unchecked | slots outside 0-78 dropped |
| `pv_lens`, `pv_master`, `pv_note`, `pv_kscale`, `pv_kroot`, `pv_stored`, `pv_ready`: a copy each UI tick | `sq_track_info`, `sq_stored`: read when called |
| `pv_clocks`, `pv_rearm` | `sq_` names |
| `ev_audio_block(words, voice_track)` | core's `ev_render_params(words)`; `fw_voice_track` |
| events added by `contribute` with relocs | `subscribe` |

## Consequences

**Memory safety.** No MMU: the owner's checks are the only protection.
- The owner's buffers remove the one answer it cannot check: a returned pointer (to a dead
  frame, to anything). A handler can still write past `notes[SQ_NOTES]`.
- The owner copies stored notes before any handler sees them: a pointer into the pattern
  would let an effect change the saved pattern.
- Checks after each handler (the trig masked, the step, the velocity clamped), so a handler
  never sees an earlier one's out-of-range value: a few instructions a handler.
- No firmware structure reaches a handler, so none depends on its layout.

**Interoperability.**
- Two generators combine (each sees what the one before left) instead of the second being
  ignored; one that overwrites wins by `order`. The docs say: combine, do not overwrite.
- If core-dn1 ever takes the fire over, `seq-events` stops declaring the tables and every mod
  links unchanged. pvbase taking these names and shapes now makes our mods ready for either.
- No firmware pointer in a signature, so the API can go to the Digitakt mk1
  (docs/findings/dt1-154-sequencer.md) unchanged.
- Once released, the signatures are frozen: a change is a new table.

**Code size and cost [V]** (`tools/costprobe.py`, pvbase with pvpunch's effects latched): the
notes now go through the owner's buffer, copied in and compared out, and each outcome is checked
after every handler: `pv_notes` 1016 -> 1754 executed bytes a fired note trig, `pv_cond` 152 ->
186, `pv_prob` 128 -> 182; the rest within their ceilings. Once per fired step, at most.

## Steps

1. pvbase: drop locks outside slot 0-78 (a fix either way).
2. pvbase: the API above under its final names, pvbase still owning the sites; the four mods
   ported; `subscribe` for events. No change in behaviour: goldens unchanged, `make emu-full`.
3. The 1.43 addresses of every site (split.md has the gate and note sites: 0x40094560,
   0x400945d2, 0x400945fe), checked as core-dn1's ports are (the same code, moved).
4. Upstream, each a pull request from the fork, each with both OS versions and test_sdk:
   1. core-dn1: the exports (fwlib.md).
   2. core-dn1: `ev_key_leds`, `ev_render_params`, `core_menu_show`.
   3. An issue first: the step fire in a shared mod or in core (this plan argues a mod).
   4. `seq-events`: the sites, the tables, the track calls; an example mod (a Euclidean gate in a
      page of C, as `examples/sine-machine`).
5. When each lands: pvbase moves to it (as core30.md did) and drops what it owned.

## Open

- [O] The Digitakt mk1 (1.53, 1.54): the same `seq.h` names in `digitakt-mk1/`, its sizes as
  constants; the fire sites are being found (docs/findings/dt1-fire.md), a follow-up pull request.

- [O] The generator phase for velocity and locks now, or when a mod needs it.
- [O] `sq_rearm` in `seq-events`: it writes the sequencer while stopped (0x40094be2), a site of
  its own.
- [O] The name: `seq-events`, `sq_`.
- [O] `ev_pattern_change(tracks)`, UI task: the owner compares once a tick and tells the
  mods, which compare themselves today. Not until a third mod needs it; a new table then.
- [O] The 1.43 addresses (step 3).
- [O] The firmware's sprite vectors as `fw_` exports (core3.h), for mods' pages: the dial and
  meter pvperform uses (`DIALS_AT`, `METERS_AT` today), and the switches, faders and LFO waves
  docs/findings/sprites.md lists; 1.43 is RAM -0x1000. With the `fw-exports` branch.

## Evidence

pvbase 0.11 owns all 15 fire sites; pveuclid, pvturing and pvpunch use the events and patch nothing
of the fire. With none installed the fires play as stock (the base set's goldens unchanged);
`tools/abicheck.py` checks each site keeps the registers, SR and stack its caller relies on;
`tools/punchcheck.py`, livecheck and srcheck check the fires against models
(docs/findings/punch.md, split.md). The 0.11 mods lint and link against core-dn1 3.2
(elekloader 3acac10, 1.44, 2026-10-10): not booted.
