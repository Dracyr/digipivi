# Digitakt mk1 1.54: which key combos are free for the Euclid page

PV's preference: the DN2 combo if it is free, otherwise a menu.

## Stock behaviour from the TRIG page [V]

Run headless on stock 1.54 (`tests/combo-probe.keys`, `tests/combo-probe2.keys`,
`tools/runkeys.py` on the sounding folder), each combo from the TRIG page:

| combo | stock opens |
|---|---|
| FUNC+AMP (DN2's Euclid combo) | **Reverb** ([png](combos/func-amp-reverb.png)) |
| FUNC+TRIG | Quantize |
| FUNC+SRC | machine select |
| FUNC+FLTR | Delay |
| FUNC+LFO | Compressor |
| FUNC+UP, DOWN, LEFT, RIGHT | no visible change |
| TRIG again, while on the TRIG page | no visible change |

![FUNC+TRIG, SRC, FLTR, LFO, UP; TRIG twice](combos/stock-func-combos.png)

So DN2's FUNC+AMP is taken on the Digitakt mk1: every FUNC + page key opens
an FX/setup page.

## Candidates

1. **TRIG pressed again on the TRIG page** opens the Euclid page, like a
   second TRIG page. **Recommended.**
   - Stock shows nothing for it. [V]
   - Stock changes no model state for it. [V] `tools/ramdiff.py` ran
     `tests/ramdiff-trig-control.keys` vs `tests/ramdiff-trig-twice.keys` (the
     same, plus the second TRIG tap) and diffed all 128 MB of DDR at the same
     emulated moment (2100 ms; sessions are deterministic). 26 ranges, 1886
     bytes differ, none inside the Project object (0x429de6b0..0x42a18720 in
     that run), the active pattern_t (0x409bbc18..), or the ProjectSettings
     data (0x4197c6ac). They are task stacks, event queues and heap
     bookkeeping. One run.
   - A mod needs no firmware address for it: `ev_key` sees every page key, so
     it can remember the last page key pressed and take TRIG when TRIG is
     already current. [O] Pages opened other ways (FUNC combos, menus) need
     the mod to drop its idea of "on TRIG"; any FUNC-held key or a non-page
     key that opens a view should reset it.
2. FUNC+UP/DOWN/LEFT/RIGHT: nothing visible from the TRIG page, but in grid
   record they likely shift or rotate trigs [O]; worse to take.
3. A menu entry (core's `ev_settings` row): always works, slower to reach.

## Pressing a page key again [V]

`tests/page-repeat-probe.keys` on stock 1.54: each page key pressed one, two
and three times, comparing screens.

| key | 2nd press | 3rd press |
|---|---|---|
| SRC | second sub-page | back to the first |
| FLTR | second sub-page | back to the first |
| LFO | second sub-page | back to the first |
| TRIG | nothing | nothing |
| AMP | nothing | nothing |

So TRIG and AMP are the two single-page keys: each has a free "second page"
slot that matches how SRC/FLTR/LFO already behave. TRIG→TRIG for Euclid,
AMP→AMP held in reserve (macros, the looper). Only TRIG's repeat has had the
RAM-diff check above.
