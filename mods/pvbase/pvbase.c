/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvbase: what the sequencer mods built on it share (src/pv.h,
 * docs/plans/split.md), beside seq-events' step fire and core-dn1's key LEDs
 * and audio-block parameters: the SEQUENCER page frame (seqpage.c: each
 * mod's Mod Menu entry opens it on its section, its keys lit first in the
 * key-LED frame), the transport, and the Mod Menu's key. */
#include "pv.h"

int pv_playing(void)
{
    return fw_transport == 1;
}

int pv_stopped(void)
{
    return fw_transport == 0;           /* 2: paused, the playheads kept */
}

/* ---- the Mod Menu's key (docs/findings/menukey.md) ----
 * FUNC+TRIG while stock's SOUND menu (its own FUNC+TRIG) is in the key
 * dispatcher's view list opens the Mod Menu over it, as if pushed on the
 * view stack (core-dn1 5.4-pv1's core_menu_show); FUNC+TRIG with the Mod
 * Menu open closes it back onto the SOUND menu. Either way the key is ours:
 * stock's own second FUNC+TRIG (the SYN1 page) does not run. Core keeps its
 * hold; pv_hold takes it, last, so the hold opens nothing in our image. */

#define KEY_TRIG     20
#define VIEW_LIST    0x41a0a7f4u        /* 1.44: the view list's sentinel; nodes {prev, next, view} */
#define SOUND_VT     0x401a6a04u        /* 1.44: SoundSetupMenuView's vtable, at a node's view - 0x38 */
#define VIEWS_MAX    8u                 /* the list held 1-2 views in every state probed; room */

/* the check's values, for tools/keyscript.py (it reads them through the map: the SOUND
 * menu eats the TRIG release, which a script then does not wait for) */
const unsigned pv_sound_view[3] = { VIEW_LIST, SOUND_VT, VIEWS_MAX };

static unsigned char menu_was_shown;    /* core_menu_shown() at the last UI tick: pv_menu_tick's */

/* -> 1 while the SOUND menu is in the view list (a submenu or FUNC's own view may be above
 * it): the walk stops at the sentinel, or at VIEWS_MAX views (a list we do not know: no) */
int pv_sound_menu_up(void)
{
    const volatile unsigned *node = (const volatile unsigned *)VIEW_LIST;
    unsigned i;
    for (i = 0; i < VIEWS_MAX; i++) {
        node = (const volatile unsigned *)node[1];
        if ((unsigned)node == VIEW_LIST)
            return 0;
        if (*(const volatile unsigned *)(node[2] - 0x38) == SOUND_VT)
            return 1;
    }
    return 0;
}

/* ev_tick: whether the Mod Menu is open, for the next key. The open menu sees keys before
 * ev_key (core-dn1's menu.s) and closes on a page key, TRIG too, so FUNC+TRIG reaches
 * pv_menu_key with the menu already closed: this says it was open. */
void pv_menu_tick(void *ctrl)
{
    (void)ctrl;
    menu_was_shown = (unsigned char)(core_menu_shown() != 0);
}

/* ev_key, first of the mods' (order 1, before pvpunch's and pvperform's): FUNC+TRIG down */
int pv_menu_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    int t;
    (void)brain;
    if (id != KEY_TRIG || (flags & 0xb) != 3)   /* down (1), FUNC (2), not a repeat (8) */
        return 0;
    if (!pv_sound_menu_up())
        return 0;                       /* stock's combo: the SOUND menu opens */
    if (menu_was_shown)
        return 1;                       /* core closed the Mod Menu: back onto the SOUND menu */
    t = fw_active_track;
    return core_menu_show(t >= 0 && t < PV_SYNTH ? t : 0) != 0;   /* 0: no entries, stock's */
}

/* ev_hold, last of the mods' (order 99): a track key held alone opens nothing (the Mod
 * Menu is FUNC+TRIG's); the mods before it still take theirs (pvpunch, pvperform). */
int pv_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return 1;
}
