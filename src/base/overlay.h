/* SPDX-License-Identifier: GPL-2.0-or-later */
/* overlay: stock's popups over a mod's full-screen page (OS 1.44), for the
 * mods that draw one (pvpunch, pvperform). Each includes this in one file and
 * gets its own copy: a global would clash between two mods in one image. */
#ifndef PV_BASE_OVERLAY_H
#define PV_BASE_OVERLAY_H

#include "base/pv.h"

#define PV_POPUP_VT  0x401c68dcu        /* stock's PTN/BANK modal popup's vtable, at *view */
#define PV_TITLE_TIMER 0x41a5b6eeu      /* u16 UI ticks stock's top-bar toast runs */
#define PV_IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)

#define POP_P0       2                  /* SSD1306 pages 2..5 (top-down r 18..44) */
#define POP_PN       4
#define POP_MAX_W    128

static unsigned char popup_buf[POP_MAX_W * POP_PN];
static unsigned char popup_x0, popup_x1;
static unsigned char pv_popup;          /* pv_popup_up(), cached by the mod's UI tick */

/* Stock's PTN/BANK modal popup sits at the head of the view list (or right
 * under FUNC's view). Checking the top 2 nodes keeps ev_tick cheap (~30
 * executed bytes). */
static inline int pv_popup_up(void)
{
    const volatile unsigned *node = (const volatile unsigned *)PV_VIEW_LIST;
    unsigned i;
    for (i = 0; i < 2u; i++) {
        node = (const volatile unsigned *)node[1];
        if ((unsigned)node == PV_VIEW_LIST || !PV_IN_DDR(node))
            return 0;
        if (PV_IN_DDR(node[2]) && *(const volatile unsigned *)node[2] == PV_POPUP_VT)
            return 1;
    }
    return 0;
}

/* Save stock's centered PTN/BANK popup box from bmp's framebuffer before a mod page
 * clears the screen. Box width varies (SELECT PTN vs SELECT BANK) and is read from
 * the longest white run on its top border row (r=19, page 5 bit 3). -> 1 saved */
static inline int pv_popup_save(void *bmp)
{
    const unsigned char *fb;
    int x, p, i = 0, best_s = 15, best_l = 0, cur_s = 0, cur_l = 0;
    if (!pv_popup_up() || !PV_IN_DDR(bmp))
        return 0;
    fb = *(const unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!PV_IN_DDR(fb))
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

/* composite the saved popup box back onto bmp */
static inline void pv_popup_restore(void *bmp)
{
    static const unsigned char mask[POP_PN] = { 0x1fu, 0xffu, 0xffu, 0xfcu };
    unsigned char *fb;
    int x, p, i = 0;
    if (popup_x0 > popup_x1 || !PV_IN_DDR(bmp))
        return;
    fb = *(unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!PV_IN_DDR(fb))
        return;
    for (x = popup_x0; x <= popup_x1; x++)
        for (p = 0; p < POP_PN; p++) {
            int idx = (POP_P0 + p) + 8 * x;
            unsigned char m = mask[p];
            fb[idx] = (unsigned char)((fb[idx] & ~m) | (popup_buf[i++] & m));
        }
}

/* stock's top-bar toast timer is nonzero */
static inline int pv_toast_up(void)
{
    return *(const volatile unsigned short *)PV_TITLE_TIMER != 0;
}

/* stock's top bar (y 54..63: page 7 all bits, page 6 bits 0..1), so FUNC+YES /
 * FUNC+NO confirmation toasts composite cleanly over a mod page */
static inline unsigned char *pv_toast_buf(void)
{
    static unsigned char buf[128 * 2];
    return buf;
}

/* save it from bmp if a toast is up; -> 1 saved */
static inline int pv_toast_save(void *bmp)
{
    const unsigned char *fb;
    unsigned char *b = pv_toast_buf();
    int x;
    if (!pv_toast_up() || pv_sound_menu_up() || !PV_IN_DDR(bmp))
        return 0;
    fb = *(const unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!PV_IN_DDR(fb))
        return 0;
    for (x = 0; x < 128; x++) {
        b[2 * x] = fb[6 + 8 * x];
        b[2 * x + 1] = fb[7 + 8 * x];
    }
    return 1;
}

static inline void pv_toast_restore(void *bmp)
{
    const unsigned char *b = pv_toast_buf();
    unsigned char *fb;
    int x;
    if (!PV_IN_DDR(bmp))
        return;
    fb = *(unsigned char *const *)((const unsigned char *)bmp + 0x10);
    if (!PV_IN_DDR(fb))
        return;
    for (x = 0; x < 128; x++) {
        fb[6 + 8 * x] = (unsigned char)((fb[6 + 8 * x] & ~0x03u) | (b[2 * x] & 0x03u));
        fb[7 + 8 * x] = b[2 * x + 1];
    }
}

#endif /* PV_BASE_OVERLAY_H */
