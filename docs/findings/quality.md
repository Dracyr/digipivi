# Quality gates: what they found (pv 0.10)

Plan: docs/plans/quality.md. Build dn1-ea1ad3779d (2026-10-06, pvbase with the section lookup
fix), Digitone mk1 OS 1.44.

- **[V] The interrupt's stack.** `pv_site_gate` and `pv_site_word` reach 192 bytes below
  the firmware's SP at worst by the static bound (tools/stackcheck.py: `pv_gate` 152 + the
  stub's 40), 188 and 192 measured over 302 calls (tools/abicheck.py); `pv_site_notes` 104
  bound, 104 measured. The smallest task stack is 0x800.
- **[V] The patch sites keep their callers' registers.** 5478 calls of the five sites over
  tests/cost-s1.keys and tests/golden/leds.keys: only each site's own registers changed; SR's
  system byte and the caller's 64 stack bytes always as they were. The mutation (the gate
  allowed d0 only) fails as it should. The flags are free at every site: the next stock
  instruction sets them (`move.w d0,ccr` after the gate, `move.w d2,46(sp)` after the word,
  `tst` after the notes).
- **[V] gcc planted `trap #7` three times in seqpage.c**, for a NULL dereference it could
  not rule out through a second `sec_of()` call (tools/opsweep.py; objdump shows them).
  Unreachable; fixed by one lookup per section, 172 bytes less. No FPU, EMAC or privileged
  instruction in any mod.
- **[D] UI stack.** The deepest entry point: `euc_ev_tick` 592 bytes (through
  `parts_rows` > `gen_morph`), `seqp_draw` 544 plus the firmware's draw calls (measured at
  the LED site: `pv_site_leds` 840 with VIEWLEDS).
- **[D] Memory** (tools/resources.py, from the .elemod files; the link's total agrees
  within 3 bytes of alignment): pvbase 5536, pveuclid 29373, pvturing 22080 bytes of the
  shared 131072.
- **[D] Load** on digiemu's cycle model (tests/cost-s1.keys, tools/loadprobe.py): while
  the pattern plays pvbase 0.02%, pveuclid 0.01%, pvturing 0.03% of the core's cycles
  (core 0.02%), the firmware itself ~63% busy; the peak pveuclid 0.19% while DENS turns
  (a rhythm rebuild). A model, not the device: zero-wait memory, the manual's timings.
- **[D] Cost per call** (executed bytes, tests/cost-s1.ceil): `pv_gate` 838 max,
  `seqp_enc` 10776, `euc_tick` 94972, `tur_tick` 286080.
- **[D] A golden that moved with timing.** tests/golden/leds.keys snapped the stock screen
  mid-transition (VEL's value after a fast two-detent turn, the title scrolling after
  PAGE); the smaller pvbase flipped it. Now one detent at a time and settled snaps. It
  also closed the page with NO before RECORD, so it turned VEL on the stock page, not
  DENS on ours: now it keeps the page open, as its comment says.
- **[D] Navigation** (tests/golden/nav.keys, every key class with the page open): FUNC +
  PAGE, + T1-T4, + PLAY reached the firmware with the page still open (the pass-through
  keys were tested before FUNC), so the length setup ran invisibly under it: fixed. The
  trig keys now pass through with the page open (PV: place trigs while watching the
  rhythm). TEMPO, PTN and BANK passed through draw under the page (it draws the whole
  frame; PTN + a trig key changed the pattern unseen), so they close it, as before.

## TigerStyle pass (2026-10-06; docs/tiger-style.md)

Build dn1-5d52046133 and later, Digitone mk1 OS 1.44, `make emu` green.

- **[V] The engines kept 8 tracks, 4 of them never played.** The gate runs for the synth
  tracks only (`pv_gate`: `t >= PV_SYNTH` returns); `EUC_TRACKS`, `TUR_TRACKS` now 4.
  RAM 61800 -> 55820 bytes (the release link; host build bss 10176 -> 4592).
- **[V] The BOOL rows and a live chain's rows and forced steps were kept per buffer, the same
  in both** (no register in them): one copy.
- **[V] DENS and LEN stepping give the values they gave**: HEAD's linear scan against the
  galloping search, 95342 random calls through live.c, values and masks equal. A plain
  bisection was slower than the scan on cost-s1 (`seqp_enc` 19528 vs 10776 executed bytes):
  a count spans few values there.
- **[D] A LEN pattern was rebuilt for every repeat over the track** (LEN 1 on 64 steps: 64
  `parts_rows`); built once now unless a part reads the stored trigs.
- **[D] The trig LEDs evaluated a live track's loop step by step, twice per key, 16 keys a
  frame.** Its masks are now evaluated once per change (`mask_of`, `stale`). Costs against
  0.10: `pv_gate` 768 (838), `seqp_enc` 10586 (10776), `euc_tick` 90406 (94972).
