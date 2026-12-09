/* SPDX-License-Identifier: GPL-2.0-or-later */
/* base: beside the rhythm (euclid.c) and the register (shift.c), the
 * SEQUENCER page frame (seqpage.c: each Mod Menu entry opens it on its
 * section, its keys lit first in the key-LED frame) and the Mod Menu's key. */
#include "base/pv.h"

/* ---- the Mod Menu's key (docs/findings/menukey.md) ----
 * On core-dn1 5.4-pv1: FUNC+TRIG while stock's SOUND menu (its own
 * FUNC+TRIG) is in the key dispatcher's view list opens the Mod Menu over
 * it, as if pushed on the view stack (core_menu_show); FUNC+TRIG with the
 * Mod Menu open closes it back onto the SOUND menu. Either way the key is
 * ours: stock's own second FUNC+TRIG (the SYN1 page) does not run. Core
 * keeps its hold; pv_hold takes it, last, so the hold opens nothing.
 * Elsewhere (elekloader's 5.4: the two calls are weak imports, mod.json)
 * none of this: a held track key opens the Mod Menu, as core has it. */

#define KEY_TRIG     20

/* the check's values, for tools/keyscript.py (it reads them through the map: the SOUND
 * menu eats the TRIG release, which a script then does not wait for) */
const unsigned pv_sound_view[3] = { PV_VIEW_LIST, PV_SOUND_VT, PV_VIEWS_MAX };

static unsigned char menu_was_shown;    /* core_menu_shown() at the last UI tick: pv_menu_tick's */

/* ev_tick: whether the Mod Menu is open, for the next key. The open menu sees keys before
 * ev_key (core-dn1's menu.s) and closes on a page key, TRIG too, so FUNC+TRIG reaches
 * pv_menu_key with the menu already closed: this says it was open. */
void pv_menu_tick(void *ctrl)
{
    (void)ctrl;
    if (PV_HAVE(core_menu_shown))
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
    if (!PV_HAVE(core_menu_show) || !pv_sound_menu_up())
        return 0;                       /* stock's combo: the SOUND menu opens */
    if (menu_was_shown)
        return 1;                       /* core closed the Mod Menu: back onto the SOUND menu */
    t = fw_active_track;
    return core_menu_show(t >= 0 && t < PV_SYNTH ? t : 0) != 0;   /* 0: no entries, stock's */
}

/* ev_hold, last of the mods' (order 99): a track key held alone opens nothing where
 * FUNC+TRIG opens the Mod Menu; the mods before it still take theirs (pvpunch, pvperform). */
int pv_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return PV_HAVE(core_menu_show);
}
