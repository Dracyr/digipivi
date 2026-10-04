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

Not yet run on 1.44: the trig-key LED hook (0x40048954; verified on 1.43),
the sequencer page and its SOUND-menu site (0x4007dee2).

## Reproduce

```bash
TARGET=dn1 scripts/build-mod.sh smoke-marker-dn1      # also live-euclid-test, live-euclid-pitchtest
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../out/dn144-live-euclid-test.syx \
   --out ../../out/check-leuclidt-dn144 --script ../../tests/smoke-dn1.keys --no-timing)
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/dnfires.py out/check-leuclidt-dn144/work/build/dn1-* tests/live-euclid-v01.keys
DNOS=1.44 ref/digiemumac/.venv/bin/python tools/srcheck.py out/check-leuclidp-dn144/work/build/dn1-* tests/live-euclid-sr.keys --pitch
```
