# Phase 0: toolchain smoke test (Digitakt mk1 OS 1.54)

**Result: done.** `make smoke` builds core 2.1 and a marker mod, patches a
`.syx`, and boots it next to stock 1.54 in digiemu's `emu.fwcheck`.

## Verified [V]

- Stock OS: `Digitakt_OS1.54.syx` from elektron.se, sha256 `f78ba80f…3cf6`,
  matching elekloader's 1.54 profile.
- Toolchain: Ubuntu `gcc-m68k-linux-gnu` 13.3 (`-mcpu=54455`), elekloader from
  source, digiemu with its patched Unicorn 2.1.4 (its compatibility probes pass).
- `core-2.1-os1.54.elemod` and `smoke-0.1-os1.54.elemod` build, lint clean
  together (RAM 1416 of 131072 bytes), and patch to a `.syx` that elekloader
  verifies (sections 2, 4, 5, 8 byte for byte stock).
- fwcheck: **build PASS**. Boot to the live UI, then the script
  `tests/smoke.keys` (main screen, TRIG page, play two seconds).
  - every snap differs from stock in exactly 9 pixels, the box (125..127, 0..2),
    the marker; nothing else on screen differs;
  - audio identical to stock over 4.6 s, **but both are pure silence**
    (RMS 0), so this says nothing about sound. [V] The emulated card has no
    `/factory` samples, so the factory kit is silent (digiemu
    docs/FIRMWARE-CHECK.md, "Sound, by default"). A sounding check needs our
    own sample on the card and in the project: see phase1-trig-toggle.md.

| snap | stock / custom / diff |
|---|---|
| main | ![](phase0/main-diff.png) |
| trig | ![](phase0/trig-diff.png) |
| playing | ![](phase0/playing-diff.png) |

## Notes

- `examples/hello-marker` as shipped draws a *white* square. On 1.54's main
  screen and parameter pages the top-right corner is inside a white tempo box
  or title bar, so fwcheck saw just one pixel change (the bar's rounded
  corner). It worked, but it is invisible there. `mods/smoke-marker` inverts
  the square instead (`colour = -1`) so it shows everywhere.
- Stock 1.54 itself fails fwcheck's strict boot stage on a 1-byte read of
  address 0 (FlexBus with no chip select). The custom build does the same
  read; fwcheck counts it against the build only when stock does not do it.
  [D] a stock quirk, not a core problem.
- fwcheck cannot verify the SysEx and content checksums (digiemu leaves that
  code out); elekloader's own `verify` covers them.

## Reproduce

```bash
scripts/fetch-refs.sh                                   # refs + stock OS, hash-checked
(cd ref/digiemumac && uv sync && bash tools/install-patched-unicorn.sh)
make smoke                                              # about 8 minutes here
```

| file | sha256 |
|---|---|
| `out/core-2.1-os1.54.elemod` | `8c1fe78ccd1427d6a93f181eaad9f064efb65cf6dd683192dbcc33e83dc548b9` |
| `out/smoke-0.1-os1.54.elemod` | `0e5c99c6ca729a9e7e3eb85b443e80d56447be9610bad90dcb5c8174afa53af1` |
| `out/dt154-smoke.syx` (not for flashing) | `0fb03a05b1d330769ee67eee7d1903268dd5e9b377f010f1a8969c786515be2d` |
