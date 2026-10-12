# TigerStyle, for a mod in C

TigerBeetle's [TIGER_STYLE.md](https://github.com/tigerbeetle/tigerbeetle/blob/main/docs/TIGER_STYLE.md)
is written for Zig and a database. This is the subset that changes what we
write here: freestanding C on a ColdFire, two threads (the UI task and the
sequencer's interrupt), no C library, 128 KB of RAM shared with every other
mod. Its order of priorities is ours: safety, performance, then developer
experience.

## Safety

- **Static allocation only.** No heap exists; every table is a global sized at
  compile time. Size it for what is hooked up, not a guess: the step gate
  runs for the 4 synth tracks (`PV_SYNTH`), so the engines keep 4
  (`EUC_TRACKS`, `TUR_TRACKS`); pvbase's clocks keep all 8. Hooking up the
  MIDI tracks raises them.
- **Every loop has a named bound.** Steps `GEN_MAX_STEPS` (64), parts
  `PARTS_N`, tracks, register bits 32. A loop over a value read from the
  firmware clamps it first (`sq_track_info`'s length is 1..64, `dev_track_len` refuses another).
- **No recursion.** `tools/stackcheck.py` bounds each entry point's stack from
  gcc's call graph; a cycle has no bound.
- **Hard limits are checked, not hoped for.** The stack (`tests/stack.budget`),
  the executed bytes per call (`tests/cost-s1.ceil`) and the RAM (the release
  link) each fail the build past their limit. A new entry point or a slower
  one raises its limit in the same commit, with the reason.
- **One writer per word.** The UI task writes the engines; the interrupt only
  reads, and what they share is 32-bit words written whole (`put_words`, the
  clock's parity before its step). State whose writer you cannot name is a
  bug.
- **Assert invariants.** `PV_ASSERT` (`src/pvassert.h`) stops a host test at
  the broken invariant; on the device it compiles to nothing, since a trap
  would stop the synth mid-performance and elekloader's checks reject traps
  [O: a counter the emulator suite reads]. Assert what the code relies on and
  cannot see, not what it already clamps: an argument from the firmware is
  clamped, an internal one asserted. Prefer making the disagreement
  unrepresentable to asserting it: one copy of a value, not a mirror kept in
  step.
- **No writable initialized data.** elekloader links `.data` into `.run`,
  among the code, so a static that starts at -1 lives on a code page and every
  write to it looks like self-modifying code to the emulator (its translated
  code in that page is thrown away). Statics start at 0 (encode "none" as 0:
  a track + 1), and tables of pointers are `const`.
- **Explicitly sized types where layout matters**: what the interrupt reads,
  what is saved (`pdblock.h`'s s16), what the emulator tools read from RAM
  (`euc_layout`, `tur_layout`).
- **Compile clean**: `-Wextra -Werror` on every mod.

## Performance

- **Sketch the cost first**, per thread: the interrupt runs at every step of
  every synth track (lookups only, no loop over steps, no firmware call); the
  UI tick runs ~30 times a second; a key or encoder event once per action.
- **Compute once, read many.** Work that depends on the tick goes in the tick,
  not in a function the firmware calls per key or per step. The trig-LED
  hook runs for each of 16 keys a frame: it reads a mask, it does not build
  one.
- **Build on change, not on schedule.** A rhythm's loop is a function of its
  settings: a wrap builds nothing, and only a track that hears the register
  rebuilds when the register does.
- **Search, do not scan**, but measure: a count that grows with its parameter
  (pulses with density, a part's length with its weight) is found by a
  galloping search (`step_edge`). A plain bisection of the whole range cost
  more than the scan it replaced, since a count often spans a few values.
- **Code is RAM.** It shares core's region with the data (1.25 MB in
  core-dn1 4.0, 128 KB before), and inlining and unrolling buy cycles we do
  not need (the mods' load is well under 1%), so the mods build with `-Os`.
  gcc then shifts a 64-bit mask by a variable through libgcc, which a mod
  has not: core-dn1 exports the firmware's own `__ashldi3` and `__lshrdi3`.
- **The cost ceilings are the oracle.** A change made for speed shows in
  `tests/cost-s1.ceil`'s numbers, or it was not one.

## Developer experience

- Names are nouns without abbreviations in new code; units last
  (`latency_ms_max`). Keep the old names; rename when touching.
- A function does one thing and fits on a screen (~70 lines).
- Comments say why, in sentences. The interface comment in the header is the
  contract; the reference model in `tools/` is the oracle.
- One source of truth: a value lives in one place and the rest derive from it.

## Not adopted

- Crash-only. A failed check on the device must not stop a synth on stage.
- Zig specifics (comptime, `defer`, explicit allocators).
- TigerBeetle's line length and formatting: follow the file you are in.
