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
