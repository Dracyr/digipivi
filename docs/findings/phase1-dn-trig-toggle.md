# Phase 1 probe on the Digitone mk1 (1.43): toggle trig 1 from a key combo

`mods/dn-trig1-toggle` (0.2): FUNC+RIGHT (stock leaves it free; FUNC+UP is
Octave +1 here) calls `setTrig(activeTrack, 0, !current)` (0x400369a2, the same
in 1.43 and 1.44) and swallows the key. A debug overlay shows its state from
the first key event on (`tools/overlay.py` decodes it). Builds for 1.43 and
1.44 (`TARGET=dn143|dn1 scripts/build-mod.sh dn-trig1-toggle`).

## Verified [V] (1.43 in digiemu)

- **Overlay** (`tests/dn-trig1-toggle.keys`): after the first FUNC+RIGHT,
  track 1's step-1 word is `0x0000` (it had a trig: the factory pattern's);
  after the second, `0x0001`. One setTrig call per toggle; press and release
  both reach `ev_key`, only the press acts.
- **What plays** (`tools/dnfires.py`: hooks 0x40094574, the first instruction
  past the step-fire gate's trig test, d4 = track, d3 = step):

| moment | stock | toggle build |
|---|---|---|
| first play: track 1 steps 7 and 17, track 4 steps 9 and 17 | yes | yes, same times |
| loop wrap (4800 ms): step 1 | tracks 1 and 4 | **track 4 only** |
| second play | same as first | same as stock |

  So the toggle removes exactly track 1's step-1 trig from playback.
- Screens: identical to stock except the overlay rows.

## Found here

- **[V] The step that starts playback does not pass 0x40094574.** Step 1
  after PLAY never shows in the hook; step 1 at the loop wrap does (also seen
  on the Digitakt). A live layer must cover the play-start path too.
- **[V] Re-enabling a trig while stopped fires it once** through the same
  point (6301 ms, track 1 step 1, custom only): likely an audition of the new
  trig. A live-layer hook will see such non-sequencer fires.
- **[V] The audio A/B is not usable evidence on the Digitone.** Unlike the
  Digitakt's one-shot samples, the factory FM sounds have long tails and
  free-running LFOs, so once one note differs the two recordings never
  re-converge (100 ms windows differ throughout both segments, same levels;
  `tools/abaudio.py`). Count fires instead.
- The 0.1 build never settled in fwcheck: an overlay and forced redraws from
  power-on kept the settle waiting for an overlay-free frame. Visual debug
  output must start after the first key.

## Open [O]

- setTrig from `ev_key` on hardware while the sequencer runs.
- What else setTrig resets when it clears bit 0 (the word went to 0x0000;
  the original word's other bits were not captured before the toggle).
