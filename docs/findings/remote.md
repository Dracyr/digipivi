# pvremote: a real Digitone's panel playing the emulator (DN OS 1.44)

Status: **works in digiemu 0.4.1 on 1.44** (pvremote alone over core-dn1 4.0: `EMU_SET=remote
make emu`). Not on hardware. Tags: **[V]** two independent checks, **[D]** read once, **[O]**
open.

## Why not stock MIDI

The stock firmware sends knob turns on parameter pages (CC/NRPN), the trig keys in keyboard
mode (notes), transport and program changes. It never sends FUNC, the arrows, YES/NO, the page
and menu keys, encoder pushes or LEVEL outside the mixer, so the emulator cannot be navigated
from it, and our mods' pages and the Mod Menu are out of reach. **[O]** (the manual, not
checked)

## Where the panel comes in

- UART8, 156250 baud: `uart8_init` 0x40002866(baud, callback), called at 0x4008d164 with the
  callback **0x400e9076**, which it stores at **0x40528620**. The vector-154 ISR 0x40002342
  calls `(*0x40528620)(byte)` once per received byte and saves only d0-d1/a0-a1, so a C
  function can take its place. **[V]** (disassembly; digiemu's symbol resolver agrees)
- The parser 0x400e9076: 0x40240038 nonzero = a header next; a header `tag << 4 | channel`
  sets the payload count at 0x419728dc (1; 2 for tags 5-6; 9 for tag 7); the count includes
  the byte in hand. Tag 2 is a button group's mask (0x400e8d3c: XOR against the last, a
  press/release record per changed bit), tag 3 an encoder's signed delta (0x400e8fc6,
  summed), tag 4 the same for channels 16-31, tags 5-6 0x400e8afc (the Keys' keybed?
  **[O]**), tag 7 a 9-byte block; tags 0, 1 and 8+ do nothing. **[V]** (read twice)
- core-dn1's `ev_key`/`ev_enc` are too late for a mirror: core takes keys for the Mod Menu
  and its hold before them, never calls `ev_enc` with the menu open, and its key records
  include the firmware's own hold/repeat events. **[D]**

So pvremote takes the callback pointer (no code site): on its first `ev_tick`, if it still
holds 0x400e9076, it becomes pvremote's, which passes every byte on to 0x400e9076. Its first
byte reads the parser's framing (0x40240038, 0x419728dc), in case it came mid-message.

## MIDI OUT

`0x40002a3a(len, buf)`: copies the buffer into a 4 KB ring under SR 0x2700 and starts eDMA
channel 37; it waits while the ring is full, so a task's call, never an ISR's. A buffer goes
in whole: the firmware's own sends cannot split a SysEx. The same address as 1.43's. **[V]**
(the 1.44 disassembly; digiemu emu/midi.py for 1.43)

## The mod (src/remote.c, mods/pvremote)

- Modes, Mod Menu > REMOTE: **OFF**; **MIRROR** (the unit plays as ever and sends; an M tag
  in the title bar); **REMOTE** (sends, and the unit's own UI gets no key or turn; a box says
  how back). Never saved: a boot is OFF.
- The ISR queues each input message (tags 2-4, 2 bytes) while not OFF; in REMOTE it passes
  none of them on (tags 5-7 always pass, never sent). A pick applies at the next header, the
  stock parser between messages too: into REMOTE it hears each held group go up.
- **MIDI + BANK** down together in REMOTE: OFF. The key that completes the chord is not sent;
  the emulator hears the first, then both go up. The stock parser hears the other held keys
  down; the chord's own releases then change nothing.
- Each UI tick: the queue as one SysEx, `F0 7D 50 <raw messages, 8-in-7> F7` (Elektron's
  8-in-7: each 7 bytes after a byte of their high bits, the first's in bit 6); turns summed
  per encoder between buttons, a button flushing them first. Claims `sysex:0x7d`.
- Costs: .run 1974 bytes, .bss 966. DIN carries 3.1 kB/s; a message is ~2.3 bytes packed, so
  all nine encoders spun every tick is about 40% of it. **[D]** (arithmetic; the tick period
  **[O]**)

## Verified in the emulator

`tools/remotecheck.py` (`EMU_SET=remote`, tests/remote.keys) records every panel message
digiemu feeds and every SysEx given to 0x40002a3a: nothing while OFF; from the pick on, the
decoded SysEx are the messages fed (turns summed alike), then the chord going up; none lost;
OFF at the end. Its PNGs (out/emu-png/remote): the M tag on AMP's page; REMOTE's box over
it, SYN1 and A -2 changing nothing beneath; AMP's page back after the chord. **[V]** (the
check and the screens)

`tools/remotepair.py` (the same set, tests/remote-pair.keys) runs two units from the same
snapshot: A with digiemu's model of UART9 (the firmware's own driver, ring and DMA), B fed
each SysEx A sent, decoded, at the same emulated time. While A mirrors (AMP, a turn, FLTR, its
second page, LEVEL, track 2) B's screen equals A's below the header (its title and pattern
name run on their own timers); in REMOTE A's box stays while B follows SYN1 and a turn; after
the chord, A is as REMOTE found it. **[V]**

The host side, `tools/test_remote.py`: each mode, the chord, a re-pick, the summing,
8-in-7's high bits, a mid-message start, a full queue.

## digiemu

On ref/digiemumac's branch `panel-remote` (local, not pushed): `HostMidi`'s sink sends a
`F0 7D 50` SysEx to the panel input as raw wire bytes (`midi.panel_remote`, then
`panelin.feed` with the window's other input; `Held.absorb` keeps the window's clicks in step);
anything else stays MIDI for the firmware. digiemu's tests pass (test_midi.py: 35); the 16
test_packaging.py failures are there without it.

Two windows on one Mac (2026-10-18, PV watching): an image with all six mods, a data folder
each (`python -m emu.portable --home DIR --add SYX --yes`); A started with
`DIGIEMU_MIDI_NAME="digipivi A"`, B with `DIGIEMU_MIDI_NAME="digipivi B"
DIGIEMU_MIDI_IN="digipivi A"` (the branch names the virtual ports from it), A played first.
MIRROR and REMOTE on A played B. **[V]** (with remotepair)

To play: pvremote on the unit; its MIDI OUT to the computer (a DIN interface); digiemu from
that branch with `DIGIEMU_MIDI_IN=<the interface's port name>`; on the unit, Mod Menu >
REMOTE > REMOTE (or MIRROR).

## Open

- The real panel's messages per detent and the tick period (the hold's 24/8 ticks suggest
  ~16.7 ms): the first hardware capture answers both. **[O]**
- The latency on hardware (a tick, DIN, the interface, digiemu's chunk): estimated 20-30 ms.
  **[O]**
- Whether elekloader welcomes a mod writing a firmware pointer in place of a site; one writer,
  at the first tick, a 32-bit store. To ask upstream. **[O]**
- The chord's first key reaches the emulator (remotepair, both orders): MIDI first leaves it on
  the MIDI tracks' page (MIDI again goes back); BANK first, its SELECT BANK A..H popup, which
  a trig key would answer. Navigation only. The chords before it leaked state: FUNC+YES+NO
  ("Prj must be re-saved!"), FUNC+UP+DOWN (the keyboard's octave), both sending every key.