- **[D] tests/golden/split.keys turned 2-3 detents at once**, and its snaps moved with the
  build's timing (a lost detent: DENS 18/64 for 16/64; a re-arm more or less), passing or
  failing on code that only moved. Now one detent at a time; re-recorded: the fires while
  stopped (a re-arm per detent), EUCL's ON label timed out at `splt1`, TEMPO's blink.
  Replays the same with `DIGIEMU_EXACT=1`. bool, euclid, freeze and melody still turn
  several at once [O].
- **[O] `-Os`** halves the code (the release's RAM 61800 -> 41236 bytes) but calls libgcc's
  `__ashldi3` and `__lshrdi3` (pvbase would export them: a draft in 32-bit halves passed an
  exhaustive host check) and raises executed bytes ~45% (`seqp_enc` 22274, `euc_tick`
  139164: over their ceilings). Not taken.
- **[O] `PV_ASSERT`** stops host tests; on the device it compiles out. A counter the emulator
  suite reads would check it there too.

### Second pass (2026-10-06)

- **[V] tools/stackcheck.py missed every call to a gcc clone** (`gen_interp.part.0`): gcc
  writes those call-graph edges with no label, and the edge pattern required one. The bound
  for `euc_ev_tick` was 592 (above, "UI stack": wrong); with the clones 916 at HEAD, 852
  after `gen_interp` lost its copy of a's hits, 776 with its distances computed as sorted
  (`gen_interp.part.0` 404 -> 264 bytes). The check now fails on an edge it cannot parse.
  objdump confirms the `jsr gen_interp.part.0` in `gen_morph`.
- **[V] Each engine kept its settings twice**, `p[]` beside `cfg` (rhythm) and `reg.pq`,
  `reg.prob`, `reg.pitch`, `sr_now.length` (register), every setter writing both. Now one
  copy: `euc_track` keeps ON and LEN, `tur_track` the seed, the getters read the rest
  where the engines use them. livecheck reads them there (`tur_layout` gives the offsets).
  HEAD against this through live.c: 149439 random calls, every setting, mask and note equal;
  a swapped getter fails it.
- **[D] The register computed notes it threw away**: catching up runs every played step for
  the register's state, and computed each step's note too. And `pitch_degrees` built the
  scale (KBD: from the keyboard's mask) to count it, twice a step. `tur_tick` 285456 ->
  211096 executed bytes on cost-s1.

### The rhythm engine, simplified (2026-10-07)

- **[D] A track's loop is a function of its settings, stored trigs and the register's bits.**
  The engine kept its own double buffer, rebuilt every track at every loop wrap, kept played
  steps' old bits, and evaluated a track hearing the register step by step at interrupt
  level (a second implementation of the layer logic). Now both loops' masks (and the page's
  BOOL rows) come from one `parts_rows` call each, built at a change: a setting, the length,
  the stored trigs, or a register rebuild for a track that hears it. A wrap builds nothing.
  A step's two gate reads are in one call of the stock step fire (1.44 0x4009451e), so no
  change lands between them. The gate reads a word for every track.
- **[V] Same behaviour**: every golden and model check unchanged; test_live's 1500
  scenarios pass, and two mutations (one mask for both loops; ignoring register rebuilds)
  fail 6 each. The rebuild test now expects one build per register change for a track that
  hears it, none for one that does not.
- **[D] Removed, unreachable**: LEN (a loop shorter than the track, repeated) and the main
  ROT (each part has its own); their slots stay for the saves' numbering and read 0. Moved
  out of the mods (`src/gentest.c`, tests only): `gen_dn2`, `gen_clamp_rot`, `gen_pulses`;
  deleted: `gen_sr_pattern` and the `tick_index` every register tick kept for it,
  `parts_pattern`, `parts_source`.
- **[D] Computing the BOOL rows per draw** (instead of storing them) saved 248 bytes but put
  the generator under the page's draw: stack 944 of 1024. Stored, filled by the same
  `parts_rows` call as the masks: 652.
- Costs: `pv_gate` 768 -> 278, `euc_tick` 90326 -> 59748; RAM 52024 -> 45808 (pveuclid
  28.3 -> 22.3 KB); euc.c 650 -> ~480 lines.

### -Os, and writable data among the code (2026-10-07)

- **[D] -Os** (with pvbase exporting `__ashldi3`/`__lshrdi3`, 0 mismatches over 6016 shifts on
  Unicorn's ColdFire): RAM 45808 -> 33964; executed bytes +1% to +14% per call, CPU share
  +0.01 to 0.03 points (loadprobe). Not adopted: under -Os three goldens and repl09 failed in
  both fast and exact mode, while each engine, built -Os and run alone on the same emulated
  CPU, matched its reference.
- **[D] Writable `.data` sat on code pages**: elekloader's mod.ld puts `.data` in `.run`. Six
  statics (`pd`, `pd_gen` in both glues, `freeze_t`, `kill_track`, seqpage's `shown`) moved to
  `.bss` (none encoded as 0, `struct pdb` const with its counter outside). Under -Os that
  fixed `register` (PROB and SEED turns had no effect) and `euclid`; at -O2 nothing changes.
- **[V] -Os adopted** once input was deterministic (next section): the suite, the exact
  mode and every EMU_SET pass on it. RAM 45156 -> about 33700 bytes.
- **[V, solved below] -Os failed `split`**: split 2's ROT ends at 1, not 2 (RAM read at the end of the
  story; -O2: 2). Not padding: `.bss` moved off the last code page, still 1. A lost encoder
  detent is the lead (tools' runners disagree on when), not found.

### Why emulator input was flaky, and the fix (2026-10-07)

A story's knob detents arrived or not depending on the build's timing (-O2 vs -Os, any code
change), so goldens recorded lost input and flipped on unrelated changes. Two causes, both
outside our code:

- **[V] digiemu's panel feed ignores the interrupt mask.** `panelin.feed` raises the UART's
  receive vector (154; level 3 in the INTC, ICR read at run time) at whatever instruction is
  running. The hardware cannot interrupt code at mask 3 or above; a feed landing there could
  leave the receive path inconsistent, and input after it was lost. The CPU runs at mask 6
  most of the time, at 1-2 ~8%, never 0 (sampled). `tools/keyscript.py` now feeds only when
  the mask is below the vector's level, running the CPU on in 0.01 ms slices until then.
- **[V] The firmware drops knob input for ~640 ms after every ~65 s.** The encoder handler
  (1.44 `0x400e8fc6`) drops a knob's message and clears its count while a 12-bit tick counter
  (`0x4321ce74`, ~16 ms a tick) is within 39 ticks of the knob's stamp (`0x41972cfc[knob]`).
  The stamps stayed 0, so after each wrap (4093 -> 0 seen) every knob is deaf for 40 ticks.
  prob09's second fast turn and split's CLUS turns fell there on -Os: the first detent
  landed at 4093, eight more fed at 0..34 were dropped. On the device this is the same code:
  a knob would ignore turns for ~0.6 s about once a minute [D: read, and seen in emulation;
  not checked on hardware]. keyscript waits for no knob to be inside the guard, feeds one
  detent, and waits for the UI's encoder dispatch (`0x40019de4`); a detent not delivered, or
  more than one count's worth arriving, fails the run.
- **[V] Where a story met the wrap still moved with the build** (2026-10-10): the settled
  snapshot's counter was 3812 on one rhythm image (a wrap ~4.5 s in) and 2525 on the one before
  (~25 s in), so freeze's FUNC turn waited a whole guard on one build and not the other, and
  its fires fell on either side of a snap (with `DIGIEMU_EXACT=1` differently again). The
  counter's readers: the panel's tick (`0x400e8944`, the wrap at `0x400e8a2a`, which shifts the
  key stamp `0x4321cdd4` by 4096 and not the knob stamps), the key handler's double press
  (`0x400e8ddc`: counter - key stamp under a limit), the knob handler (`0x400e8fb6`,
  `0x400e8ffe`) [V: a scan of the image for the address and its neighbours, and a read and
  write hook over two stories, two wraps included]. keyscript now starts every script with the
  counter at 40 and the key and knob stamps shifted by the same amount (`panel_clock_start`):
  every interval the firmware measures is kept, the next wrap is ~65 s away, longer than any
  story.
- The 1.43 "dead zone" driver digiemu documents (`0x400dbd72`; 1.44 `0x400dbfe6`) never ran
  for these knobs: not the cause here.
- Goldens re-recorded with every detent delivered changed only in the re-arm fires while
  stopped (one per detent); screens, LEDs and played notes unchanged.

### Awaits: key scripts wait on state, not time (2026-10-08)

Key scripts waited in guessed milliseconds: a story's snap landed wherever the firmware had
got to by then, and every wait was paid in full. Now they wait for what a wait stood for
(`tools/awaits.py`, the session side in `tools/keyscript.py`'s Watch; host tests
`tools/test_awaits.py`). What the waits were for, and what replaced them:

| wait | for | now |
|---|---|---|
| `wait 1000` at a script's start | nothing found: the snapshot takes input at once | dropped |
| T1 held 900 ms | the firmware's hold repeat (~400 ms; flags 9 at the UI's key dispatch) opens the Mod Menu | `await hold` |
| 300-400 ms after YES, a section key, a detent | our page redraws in one frame at the next UI tick | `await screen` (stopped), `await mem pvbase:open_ != 0` / `pvbase:section` (playing) |
| 1000-2000 ms after LFO, UP, TEMPO, PTN, FUNC + PAGE, NO | the stock screen: transitions drawn as frames 30-170 ms apart | `await screen` (changed, then still 250 ms) |
| 3000 ms after the last NO (`page`) | **[V]** the stock header shows a track or page title while a u16 at 1.44 `0x41a5b6ee` counts UI ticks (30/s) down from 120 (armed by a track key, a page key; seen in two RAM traces); at 0 it animates back to the pattern name (~300 ms) | `await mem fw:title.w == 0`, `await still` |
| 1200-1500 ms after EUCL on | its ON label: `sw_shown`, 30 UI ticks | `await mem sw_shown == 0` |
| digiemu's after-times (tap 300, press/release 100, turn 150), `wait 100` between FUNC-held keys | the key reaching the firmware | each key waited for at the UI's key dispatch (`0x40019d9c`); a key line's after-time is 0 |
| 500 ms after STOP | the playhead gone | `await still` |
| 2500-36000 ms while playing (model checks), punchcheck's 1 / 3 / 6.5 s | a stretch of steps a check reads | `steps N` (every tool now counts track 1's steps; was N x 167 ms outside golden.py) |
| prob09's `wait 30` after a turn | the snap inside the step the turn lands in | kept: time is the point |

- **[V] The same states.** With digiemu's old after-times put back only on keys followed by
  `steps` (the goldens counted steps from 300 ms after PLAY), every golden of every set
  replays the same but nav's `ptn-closes` and `no-closes`: the goldens caught the stock
  header mid-animation; the awaits snap the title still shown. As committed, the playing
  snaps move ~2 steps earlier (steps count from the key): goldens to re-record. Every
  converted story replays the same with `DIGIEMU_EXACT=1`.
- **[D] Faster.** The pv set's 15 stories: 325 -> 177 s emulated, 444 -> 272 s wall (4 at a
  time, same machine and load); nav 48 -> 11 s emulated. The 16 model checks pass
  (livecheck x5, freezecheck, srcheck x3, punchcheck x4, cost, costfires, abi): 1270 -> 778 s
  wall summed (lock09 123 -> 61, partsview09 45 -> 18). tools/loadprobe.py on the converted
  cost-s1 runs, shares as before (playing: pvbase 0.04%, pveuclid 0.01%, pvturing 0.02%).
