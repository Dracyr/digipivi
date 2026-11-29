# The Mod Menu's key: stock's chords and FUNC+TRIG twice

Status: probe run 2026-11-28 (stock 1.44 in digiemu, `out/probe-menu/`, fresh
session per probe off fwcheck's settled snapshot). Tags: **[V]** verified two
ways, **[D]** one run or read once, **[O]** open.

Question: core-dn1 opens the Mod Menu on a track key held alone (~0.4 s,
flags 0x9); PV holds track keys for other things and wants the gesture moved.
Candidates were a three-key chord (FUNC+SETUP+ARP, i.e. FUNC+TRIG+SYN1;
FUNC+LEFT+RIGHT) or a two-key chord, then **FUNC+TRIG twice** (the Mod Menu as
the SETUP menu's second page; PV's pick).

## When stock fires a FUNC combo [D: one session each]

Stock evaluates a combo at **the second key's down event** (FUNC held first),
never at FUNC's own down:

| probe | what happened |
|---|---|
| FUNC held, then TRIG | the SETUP menu opens ([V: p1 and p2's first press, two sessions]) ![setup](menukey/setup.png) |
| TRIG down, SYN1 down, then FUNC | **nothing**: the SYN1 page stays (`p3-pkkeys`: syn1page vs afterfunc, 0 px) — no sound menu, no arp ![the SYN1 page stays](menukey/pkkeys-func.png) |
| LEFT down, RIGHT down, then FUNC | **nothing**: no trig shift (`p4-arrows`: right vs afterfunc, 0 px) ![the grid stays](menukey/arrows-func.png) |

So a three-key chord with FUNC last would not fight stock at all. But see the
twice-gesture, which needs no ordering discipline.

## Two-key candidates: none free [D: one session each]

| combo | stock opens |
|---|---|
| FUNC+MIDI | the MIDI menu (SYNC, PORT CONFIG, CHANNELS) ![MIDI menu](menukey/func-midi.png) |
| FUNC+RECORD | **Copy Pattern** (the SYN1 page with the header "A01 Copy Pattern") — a state change into the copy buffer ![Copy Pattern](menukey/func-rec.png) |
| MIDI+LEFT | ends on the SYN1 machine page, via the MIDI menu; murky, not clean ![SYN1 page](menukey/midi-left.png) |

## The SETUP menu eats the FUNC and TRIG releases [V: p1 failed on it, runprobe re-ran it]

With the SETUP menu up, the TRIG release never reaches the UI's key dispatch
(`p1-functrig`: "release 20 at 111 ms: the UI never took it"); FUNC's release
the same (allowed in `out/probe-menu/runprobe.py`, which sets `s.untaken` as
`tools/remotecheck.py` does). So after one FUNC+TRIG the firmware still counts
FUNC and TRIG as down: the menu is the modal menu.s describes (the bank
popup's class). Consequences for any gesture on top of it:

- a second press's **down** events arrive as fresh downs (the low-level
  scanner saw the physical releases);
- anything tracking down-state at the UI level (core's `keys_down`) keeps
  stale FUNC/TRIG bits until something else clears them.

## FUNC+TRIG twice: what stock does with the second press [D: p2, p8]

First FUNC+TRIG: the SETUP menu. Second FUNC+TRIG (FUNC re-held or re-pressed
both orders tried): stock leaves the menu for the **SYN1 machine page of the
current track** (`p2-ftwice`/`p8-ftwice2`: 695 px at (0,0)-(63,31); the
intermediate snaps show FUNC's second down does nothing, the second TRIG down
does it all).

![1st: the SETUP menu](menukey/ftwice-1st.png)
![2nd: the SYN1 page](menukey/ftwice-2nd.png)

That second event is exactly what a mod takes in `ev_key` (before stock), so
the fork's gesture is: **FUNC+TRIG down while the SETUP menu is on screen (or:
while the last gesture was FUNC+TRIG) opens the Mod Menu; stock never sees
that second press.** The SYN1-page jump is overridden.

![FUNC's second down alone: nothing](menukey/ftwice-func2.png)

## Detection: the key chain's top view [V] (found 2026-11-28)

The menu is `SoundSetupMenuView` (seqpage.md section 1: title "SOUND", ctor
1.44 `0x4007df8a`, builder hooked by core at `0x4007dee2` for its rows). Its
ctor writes the primary vtable **0x401a6a04** (1.44; from the decompile:
`*param_1 = &PTR_FUN_401a6a04`; `this` arrives in d0, the m68k ABI) [D].

The view stack is an intrusive list in the view manager at **0x41a0a7e0**
(the key dispatcher 0x41a0a7a0's +0x40; every view holds it at its own +0x64,
and the key router `0x400e66e2` walks it: sentinel at chain+0x14, nodes
`{+0 prev, +4 next, +8 view}`) [V: the node the menu push created points back
at the sentinel, and walking the list finds the menu]. The stock pages do not
join the list — with the SETUP menu closed the list's single node is the main
view's, unchanged across the TRIG/SYN1/FLTR pages; the menu's push replaces
it (one node, the menu) and its close restores it [V: the 256-byte diff of
the chain closed vs open, viewscan3/5].

The predicate (first written for the 4.1 attempt below; pvbase's now), on a FUNC+TRIG down
event only:

```
node = *(u32*)0x41a0a7f8        # sentinel (0x41a0a7f4).next, the first node
view = *(u32*)(node + 8)        # the node's View, as its +0x38 base subobject
up   = *(u32*)(view - 0x38) == 0x401a6a04
```

Verified across states (`out/probe-menu/viewscan8.py`) [V]: main false, TRIG
page false, SETUP menu true, SETUP submenu true (see below), back out false,
FUNC+MIDI's MIDI menu false (its own node, another vtable).

- A SETUP **submenu** (ModSetupView, pushed inside the menu) still reads
  true: the submenu joins the menu's own list, not the chain's. So FUNC+TRIG
  toggles the Mod Menu from anywhere in the SETUP-menu world — consistent
  with "inserted into the stack"; PV approved [D: the scan].
- The gesture then is a toggle: FUNC+TRIG with the predicate true opens the
  Mod Menu (the event taken, stock's SYN1-page jump overridden); FUNC+TRIG
  with the Mod Menu open closes it and the SETUP menu shows again (our menu
  is an overlay; the SETUP menu stayed pushed underneath).
- 1.43 would need its own chain address and vtable; the mods are 1.44-only,
  so pvbase carries the 1.44 values (core needs none) [O].

The alternatives considered: a double-press window (no firmware knowledge,
but a time window and a misfire surface) and stock's own SYN1-page jump for
the second press (overridden either way).

## The sweep's cost

Seven probes, each a fresh session (`out/probe-menu/*.keys`, run through
`tools/runkeys.py`; the twice-probes through `out/probe-menu/runprobe.py` for
the eaten releases). The stock work folder: `out/check-stock/` (fwcheck on the
1.44 syx; `runkeys` wants a symbol map even for plain key runs — an empty
`<syx>.map.json` next to the build's syx answers it).

## What landed: core-dn1 5.4-pv1 and pvbase's gesture (2026-11-28, rebased 2026-11-29)

A first attempt (branch `menukey-fork-attempt`, core-dn1 "4.1" on the fork branch
`pv/core-4.1-menukey`) put the gesture in core: core checked the view list, opened the menu on
FUNC+TRIG and dropped the track-key hold. Reviewed and replaced: it changed core's contract for
every mod (the hold), put firmware addresses into core (its 1.43 build failed), took upstream's
next version number, pinned a commit no remote had, and reformatted core's mod.json (+1465/-381
lines) beyond review. The gesture and the view check are ours, so they now live in pvbase; core
only gains what a mod cannot do itself.

**Core: core-dn1 5.4-pv1** (`ref/elekloader` branch `pv/core-menu-show`, pushed to
github.com/Dracyr/elekloader; originally on 4.0 `f0b008a`, rebased 2026-11-29 onto upstream 5.4
`ec10b58` + one commit; `scripts/fetch-refs.sh` pins it and its hash, `scripts/dist.sh` ships
its .elemod beside ours). Additive only: two exports in `menu.s`, `core_menu_show(track)` (the
menu at its root as the hold opens it, from an `ev_key` handler; -> 1 opened, 0 no entries) and
`core_menu_shown()`; the declarations in core3.h, a paragraph in README and ADAPTING.md, the
export list in tests/test_sdk.py. The hold and every 5.4 path are unchanged; it builds for 1.43
and 1.44; `5.4-pv1` sorts after 5.4 and before 5.5 (elemod.version_key), so it picks 5.4's RAM
area and cannot pass for a real 5.5. Offered upstream as is: it is docs/plans/upstream.md's
`core_menu_show` row.

**pvbase** (`mods/pvbase/pvbase.c`):

- `pv_menu_key` (`ev_key`, order 1: before pvpunch's 35 and pvperform's 38, where core's
  check sat): a FUNC+TRIG down (flags & 0xb == 3: the double-press bit 4 ignored, a repeat
  not) with the SOUND menu in the view list (`pv_sound_menu_up`: the walk above, to the
  sentinel or VIEWS_MAX = 8 views) opens the Mod Menu (`core_menu_show`, the active track) and
  takes the key; with no entries (pvbase alone) stock's combo runs. The 4.1 attempt's
  `and #3` check let a repeat through (0xb & 3 == 3).
- The close: the open menu sees keys before `ev_key` (menu.s `menu_key`) and closes on a page
  key, TRIG too, then lets it go on, so FUNC+TRIG reaches `pv_menu_key` with the menu already
  closed. `pv_menu_tick` (`ev_tick`) keeps `core_menu_shown()` of the last UI tick; set, the
  FUNC+TRIG is taken (back onto the SOUND menu, stock's SYN1 jump stopped). A human cannot press
  NO and FUNC+TRIG within one UI tick.
- `pv_hold` (`ev_hold`, order 99, last): takes every hold, so a held track key opens nothing in
  an image with pvbase; pvpunch's and pvperform's handlers still run first (pvpunch leaves FX
  mode on one). Images without pvbase (EMU_SET=remote) keep upstream's hold.
- The view list's address, the vtable and the bound are `pv_sound_view[3]` (1.44); 
  tools/keyscript.py reads them through the map (`pvbase:pv_sound_view`) to allow the TRIG
  release the SOUND menu eats: one copy of the values.

Our image behaves as the 4.1 attempt did, so its goldens (the `menukey` story, the stories
retold for `tests/_menu.keys` / `_menu-once.keys`) are the regression check: `menukey` and
`nav` replay the same (4 and 14 snaps).

Behavior the goldens taught (from the 4.1 attempt, unchanged):

- **After a mod page's NO the SOUND menu shows again** (it was under the page all along):
  one FUNC+TRIG opens the Mod Menu. Stories that reopen from there use
  `tests/_menu-once.keys`; a fresh opening uses `tests/_menu.keys` (the full chord).
- The SOUND menu's own close (NO, or stock's second FUNC+TRIG) lands on the SYN1 machine page
  (`p11-no` [D]: one starting page; from FLTR or LFO not checked [O]).
- The SOUND menu eats only the TRIG release; FUNC's release is taken (`p9`, `p10` [V]).
- pvpunch's rule 8 (punch.md): a hold in FX mode leaves FX mode (the latches playing on);
  the Mod Menu is the chord. The FX tag stays.

pvbase's SOUND-menu adapter (seqpage.md, "Open") is still the heuristic; `pv_sound_menu_up`
could make it exact [O].
