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

| **leuclid 0.6 release (`dn144-live-euclid.syx`, core-dn1 2.2)** [V] | settles (1350M); screens identical to stock 1.44 over play, LFO1 DEST list, MIDI view; audio = stock shifted one 32-sample block (plocks.md) |
| leuclid 0.6 test build (Mod Menu, `tests/live-euclid-v06.keys`) [V] | settles (1500M); E(5,16) 5 8 11 14 ..., page DENS +2 from the Mod Menu -> E(6,16) 39 41 44 47 49 52: as 0.5 |
| 0.6 p-locks (`tests/plocks.keys`, `tests/plocks-leds.keys`) [V] | kit DENS offset and a DENS lock on step 6 fire as modelled; trig LEDs follow (plocks.md) |
| 0.6 LEDs (`tests/live-leds-v06.keys`) [V] | all LEDs of all snaps identical to the 0.4 dumps |
| 0.6 track keys on the page (`tests/seqpage-tracks.keys`) [V] | T2/T1 switch the open page; T2's shift register and T1's E(5,16) fire independently |
| 0.6 pitch (`live-euclid-pitchtest`, `srcheck --pitch`) | [V] settles (1400M); every loop matches tools/live_ref.py (3 full + 1 cut), 78 of 78 generated trigs play the model note: as 0.5 |
| leuclid 0.5.1 fallback (`dn144c20-live-euclid-c20.syx`, core 2.0a) | [V] settles (1400M); run: only 0x12a; FUNC+TRIG > SEQUENCER opens the page (`tests/c20-soundmenu.keys`, [menu](plocks/c20-sound-menu.png), [page](plocks/c20-page-global.png)). sha256 elemod `a8c6edd8…675052`, syx `10b6edc1…4c933` |

So the whole feature set runs on 1.44 in the emulator: the step-fire sites,
the engine, pitch, the LED site (0x40048954), the SOUND-menu site
(0x4007dee2) and the page.

## Reproduce

```bash
TARGET=dn1 scripts/build-mod.sh smoke-marker-dn1      # also live-euclid-test, live-euclid-pitchtest (core 2.2 by default)
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../out/dn144-live-euclid-test.syx \
   --out ../../out/check-leuclidt-dn144 --script ../../tests/smoke-dn1.keys --no-timing)
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/dnfires.py out/check-leuclidt-dn144/work/build/dn1-* tests/live-euclid-v01.keys
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/srcheck.py out/check-leuclidp-dn144/work/build/dn1-* tests/live-euclid-sr.keys --pitch
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/plockprobe.py out/check-p06t/work/build/dn1-* tests/plocks.keys 1   # kit/lock/engine per snap
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/slotaudio.py out/check-p06r/work/build/dn1-* 0,26,41,65 0x8100
```
