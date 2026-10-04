# Digitone 1.44 in the emulator (digiemu 0.3.0)

digiemu 0.3.0 (irpina/digiemu, 2026-10-02) starts the Digitone's second CPU
on OS 1.44; 0.2 (the orwell68 fork we used before) never finished 1.44's
first boot. It is now `ref/digiemumac` (scripts/fetch-refs.sh). Same six
Unicorn patches, byte-identical.

## Verified on 1.44 [V]

| test | result |
|---|---|
| stock 1.44 | settles at 1400M; plays with sound (RMS ~1650-2000, as 1.43); run stage: only stock's documented 0x12a read |
| smoke marker vs stock | exactly the 9 marker pixels; audio bit-identical (3.8 s) |
| live-euclid-test (E(5,16), FUNC+RIGHT -> E(6,16)) | track 1 fires 4 7 10 13 16, then 19 22 24 27 30 32 35 (0-based), as on 1.43; track 4 as stock; step 0 prepared once at STOP |
| live-euclid-pitchtest (shift-register rhythm + melody) | every loop's fires match tools/live_ref.py (3 full loops + 1 cut); 78 of 78 generated trigs play the model's note |

So the 1.44 addresses ported by signature for the step-fire sites, the
pattern buffer, the transport and the re-arm hold in practice.

| trig-key LEDs (live-euclid 0.4 test, `tests/live-leds.keys`, `tools/ledsnap.py`, DNOS=1.44) | grid view: E(5,16) lights 1 5 8 11 14 with stored trig 7 half red; E(6,16) 1 4 7 9 12 15; page 2 repeats; track 4 and the keyboard view identical to stock 1.44; playhead white over the pattern. The same as 1.43, LED for LED ([dumps](leds/dn144/)) |
| sequencer page (seqp 0.3 + leuclid 0.4, `tests/seqpage.keys`, `tests/seqpage-pitch.keys`) | the SOUND menu's SEQUENCER row, every section, encoders, NO, TRIG twice: every screen pixel-identical to 1.43's |
| one mod, leuclid 0.5 test build (`tests/live-euclid-v05.keys`) [V] | settles (1250M); E(5,16) while playing, then GLOBAL DENS +2 on the page: track 1 fires E(6,16) from the next loop (steps 51 54 56 59 62, then 0 3 6) |
| leuclid 0.5 release build (`dn144-live-euclid.syx`, core-dn1 2.0a) [V] | settles (1400M); the page renders without the debug row ([shots](seqpage/)); sha256 elemod `b994f580…18c7c4`, syx `d035f88d…aa186` |

So the whole feature set runs on 1.44 in the emulator: the step-fire sites,
the engine, pitch, the LED site (0x40048954), the SOUND-menu site
(0x4007dee2) and the page.

## Reproduce

```bash
TARGET=dn1 scripts/build-mod.sh smoke-marker-dn1      # also live-euclid-test, live-euclid-pitchtest
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../out/dn144-live-euclid-test.syx \
   --out ../../out/check-leuclidt-dn144 --script ../../tests/smoke-dn1.keys --no-timing)
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/dnfires.py out/check-leuclidt-dn144/work/build/dn1-* tests/live-euclid-v01.keys
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/srcheck.py out/check-leuclidp-dn144/work/build/dn1-* tests/live-euclid-sr.keys --pitch
```
