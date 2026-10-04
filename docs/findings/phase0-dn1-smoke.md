# Phase 0 on the Digitone mk1: emulator on 1.43, builds for 1.43 and 1.44

## Verified [V]

- Stock files from elektron.se, hashes matching elekloader: 1.44
  `d4f200d0…9c659` (PV's units run 1.44), 1.43 `c5a54cc0…5bf9aa` (still on
  the server, uploads/2026/09).
- `core-dn1` 2.0a and `mods/smoke-marker-dn1` build and lint clean for both
  (RAM 544 of 131072). fillRect: 1.43 `0x400dd292` (digihealth's
  dn143.inc), 1.44 `0x400dd506`: the 1.43 routine's first 48 bytes occur in
  1.44 there, +0x274 like the code around it.
- **digiemu runs Digitone 1.43, not 1.44.**
  - Stock 1.43 settles at 1300M instructions, as digiemu documents.
  - Stock 1.44: every symbol resolves and the UI goes live, but the
    first-boot +Drive install never finishes ("NOT SETTLED after 3000M,
    the +Drive overlay is still being drawn"; 14432 frames, 5079 overlays).
    The custom 1.44 build does the same. digiemu's profile lists 1.43 only.
    Cause [O].
- **The Digitone sounds in the emulator.** Stock 1.43's factory pattern
  plays at RMS 1400..2000 (16-bit), no samples needed (FM engine on the
  second CPU).
- 1.43 smoke build vs stock 1.43 (`tests/smoke-dn1.keys`, `tools/snapcompare.py`):
  - both snaps differ in exactly the 9 marker pixels (125..127, 0..2);
  - audio: same level in every 0.5 s, no time offset (best lag 0); 1006 of
    ~182000 samples differ by at most 8 (about -72 dBFS). Not bit-identical,
    inaudible. Cause [O]: likely the mod's extra main-CPU work per frame
    shifting when parameter updates reach the DSP CPU.
- Stock 1.43's run stage reads address 0x12a repeatedly: a stock quirk
  digiemu documents (docs/FIRMWARE-CHECK.md), not ours.

| snap | stock / custom / diff |
|---|---|
| main | ![](phase0-dn1/main-diff.png) |
| playing | ![](phase0-dn1/playing-diff.png) |

## Consequence

Develop and verify on 1.43; ship 1.44 through elekloader `ports` (one
`.elemod` per OS, addresses re-found by signature). A 1.44 build cannot be
emulator-checked until digiemu settles 1.44 [O], which the brief's rule 4
needs before anything goes on hardware.

## Reproduce

```bash
TARGET=dn143 scripts/build-mod.sh smoke-marker-dn1   # also TARGET=dn1 for 1.44
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../firmware/Digitone_and_Digitone_Keys_OS1.43.syx \
   --out ../../out/check-dn143 --script ../../tests/smoke-dn1.keys --no-timing)
(cd ref/digiemumac && .venv/bin/python -m emu.fwcheck ../../out/dn143-smoke-marker-dn1.syx \
   --out ../../out/check-smoke-dn143 --script ../../tests/smoke-dn1.keys --no-timing)
ref/digiemumac/.venv/bin/python tools/snapcompare.py out/check-dn143/work/build/dn1-* \
   out/check-smoke-dn143/work/build/dn1-* tests/smoke-dn1.keys out/cmp-smoke-dn143
```

| file | sha256 |
|---|---|
| `out/core-2.0a.elemod` (1.43) | `c6d9dbed28965bce4a827c292f499c8f5309187bf136ffb52e237bd01186b54f` |
| `out/core-2.0a-os1.44.elemod` | `5707a38e98047854eb12e5870430fb323126224f25b2a10b725badb93b97a41a` |
| `out/smoke-0.1.elemod` (1.43) | `9758d1ffdcb4b9458f30194ac2d6a3071c343f43414a3dcfd08a03e65f99137f` |
| `out/smoke-0.1-os1.44.elemod` | `51566b0cf08d8231c2a4eb711c1cd73ddfdea7cc6103ba4de8eb60417415a6c9` |
