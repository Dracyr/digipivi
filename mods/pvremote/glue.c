/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvremote: the panel out of MIDI OUT (src/remote.c), for an emulator to
 * play (docs/findings/remote.md).
 *   The panel link's receive callback (a RAM pointer the stock UART8 setup
 *     writes, DN_PANEL_RX_CB) becomes ours on the first ev_tick, if it still
 *     holds the stock parser; ours passes each byte on to it (rm_rx). Its
 *     first byte takes the parser's framing (a message half through).
 *   ev_tick: the queued messages as one SysEx, through the firmware's MIDI
 *     OUT driver (it copies the buffer; the UI task may wait on it).
 *   ev_draw: REMOTE covers the screen with how to leave; MIRROR tags it.
 *   The Mod Menu > REMOTE: OFF, MIRROR or REMOTE. Never saved: a boot is OFF. */
#include "target/dn1_144.h"
#include "base/pv.h"
#include "remote/remote.h"

typedef void (*midi_send_fn)(int len, const void *buf);

static int installed, synced;
unsigned remote_taken;                  /* the callback was not the stock parser's (evidence) */
static unsigned char sysex[RM_SYSEX_MAX];

/* ---- the panel link (interrupt level) ----------------------------------- */
static void rx(int byte)
{
    if (!synced) {
        synced = 1;
        if (!*(volatile unsigned char *)DN_PANEL_WANT_HDR)
            rm_sync(*(volatile int *)DN_PANEL_LEFT);
    }
    rm_rx(byte);
}

/* ---- the tick (UI task) ------------------------------------------------- */
void remote_tick(void *ctrl)
{
    volatile unsigned *cb = (volatile unsigned *)DN_PANEL_RX_CB;
    int n;
    (void)ctrl;
    if (!installed) {
        installed = 1;
        rm_init((rm_stock_fn)DN_PANEL_PARSE);
        if (*cb != DN_PANEL_PARSE) {
            remote_taken = *cb;
            return;
        }
        *cb = (unsigned)rx;
    }
    n = rm_drain(sysex);
    if (n)
        ((midi_send_fn)DN_MIDI_SEND)(n, sysex);
}

/* ---- the screen (UI task, ev_draw; y up, 63 the top row) ----------------- */
#define BOX_X0 8
#define BOX_X1 119
#define BOX_Y0 18
#define BOX_Y1 45
#define TAG_X 82                        /* MIRROR's tag, 9 x 8, left of pvpunch's FX tag */
#define TAG_Y 55

void remote_draw(void *bmp, void *ctrl)
{
    (void)ctrl;
    if (rm_mode() == RM_MIRROR) {
        FILLRECT(bmp, TAG_X, TAG_Y, TAG_X + 8, TAG_Y + 7, 0);
        TEXTF(bmp, FONT5, TAG_X + 2, TAG_Y + 1, -1, "M");
    } else if (rm_mode() == RM_REMOTE) {
        FILLRECT(bmp, BOX_X0, BOX_Y0, BOX_X1, BOX_Y1, 0);
        fw_framerect(bmp, BOX_X0 + 1, BOX_Y0 + 1, BOX_X1 - 1, BOX_Y1 - 1, 1);
        TEXTBOX(bmp, FONT5, 64, BOX_Y0 + 16, 1, 0, "REMOTE", "REMOTE");
        TEXTBOX(bmp, FONT5, 64, BOX_Y0 + 6, 1, 0, "MIDI+BANK: BACK", "MIDI+BANK: BACK");
    }
}

/* ---- the Mod Menu entry (core_menu): a submenu of the modes -------------- */
static const struct core_menu_item mode_off = { "OFF", 0, 0, 0 };
static const struct core_menu_item mode_mirror = { "MIRROR", 0, 0, 0 };
static const struct core_menu_item mode_remote = { "REMOTE", 0, 0, 0 };
static const void *const modes[RM_MODES + 1] = { &mode_off, &mode_mirror, &mode_remote, 0 };

static void pick(void *brain, void *ev, int track, int index)
{
    (void)brain; (void)ev; (void)track;
    if (index >= 0 && index < RM_MODES)
        rm_want(index);
}

static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    core_menu_open(modes, rm_mode(), pick);
}

/* its icon in the Mod Menu's grid, 16 rows, bit 15 the left: a cable out of a box */
static const unsigned short remote_icon[16] = {
    0x0000, 0x7ff0, 0x4010, 0x5550, 0x4010, 0x5550, 0x4010, 0x7ff0,
    0x0200, 0x0200, 0x0300, 0x0080, 0x0040, 0x0040, 0x0f0e, 0x0000
};

const struct core_menu_item remote_menu = { "REMOTE", menu_open, CORE_MENU_ICON, remote_icon };
