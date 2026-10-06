/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: the SEQUENCER page's frame, a full-screen page in "overlay mode".
 * The page knows nothing about how it is opened: adapters (pvbase.c's Mod
 * Menu, trigkey.c) only call seqpage_open(); nor about its sections: each is
 * a descriptor other mods put in the table pv_sections (src/pv.h struct
 * pv_section; pveuclid, pvturing), found by its page key; a key no mod fills
 * shows an empty section, MUTATE (AMP) a placeholder.
 * While open:
 *   ev_draw clears the composed frame and draws the title bar, the
 *     section's own drawing and its slots (name over value);
 *   ev_key offers each key to the section first; then takes only the
 *     page's keys: TRIG..LFO pick the section (its key again: its again()),
 *     NO closes (and its release is taken too), the encoder pushes A-H:
 *     held, their turns go 4x as fast (push/let go: the section's push()).
 *     PLAY/STOP/RECORD, FUNC (a modifier), PAGE (the sequencer's trig page:
 *     the trig LEDs show it) and T1-T4 go to the firmware with the page
 *     open (a track key selects the track: the page follows it, seqp_tick
 *     redraws on a change of the active track). Any other key, and any key
 *     with FUNC held, closes the page and goes to the firmware: KEYBOARD,
 *     GLOBAL, the menus work at the first press;
 *   ev_enc takes every encoder: the section's turn(), then its add() on
 *     the slot.
 * The stock view underneath (the SOUND menu) stays where it was.
 * Nothing is drawn and no redraw is forced before the first key event.
 * Addresses per OS come from mod.json cflags (FILLRECT_AT, TEXTF_AT,
 * TEXTBOX_AT, FONT5_AT). */

#include "pv.h"
#include "dn1_144.h"

#ifndef ACTIVE_TRACK_AT
#error ACTIVE_TRACK_AT (s32 active track 0..7) comes from mod.json
#endif

#define KEY_PLAY_ 11
#define KEY_STOP_ 12
#define KEY_REC_  10
#define KEY_PAGE_ 19
#define KEY_TRIG_ 20
#define KEY_LFO_  25
#define KEY_T1_   42
#define KEY_T4_   45
#define KEY_ENC_A_ 46                   /* encoder pushes A..H = 46..53 */
#define KEY_ENC_H_ 53
#define ENC_FAST  4                     /* steps per detent with the encoder pushed */

const char *const pv_pc[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

/* MUTATE: a placeholder (the page's own 0..127), in pv_sections at order 99 */
static int mut_value[8];
static const struct pv_slot mut_slot[8] = {
    {"-", 0, 0, 0, PV_F_NUM, 0, 0, 0}, {"-", 0, 1, 0, PV_F_NUM, 0, 0, 0},
    {"-", 0, 2, 0, PV_F_NUM, 0, 0, 0}, {"-", 0, 3, 0, PV_F_NUM, 0, 0, 0},
    {"-", 0, 4, 0, PV_F_NUM, 0, 0, 0}, {"-", 0, 5, 0, PV_F_NUM, 0, 0, 0},
    {"-", 0, 6, 0, PV_F_NUM, 0, 0, 0}, {"-", 0, 7, 0, PV_F_NUM, 0, 0, 0},
};
static int mut_get(const struct pv_slot *b) { return mut_value[b->param]; }
static int mut_applies(const struct pv_slot *b) { (void)b; return 1; }
static void mut_add(const struct pv_slot *b, int steps)
{
    int v = mut_value[b->param] + steps;
    mut_value[b->param] = v < 0 ? 0 : v > 127 ? 127 : v;
}
const struct pv_section pv_sec_mutate = {
    .name = "MUTATE", .slot = mut_slot, .rows = 2,
    .get = mut_get, .add = mut_add, .applies = mut_applies, .page = 4,
};

/* a key no installed mod fills */
static void none_draw(void *bmp)
{
    TEXTBOX(bmp, FONT5, 64, 22, 1, 0, "XXXXXXXXXXXXXXXXXXXX", "NOT INSTALLED");
}
static const struct pv_section sec_none[PV_SECTIONS] = {
    {.name = "EUCLID", .draw = none_draw}, {.name = "SHIFT REG", .draw = none_draw},
    {.name = "QUANTIZER", .draw = none_draw}, {.name = "PART", .draw = none_draw},
    {.name = "MUTATE", .draw = none_draw}, {.name = "VIEW", .draw = none_draw},
};

/* the section of page key k: the first in pv_sections with it */
static const struct pv_section *sec_of(int k)
{
    const struct pv_section *const *e;
    for (e = pv_sections; *e; e++)
        if ((*e)->page == k)
            return *e;
    return &sec_none[k];
}

static int open_, section, acc[8];
static int swallow_no_release, keys_seen, dirty;
static unsigned char enc_held[8];       /* encoder pushes held */
static unsigned char enc_turned[8];     /* turned since its push (a push without a turn: a tap) */
static unsigned char enc_func[8];       /* FUNC was held at its push */
static unsigned char enc_sec[8];        /* the section it was pushed on (gets the let-go) */
int pv_func_held;                       /* FUNC is down (its key goes to the firmware) */

void pv_redraw(void)
{
    dirty = 1;
}

int pv_track(void)
{
    int t = *(volatile int *)ACTIVE_TRACK_AT;
    return (t >= 0 && t < 4) ? t : 0;      /* synth tracks only */
}

void seqpage_open(int sec)
{
    if (sec >= 0 && sec < PV_SECTIONS)
        section = sec;
    open_ = 1;
    dirty = 1;
    keys_seen = 1;          /* opened by a user action: redraws may start */
}

void seqpage_close(void)
{
    int i;
    open_ = 0;
    dirty = 1;
    for (i = 0; i < 8; i++)
        enc_held[i] = 0;
    for (i = 0; i < PV_SECTIONS; i++)
        if (sec_of(i)->close)
            sec_of(i)->close();
}

int seqpage_is_open(void)
{
    return open_;
}

int seqp_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    int press = (flags & 1) && !(flags & 8);
    const struct pv_section *sec = sec_of(section);
    (void)brain;
    keys_seen = 1;
    if (id == PV_KEY_FUNC && !(flags & 8))
        pv_func_held = flags & 1;       /* open or not: a release is never missed */
    if (!open_) {
        if (swallow_no_release && id == PV_KEY_NO && !(flags & 1)) {
            swallow_no_release = 0;     /* the closing NO's release */
            return 1;
        }
        return 0;
    }
    if (sec->key && sec->key(id, flags))
        return 1;
    if (id == KEY_PLAY_ || id == KEY_STOP_ || id == KEY_REC_ || id == PV_KEY_FUNC || id == KEY_PAGE_)
        return 0;
    if (id >= KEY_T1_ && id <= KEY_T4_) {
        dirty = 1;
        return 0;                       /* stock selects the track */
    }
    if (id >= KEY_ENC_A_ && id <= KEY_ENC_H_) {   /* ours: no stock pop-up, no page change */
        if (!(flags & 8)) {                     /* not a key repeat */
            int n = id - KEY_ENC_A_;
            enc_held[n] = (unsigned char)(flags & 1);
            if (flags & 1) {
                enc_turned[n] = 0;
                enc_func[n] = (unsigned char)(pv_func_held || (flags & 2));
                enc_sec[n] = (unsigned char)section;
            }
            sec = sec_of(enc_sec[n]);
            if (sec->push)
                sec->push(n, flags & 1, enc_func[n], !enc_turned[n]);
            dirty = 1;
        }
        return 1;
    }
    if ((flags & 2) || !(id == PV_KEY_NO || (id >= KEY_TRIG_ && id <= KEY_LFO_))) {
        if (press)                      /* not ours: stock's, at the first press */
            seqpage_close();
        return 0;
    }
    if (press) {
        if (id == PV_KEY_NO) {
            seqpage_close();
            swallow_no_release = 1;
        } else {
            if (id - KEY_TRIG_ == section && sec->again)
                sec->again();
            section = id - KEY_TRIG_;   /* a section opens on its last sub-page */
        }
        dirty = 1;
    }
    return 1;
}

/* The key-LED frame (le.s le_view_leds), before the stock views: while the
 * page is open, its section's key lit and the other five section keys off,
 * so the stock page underneath cannot light them (the first setter wins). */
typedef void (*ledset_fn)(void *, int, int, int);

void seqp_leds(void *mgr)
{
    int i;
    if (!open_ || (unsigned)mgr < 0x40000000u || (unsigned)mgr >= 0x48000000u)
        return;
    for (i = 0; i < PV_SECTIONS; i++)
        ((ledset_fn)DN_LED_SET)(mgr, DN_LED_PAGEKEY + i, i == section ? DN_LED_MODE_ON : DN_LED_MODE_OFF,
                                i == section ? DN_LED_RED : DN_LED_OFF);   /* stock: red */
}

int seqp_enc(void *brain, void *ev)
{
    int n = *(int *)((char *)ev + 12);
    int d = *(int *)((char *)ev + 16);
    const struct pv_section *sec = sec_of(section);
    (void)brain;
    if (!open_)
        return 0;
    if (sec->turn && sec->turn(n)) {
        acc[n >= 1 && n <= 8 ? n - 1 : 0] = 0;
        dirty = 1;
        return 1;
    }
    if (n >= 1 && n <= 8) {
        /* digiemu sends 4 counts per detent: one step per 4 counts */
        acc[n - 1] += d;
        d = acc[n - 1] / 4;
        acc[n - 1] -= 4 * d;
        if (d) {
            if (sec->slot)
                sec->add(&sec->slot[n - 1], enc_held[n - 1] ? d * ENC_FAST : d);   /* pushed: faster */
            enc_turned[n - 1] = 1;
        }
    }
    dirty = 1;
    return 1;
}

void seqp_tick(void *ctrl)
{
    static int shown = -1;              /* the track the page last showed */
    static unsigned shown_step;         /* the step and loop drawn */
    int i;
    if (open_ && pv_track() != shown) {
        shown = pv_track();
        dirty = 1;
    }
    for (i = 0; i < PV_SECTIONS; i++)
        if (sec_of(i)->tick && sec_of(i)->tick(open_ && i == section))
            dirty = 1;
    if (open_ && sec_of(section)->per_step) {
        const struct live_clock *ck = &pv_clocks[pv_track()];
        unsigned at = pv_playing() ? ck->last ^ ck->parity << 8 : ~0u;
        if (at != shown_step) {         /* a step played: redraw (only while open) */
            shown_step = at;
            dirty = 1;
        }
    }
    if (dirty && keys_seen) {
        *((unsigned char *)ctrl + 0x20) = 1;
        dirty = 0;
    }
}

/* CLUS: a slider 25 x 9 from y up, centred on x: the bars at its ends
 * (start-cluster left, end-cluster right) taller than the middle's
 * (Euclid), a line between, and the knob at v (0..256). */
static void draw_clus(void *bmp, int x, int y, int v)
{
    int k = x - 9 + (v < 0 ? 0 : v > 256 ? 256 : v) * 18 / 256;
    FILLRECT(bmp, x - 12, y, x - 12, y + 8, 1);
    FILLRECT(bmp, x + 12, y, x + 12, y + 8, 1);
    FILLRECT(bmp, x, y + 2, x, y + 6, 1);
    FILLRECT(bmp, x - 12, y + 4, x + 12, y + 4, 1);
    FILLRECT(bmp, k - 1, y + 1, k + 1, y + 7, 1);
}

/* An on/off switch as the stock pages draw one (FLT.T, PORT; read from a
 * stock screen): a rounded pill 17 x 9, x0 = x - 8, from y up (y grows up);
 * a round knob left (off) or right (on), and on, a bar filling the pill
 * left of the knob. */
static void draw_switch(void *bmp, int x, int y, int on)
{
    int x0 = x - 8, k = on ? x0 + 10 : x0 + 2;
    FILLRECT(bmp, x0 + 2, y, x0 + 14, y, 1);           /* the pill: bottom, top */
    FILLRECT(bmp, x0 + 2, y + 8, x0 + 14, y + 8, 1);
    FILLRECT(bmp, x0 + 1, y + 1, x0 + 1, y + 1, 1);    /* its rounded corners */
    FILLRECT(bmp, x0 + 15, y + 1, x0 + 15, y + 1, 1);
    FILLRECT(bmp, x0 + 1, y + 7, x0 + 1, y + 7, 1);
    FILLRECT(bmp, x0 + 15, y + 7, x0 + 15, y + 7, 1);
    FILLRECT(bmp, x0, y + 2, x0, y + 6, 1);            /* its sides */
    FILLRECT(bmp, x0 + 16, y + 2, x0 + 16, y + 6, 1);
    FILLRECT(bmp, k + 1, y + 2, k + 3, y + 6, 1);      /* the knob, round */
    FILLRECT(bmp, k, y + 3, k + 4, y + 5, 1);
    if (on) {                                          /* the bar, rounded alike */
        FILLRECT(bmp, x0 + 3, y + 2, x0 + 9, y + 6, 1);
        FILLRECT(bmp, x0 + 2, y + 3, x0 + 8, y + 5, 1);
    }
}

/* a slot: its name (yl) over its value */
static void draw_slot(void *bmp, const struct pv_section *sec, const struct pv_slot *b, int x, int yl)
{
    const char *l = sec->label ? sec->label(b) : 0;
    int v = sec->get(b);
    TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXXX", "%s", l ? l : b->name);
    if (!sec->applies(b))
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "-");
    else if (b->fmt == PV_F_TEXT)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%s", b->text[v < 0 ? 0 : v >= b->ntext ? b->ntext - 1 : v]);
    else if (b->fmt == PV_F_NOTE)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%s%d", pv_pc[v % 12], v / 12);
    else if (b->fmt == PV_F_SWITCH)
        draw_switch(bmp, x, yl - 11, v);    /* clear of the name above */
    else if (b->fmt == PV_F_CLUS)
        draw_clus(bmp, x, yl - 11, v);
    else if (b->fmt == PV_F_FRAC)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d/%d", v >> 8, v & 0xff);
    else if (b->fmt == PV_F_SIGNED && v > 0)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "+%d", v);
    else
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d", v);
}

void seqp_draw(void *bmp, void *ctrl)
{
    const struct pv_section *sec = sec_of(section);
    int i;
    (void)ctrl;
    if (!open_)
        return;
    FILLRECT(bmp, 0, 0, 127, 63, 0);                   /* the whole frame is ours */
    FILLRECT(bmp, 0, 54, 127, 63, 1);                  /* title bar */
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    TEXTF(bmp, FONT5, 3, 57, -1, "T%d", pv_track() + 1);
    if (sec->title)
        sec->title(bmp);
    else
        TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "%s", sec->name);
    TEXTF(bmp, FONT5, 110, 57, -1, "%d/%d", section + 1, PV_SECTIONS);
    if (sec->draw)
        sec->draw(bmp);
    for (i = 0; sec->slot && i < 4 * sec->rows; i++)
        draw_slot(bmp, sec, &sec->slot[i], 16 + 32 * (i & 3), i < 4 ? 44 : 24);
}
