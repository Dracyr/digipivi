/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvbase: what the sequencer mods built on it share (src/pv.h,
 * docs/plans/split.md), beside seq-events' step fire and core-dn1's key LEDs
 * and audio-block parameters: the SEQUENCER page frame (seqpage.c: each
 * mod's Mod Menu entry opens it on its section, its keys lit first in the
 * key-LED frame), the transport, and the Mod Menu's key. */
#include "base/pv.h"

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
#define POPUP_VT     0x401c68dcu        /* 1.44: stock PTN/BANK modal popup vtable, at *view */
#define TITLE_TIMER  0x41a5b6eeu        /* 1.44: u16 UI ticks stock top-bar toast runs */
#define VIEWS_MAX    8u                 /* the list held 1-2 views in every state probed; room */
#define IN_DDR(p)    ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

#define POP_P0       2                  /* SSD1306 pages 2..5 (top-down r 18..44) */
#define POP_PN       4
#define POP_MAX_W    128

static unsigned char popup_buf[POP_MAX_W * POP_PN];
static unsigned char popup_x0, popup_x1;
static unsigned char toast_buf[128 * 2];

/* the check's values, for tools/keyscript.py (it reads them through the map: the SOUND
 * menu eats the TRIG release, which a script then does not wait for) */
const unsigned pv_sound_view[3] = { VIEW_LIST, SOUND_VT, VIEWS_MAX };

#ifndef PV_STOCK_CORE
static unsigned char menu_was_shown;    /* core_menu_shown() at the last UI tick: pv_menu_tick's */
#endif
unsigned char pv_popup;                 /* cached once per UI tick for ev_tick / ev_key_leds */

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

#ifndef PV_STOCK_CORE
/* ev_tick: whether the Mod Menu is open, for the next key. The open menu sees keys before
 * ev_key (core-dn1's menu.s) and closes on a page key, TRIG too, so FUNC+TRIG reaches
 * pv_menu_key with the menu already closed: this says it was open. */
void pv_menu_tick(void *ctrl)
{
    (void)ctrl;
    menu_was_shown = (unsigned char)(core_menu_shown() != 0);
    pv_popup = (unsigned char)pv_popup_up();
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
#endif

/* ---- stock overlays over mod pages (OS 1.44) ----
 * Stock's PTN/BANK modal popup (0x401c68dc, BANK A : SELECT PTN / SELECT BANK A..H)
 * sits at the head of VIEW_LIST (or right under FUNC's view). Checking the top 2
 * nodes keeps ev_tick cheap (~30 executed bytes). */
int pv_popup_up(void)
{
    const volatile unsigned *node = (const volatile unsigned *)VIEW_LIST;
    unsigned i;
    for (i = 0; i < 2u; i++) {
        node = (const volatile unsigned *)node[1];
        if ((unsigned)node == VIEW_LIST || !IN_DDR(node))
            return 0;
        if (IN_DDR(node[2]) && *(const volatile unsigned *)node[2] == POPUP_VT)
            return 1;
    }
    return 0;
}

/* Save stock's centered PTN/BANK popup box from bmp's framebuffer before a mod page
 * clears the screen. Box width varies (SELECT PTN vs SELECT BANK) and is read from
 * the longest white run on its top border row (r=19, page 5 bit 3). */
int pv_popup_save(void *bmp)
{
    const unsigned char *fb;
    int x, p, i = 0, best_s = 15, best_l = 0, cur_s = 0, cur_l = 0;
    if (!pv_popup_up() || !IN_DDR(bmp))
        return 0;
    fb = *(const unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!IN_DDR(fb))
        return 0;
    for (x = 0; x < 128; x++) {
        if (fb[5 + 8 * x] & 0x08u) {
            if (!cur_l)
                cur_s = x;
            cur_l++;
            if (cur_l > best_l) {
                best_l = cur_l;
                best_s = cur_s;
            }
        } else {
            cur_l = 0;
        }
    }
    if (best_l < 40) {
        popup_x0 = 1;
        popup_x1 = 0;
        return 0;
    }
    popup_x0 = (unsigned char)(best_s > 0 ? best_s - 1 : 0);
    popup_x1 = (unsigned char)(best_s + best_l < 128 ? best_s + best_l : 127);
    for (x = popup_x0; x <= popup_x1; x++)
        for (p = 0; p < POP_PN; p++)
            popup_buf[i++] = fb[(POP_P0 + p) + 8 * x];
    return 1;
}

void pv_popup_restore(void *bmp)
{
    static const unsigned char mask[POP_PN] = { 0x1fu, 0xffu, 0xffu, 0xfcu };
    unsigned char *fb;
    int x, p, i = 0;
    if (popup_x0 > popup_x1 || !IN_DDR(bmp))
        return;
    fb = *(unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!IN_DDR(fb))
        return;
    for (x = popup_x0; x <= popup_x1; x++)
        for (p = 0; p < POP_PN; p++) {
            int idx = (POP_P0 + p) + 8 * x;
            unsigned char m = mask[p];
            fb[idx] = (unsigned char)((fb[idx] & ~m) | (popup_buf[i++] & m));
        }
}

int pv_toast_up(void)
{
    return *(const volatile unsigned short *)TITLE_TIMER != 0;
}

/* Save stock's top bar (y = 54..63: page 7 all bits, page 6 bits 0..1) before a mod
 * page draws, so FUNC+YES / FUNC+NO confirmation toasts composite cleanly on top. */
int pv_toast_save(void *bmp)
{
    const unsigned char *fb;
    int x;
    if (!pv_toast_up() || pv_sound_menu_up() || !IN_DDR(bmp))
        return 0;
    fb = *(const unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!IN_DDR(fb))
        return 0;
    for (x = 0; x < 128; x++) {
        toast_buf[2 * x] = fb[6 + 8 * x];
        toast_buf[2 * x + 1] = fb[7 + 8 * x];
    }
    return 1;
}

void pv_toast_restore(void *bmp)
{
    unsigned char *fb;
    int x;
    if (!IN_DDR(bmp))
        return;
    fb = *(unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!IN_DDR(fb))
        return;
    for (x = 0; x < 128; x++) {
        fb[6 + 8 * x] = (unsigned char)((fb[6 + 8 * x] & ~0x03u) | (toast_buf[2 * x] & 0x03u));
        fb[7 + 8 * x] = toast_buf[2 * x + 1];
    }
}
