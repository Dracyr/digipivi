# UX review: pvbase, pveuclid, pvturing, pvpunch 0.11 (DN OS 1.44)

A Digitone performer's first session with the four mods, knowing only the
mods' `mod.json` descriptions and `docs/TESTING-ON-MAC.md`. Release image
`out/dn144-emu-pv.syx` (build dn1-55f936f5a6), digiemu with fast_idle,
every session from `tests/golden/_open.keys` (fixed seed). Scripts:
`ux-review/keys/`; screens with key LEDs (golden.py's renderer):
`ux-review/` (`ux-review/SESSION-SNAP.png`). Fires (track, step, note)
from golden.py's recorder.

**[V]** seen in the emulator (PNG or recorded fires), **[D]** inferred
(from the code or the docs).

## Scores

| task | score | why |
|---|---|---|
| 1. find each mod, know where you are | 4 | Mod Menu is clean, SEQUENCER titles and green/blue section LEDs orient well; PUNCH FX's screen has no title or legend |
| 2. EUCLID rhythm, splits, BOOL, freeze | 3 | DENS/MODE/freeze work and sound right, but DENS moves 4 per detent by default, split values are offsets, E-H are invisible, the 64-step strip is hard to read |
| 3. TURING melody, lock, kill, scale | 2 | the default melody is chromatic and a locked register wanders (INT); SCAL turned right does nothing; PROB, MODE, DLTA/RHO/WIN/ANCH need the source to decode |
| 4. PUNCH FX performance | 3 | holding, combining, latching and one-off picks feel immediate and the screen names what runs; but no hint of which key is which effect, nothing happens with an empty mask, quantize is invisible |
| 5. moving between mods and stock pages | 3 | nothing stuck or lost; but in FX mode the Mod Menu is unreachable, a held track key plus YES silently changes quantize, and stock pages open hidden under the FX screen |

## Issues, by priority

### Annoying

1. **PUNCH FX quantize is invisible.** [V] Expected: YES shows STEP/BEAT/BAR.
   Happened: three taps of YES, the screen never changes
   (`p1-latched-vramp.png`, `p1-quant1.png`, `p1-quant3.png`; glue.c's
   `punch_draw` draws no quantize state [D]). A performer cannot know
   whether the next hold lands now or on the bar. Tweak: show `Q:STEP`,
   `Q:BEAT`, `Q:BAR` under the track grid, and flash it big for ~1 s on YES.

2. **TURING's default melody is not in key.** [V] The description promises
   "a melody ... in the track's key"; the default SCAL KBD follows the
   keyboard's scale, which is CHRO on the factory project
   (`s1-quant-page.png`), so PTCH TRIG plays chromatic notes (fires
   85, 82, 85, 77, 67, 88 ...). Tweak: when the keyboard scale is
   chromatic, let KBD fall back to a real scale (MAJ or minor pentatonic)
   on NOTE's key, or default SCAL to PENT; show `KBD:CHRO` as a warning.

3. **A locked register does not repeat its melody.** [V] Classic Turing
   lock (PROB 256) = a loop. With the default P.MODE INT the notes
   transpose every register cycle: step 4 plays 85, 67, 73, 79 on four
   loops; with ABS 85, 85, 85, 85 (`keys/l-int.keys`, `keys/l-abs.keys`).
   Tweak: default P.MODE to ABS, or rename INT to `WALK` so the drift is
   expected; P.MODE belongs on QUANTIZER (it shapes notes, not bits).

4. **SCAL turned right does nothing.** [V] KBD is the default and the last
   entry, so the first instinct (turn right) is a dead knob
   (`t1-scal2.png`: two detents right, still KBD); left goes DIM, WHOL ...
   Tweak: put KBD first, or wrap. Leaving KBD also jumps KEY from G5 (the
   keyboard's root) to C5 (NOTE) (`t2-scal-pent.png`); say so, or keep the
   root.

5. **EUCLID DENS moves 4 hits per detent by default.** [V] The description
   says "moves a pulse per detent"; the default MODE is SPLT4, where a
   detent moves every split: 16/64 -> 20/64 -> 36/64 after 4 more
   (`e1-dens1.png`, `e1-dens-busier.png`). "5 hits in 16 steps" reads as
   `20/64`. Tweak: in SPLTn with equal splits show the per-split value
   (`5/16 x4`), or default to SPLT1; fix the description either way.

6. **PUNCH FX gives no clue which key is which effect.** [V] The idle screen
   is the track grid and a smiley (`p1-fx-idle.png`); the names appear
   only once an effect runs (`p1-repeat.png`, `p1-three-held.png`).
   Sixteen effects from memory is hard on stage. Tweak: while FUNC is held
   (or on a long press of NO), show a 4x4 legend of the effect names; put
   `PUNCH FX` and the quantize on the idle screen.

7. **An effect with no tracks in play does nothing, silently.** [V] FX mode
   starts with an empty mask: holding trig 1 lights it red, the face stays
   and nothing changes (`p1-hold1-nomask.png`); the other keys stay dark
   until a track is in the mask (`p1-mask-t1t4.png`). Tweak: start with the
   track the Mod Menu was opened from (T1 held -> T1 in play), and/or show
   `FUNC+T1-T4: PICK TRACKS` while the mask is empty.

8. **In FX mode the other mods are out of reach, and a habitual hold eats a
   YES.** [V] Holding T1 for the Mod Menu inverts T1 instead (no menu,
   `n1-menu-again.png`); the YES that follows silently steps the quantize.
   Reaching EUCLID means NO (which releases every latch) and NO again.
   Tweak: let FUNC + hold a track key (or NO held) open the Mod Menu in FX
   mode, keeping latches; or keep FX running in the background while the
   SEQUENCER page is open.

9. **Stock page keys in FX mode change the page behind the FX screen.** [V]
   TRIG or AMP lights its LED red, the FX screen stays
   (`p1-trig-key-in-fx.png`, `n1-fx-amp.png`); the page appears only after
   leaving (`p1-no2.png`). The LED says one page, the screen another.
   Tweak: a page key leaves FX mode (latches kept or a hint), or is
   ignored while FX mode is on.

10. **EUCLID's E-H knobs work but show nothing.** [V] FUNC + F moves split
    2's DENS (16/64 -> 17/64) and E moves split 1's CLUS, with no label or
    value on the page (`e2-func-f.png`, `e2-e-clus.png`). Tweak: a second
    row with `S1 S2 S3 S4` CLUS sliders (DENS while FUNC is held), or a
    1 s popup of the touched split's value.

### Polish

11. **Split and layer values are offsets.** [V] SPLIT 1 DENS reads `+2`,
    SPLIT 2 `-2`, LEN `0(32)` (`e2-split1-dens.png`,
    `e2-split2-dens.png`); the hits a split plays are not shown. Tweak:
    show the result with the offset small: `10/32 +2`; LEN as `32` with
    the offset only when non-zero.

12. **The pattern strip is hard to read at 64 steps.** [V] 2 px per step,
    a hit a 1 px bar, the playhead a dot under it (`e1-dens1.png`,
    `e1-clus-start.png` vs `e1-clus-end.png`: start and end clusters look
    alike). The trig keys in RECORD are the clearer view (blue generated,
    red stored: `e1-rec-grid.png`). Tweak: draw the trig page being shown
    (16 steps, 8 px each) with the 64-step overview as a thin line, or
    thicker hit bars.

13. **CLUS has no number and takes ~16 detents from Euclid to an end.** [D]
    (step 8 of a 0-255 range; 3 detents barely move the slider,
    `e1-clus-start.png`). Tweak: show `S40%`/`E40%` under the slider;
    a coarser step.

14. **BOOL2's layer 2 starts with LOGIC NONE.** [V] Choosing BOOL2 makes
    layer 2 replace layer 1, so the first layer has no effect until LOGIC
    is set (`e3-layer2.png`); with SRC SR, DENS/LEN/CLUS show `-`
    (`e3-layer2-src1.png`). Tweak: default layers 2-4 to AND (or OR); show
    `SR` hits in the layer's row.

15. **Freeze does not say it replaces the track's trigs.** [V] With BOOL2
    AND TRK, YES left track 1 with only the trigs both layers shared
    (`e3-freeze-ask.png`, `e3-frozen-grid.png`). Tweak: `REPLACE TRIGS?`
    or `FREEZE n TRIGS (REPLACES)`.

16. **SHIFT REG jargon.** [V] DLTA, RHO, WIN WRAP, ANCH and PROB 0-256
    (`s1-shiftreg-page.png`) are in no description; QUANTIZER's `MODE 0`
    (modal rotation) shares a name with EUCLID's MODE (SPLT/BOOL)
    (`s1-quant-page.png`). Tweak: PROB as `LOCK` at 256, `RND` at 128,
    `INV` at 0, numbers between; rename MODE to `ROT` or `MODL`; one line
    each in the description or TESTING-ON-MAC.md. KILL relabelling PROB
    while held is good (`e3-kill-held.png`).

17. **KEY's `G5` reads as `GS`.** [D] In the OLED font 5 and S are close
    (`s1-quant-page.png`, `t1-fift1.png`). Tweak: `G 5` or `G-5`.

18. **PTN closes the SEQUENCER page for good.** [V] PTN, then NO, lands on
    the stock SYN1 page, not back on EUCLID (`n1-ptn-no.png`). As
    documented, but a return to the page would keep flow.

19. **TESTING-ON-MAC.md does not know pvpunch.** [D] It lists three mods
    and says "MIDI tracks are untouched"; pvpunch reaches MIDI tracks. The
    user's only guide misses the fourth Mod Menu entry (`s1-menu.png`).
    Tweak: add PUNCH FX's keys (FUNC+T, MIDI, YES, NO, NO) and fix the
    limits.

## PV's decisions (2026-10-08)

| # | decision | where |
|---|---|---|
| 1 | quantize shown (`Q:STEP`), flashed big on YES | punch.md |
| 2 | KBD over a chromatic keyboard plays minor pentatonic (`CHRO>` `PNMI`) | pitch.md |
| 3 | INT renamed WALK; ANCH in steps, 64 by default; regrouping SHIFT REG / WALK / QUANTIZER proposed [O] | pitch.md |
| 4 | KBD first in SCAL | pitch.md |
| 5 | EUCLID defaults to SPLT1 | seqpage.md |
| 6 | a fixed 4x4 legend of the effects (4-letter names), running ones inverted; the smiley dropped | punch.md |
| 7 | `HOLD OR LATCH TRACK` while the mask is empty | punch.md |
| 8 | a track key held alone opens the Mod Menu, latches playing on (FX tag); a mod-callable menu or LEFT+RIGHT asked upstream [O] | punch.md, core30.md |
| 9 | a page key peeks at the stock page, the trig keys still FX | punch.md |
| 10 | a turned knob's full name and value in the title bar, as stock | seqpage.md |
| 11-19 | open | |

## Keep (felt good)

- Mod Menu: three named entries, YES OPEN / NO CLOSE (`s1-menu.png`).
- The SEQUENCER frame: boxed track, titled section, section keys green
  (open) and blue (available), stock layout of knob labels
  (`s1-euclid-page.png`, LEDs in the run log). A short T2 follows the
  track (`n1-t2-page.png`); NO returns to where you were.
- EUCL's label flashing `ON`/`OFF` on a toggle; the freeze dialog on the
  page itself (`e3-freeze-ask.png`, `e3-frozen.png`).
- Generated trigs blue on the trig keys in RECORD (`e1-rec-grid.png`).
- KILL replacing PROB's label while held; bits visibly entering the
  register (`e3-kill-held.png`, `t2-after-kill.png`).
- PUNCH FX: the 8-cell track grid with the addressed group outlined twice,
  MIDI white with purple cells (`p1-mask-midi1.png`); the running effects
  listed by name (`p1-three-held.png`); held keys blink with the steps,
  latched ones solid (`p1-latched-vramp.png`); a held track key as a
  one-off pick (`p1-oneoff-t2-half.png`); NO = panic, NO again = leave.
- The mods compose: OCT UP raised pveuclid's generated notes (fires 96,
  99 for 84, 87) with a latch while EUCL ran (`keys/n1.keys`).

## Not judged in the emulator

- Sound and feel: digiemu's audio (RMS 0 in a stopped run, not checked
  playing); timing feel of repeats and stutters; whether CLUS or DENS feel
  right under the fingers.
- Real LEDs: brightness of blue vs. dim white, half-lit keys, and the
  blink of held effects in daylight.
- Encoder acceleration and the 4x push-turn on real hardware.
- Saving and reloading a project (PVEU/PVTU blocks, the punch mask per
  pattern).
- Whether the step-0 fires recorded while turning knobs stopped are
  audible on hardware (silent in the emulator: `keys/a1.keys`, RMS 0).