- **[D] golden.py took re-arms for steps.** While stopped, each re-arm evaluates step 0;
  two within 400 ms (turns now ~330 ms apart) read as playing and moved snaps "to mid-step".
  The step length now counts only while the transport plays (`0x4138f208` == 1).
- **[D] `punch_draw` reached 11850 executed bytes (ceiling 5540)** on the old FX screen when
  FUNC + ten trig keys came back to back while playing. The legend screen (pvpunch) draws
  the same 16 cells whatever changed: cost-fires' `mash` segment (the same keys, 20 ms
  apart) peaks at 5986 of its 8100 ceiling (docs/findings/punch.md).
- Stock screens draw no "done" flag we found; a screen await is "changed, then still for
  250 ms", past the firmware's longest gap inside a transition (AMP 137, LFO 167 ms). The
  PTN popup blinks once a second: it never holds still for long. **[V]** A project save's or
  load's progress bar stalls past 250 ms in exact mode: performsave's `await screen` took a
  stalled bar for done, the keys after it were lost, and the golden recorded LOAD 002 never
  happening (its page empty, not B3 with the macro back). Those three awaits are
  `await screen 1000 within 20000`; seen in both modes, the restored page checked.
- **Goldens re-recorded** for every set (pv, base, rhythm, pitch, punch, perform) once the
  stories of pvpunch's FX navigation, pvperform and the new defaults were converted too
  (a `wait` left only where time is the point: prob09; `tap YES` in a menu that may not
  redraw waits `still`, not `screen`; RECORD's blinking trig key: `await screen`).
- **[V] How often the firmware re-arms while stopped moves with timing.** A project load
  re-arms step 0 five or six times within ~600 ms of the load's start (traced per fire:
  5 in the golden, 6 once the audio interrupt got cheaper, "Skip silent voices"); a snap
  well after the load counted them all, so performsave's after-002 failed on 12 fires for
  10, the screens and LEDs the same. No await fixes a count the firmware's own work decides:
  golden.py keeps a stopped fire once per snap (track, step and note), so what a re-arm
  plays is compared, not how often. Re-recorded every set: only stopped duplicates left the
  goldens (49 snaps; the screens and LEDs the same but TEMPO, which is not compared).
- **[O]** The timings above shared the machine with other agents: re-time on an idle one.
- **[O]** `tools/ledsnap.py` shows stale key LEDs at every snap of a key script, where
  golden.py's recorder reads them right (the UX review, docs/findings/ux-review.md, recorded
  through golden.py for that). Unfixed; use golden.py's PNGs for LEDs.
