# Plan: quality gates, and the numbers modwerk publishes

Status: checks 1-6 done (2026-10-06; results: docs/findings/quality.md); the modwerk
submission open. PV: all checks wanted; publish on modwerk (elekloader is merging into
it) once the Forgejo repo is public.

## Why

pvbase hooks the sequencer's interrupt: three of its four sites run there and
call our C. The goldens and model checks catch wrong behaviour, not a
register, flag or EMAC state that leaks and happens to be harmless today, nor
a stack that grows toward a task's limit (the smallest task stack is 0x800
bytes). And modwerk's publication gate asks for measured memory and load.

## What modwerk asks (contract v3, docs/SDK.md, src/catalog/module-contract-v3.ts)

| field | ours |
|---|---|
| evidence tier `author-hardware` or higher: PV's report from a unit (model, OS, date, tester, duration, summary, limitations) | PV, by hand (rule 2) |
| `resources.memoryBytes`, `fastBytes` | the resource report (below) |
| `resources.load` with method `static`, `emulator` or `hardware` and its conditions | the resource report's load, method `emulator` |
| screenshots where the mod appears (hardware or emulator captures) | golden PNGs, picked per mod |
| gauges cpu/dsp/memory (minimal to high, with a rationale) | from the report |
| `modwerk.module.json`, `build.json`, README, TESTING, LICENSE, `module:doctor`, the sequencer category guide | written at submission |
| an `.elemod` release in elekloader's catalog | Forgejo releases, once the repo is public |

modwerk itself has no stack, cycle or ABI analysis for ColdFire mods
(surveyed 2026-10-06, commit 7f49199); the checks below are our own bar.

## The checks

1. **`-Wextra -Werror`** on every mod's C. Measured: 0 new warnings in all
   three mods.
2. **Cost ceilings.** `tools/costprobe.py` (22 s) runs in `make emu`, not
   only `emu-full`, and fails above a ceiling per entry point. Baseline
   (cost-s1.keys, 2026-10-06), executed bytes per call, max: `pv_gate` 838
   (interrupt), `seqp_enc` 10776, `euc_tick` 94900, `tur_tick` 283768.
   Ceilings sit above these with room for the seed's variation; a deliberate
   slowdown raises one in the same commit, with the reason.
3. **The resource report** (`tools/resources.py`, in `scripts/dist.sh`), written next
   to the release:
   per mod, `memoryBytes` (`.run` + `.bss` + its table entries, from the link)
   and `fastBytes`; the stack bound per entry point; the load: the mods'
   share of the main CPU's core cycles on digiemu's cycle model
   (`tools/loadprobe.py`, ~12 min: `make load`, emu-full and releases only)
   while cost-s1's pattern plays (method `emulator`, those conditions).
4. **Stack bounds.** gcc's `-fcallgraph-info=su` (code unchanged: checked with
   `-fstack-usage`, the same bytes) gives each function's frame and calls;
   `tools/stackcheck.py` walks them from each entry point, resolving our
   indirect calls (event tables, `pv_sections`) by what each mod contributes,
   and fails above a budget. Firmware callees (the text and rectangle calls)
   are outside the bound and named. Largest frames now: `gen_interp` 404,
   `euc_tick` 236, `draw_pattern` 156.
5. **The hook ABI**, after modwerk's `sdk/elemod/core/tests/events-cpu.py` but on
   real calls: `tools/abicheck.py` checks every call of each patch site during
   two stories (5478 calls): only the site's own registers change, SR's system
   byte, SP and the caller's stack stay. Unicorn exposes no EMAC registers, so
   EMAC is check 6's: no EMAC instruction in our code. The event handlers are
   gcc's C, whose ABI the compiler keeps; the risk was the assembly stubs.
6. **The opcode sweep.** elekloader rejects ILLEGAL, LINEF and FPU opcodes at
   patch sites only; `tools/opsweep.py` sweeps each mod's code (objdump, the
   inline switch tables skipped by gcc's own bound) for traps, FPU, EMAC and
   privileged instructions. It found three `trap #7`s gcc planted.

## Build order

1. Checks 1 and 2.
2. Check 3, the report, with check 4's bound in it.
3. Check 5.
4. Check 6.
5. The modwerk submission: module folders, screenshots, PV's hardware report
   for 0.10, the repo public.
