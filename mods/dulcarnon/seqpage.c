/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage: the SEQUENCER page's frame, a full-screen page in "overlay mode".
 * The page knows nothing about how it is opened: the Mod Menu entries only
 * call seqpage_open(); nor about its sections: each is a descriptor in
 * pv_sections (src/pv.h struct pv_section; sec_euclid.c, sec_turing.c),
 * found by its page key. A page key no section fills is the stock page's
 * (it closes the page, as any stock key).
 * While open:
 *   ev_draw clears the composed frame and draws the top (the track, the
 *     section's title on a white bar), the
 *     section's own drawing and its slots (name over value);
 *   ev_key offers each key to the section first; then takes only the
 *     page's keys: TRIG..LFO pick the section (its key again: its again()),
 *     NO closes (and its release is taken too), the encoder pushes A-H:
 *     held, their turns go 4x as fast (push/let go: the section's push()).
 *     PLAY/STOP/RECORD, FUNC (a modifier), PAGE (the sequencer's trig page:
 *     the trig LEDs show it), the trig keys (placing trigs in grid
 *     recording) and T1-T4 go to the firmware with the page open (a track
 *     key selects the track: the page follows it, seqp_tick redraws on a
 *     change of the active track). Any other key, and any key but an
 *     encoder push with FUNC held, closes the page and goes to the
 *     firmware: KEYBOARD, GLOBAL, TEMPO, PTN, the menus, FUNC+PAGE (the
 *     length) work at the first press (a stock popup would draw under the
 *     page: tests/golden/nav.keys);
 *   ev_enc takes every encoder: the section's turn(), then its add() on
 *     the slot, and the slot's full name and value replace the title for
 *     PV_POPUP_TICKS, as stock shows a turned parameter (its section's
 *     full(); docs/findings/seqpage.md, "The parameter popup").
 * The stock view underneath (the SOUND menu) stays where it was.
 * Nothing is drawn and no redraw is forced before the first key event.
 * The firmware's drawing, fonts and active track are core-dn1's exports
 * (src/pv.h). */

#include "base/pv.h"
#include "base/assert.h"
#include "target/dn1_144.h"

#define FONT_MSG ((const void *)fw_font_title)   /* stock's top-bar message font */

#define KEY_PLAY_ 11
#define KEY_STOP_ 12
#define KEY_REC_  10
#define KEY_PAGE_ 19
#define KEY_STEP1_ 26                   /* trig keys 1..16 = 26..41 */
#define KEY_STEP16_ 41
#define KEY_TRIG_ 20
#define KEY_LFO_  25
#define KEY_T1_   42
#define KEY_T4_   45
#define KEY_ENC_A_ 46                   /* encoder pushes A..H = 46..53 */
#define KEY_ENC_H_ 53
#define ENC_FAST  4                     /* steps per detent with the encoder pushed */

const char *const pv_pc[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

extern const struct pv_section sec_euclid, sec_part, sec_shift;

const struct pv_section *const pv_sections[] = { &sec_euclid, &sec_part, &sec_shift, 0 };

/* the section of page key k: the first in pv_sections with it, or 0 */
static const struct pv_section *sec_of(int k)
{
    const struct pv_section *const *e;
    for (e = pv_sections; *e; e++)
        if ((*e)->page == k)
            return *e;
    return 0;
}

/* an installed section's key: k if k has one, else the first, else -1 */
static int installed(int k)
{
    int i;
    if (k >= 0 && k < PV_SECTIONS && sec_of(k))
        return k;
    for (i = 0; i < PV_SECTIONS; i++)
        if (sec_of(i))
            return i;
    return -1;
}

static int open_, section, acc[8];
static int popup_ticks;                 /* ticks left showing the popup; 0 none */
static int popup_slot;                  /* the slot it shows, 0..7, of the section open */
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

static void acc_reset(void)
{
    int i;
    for (i = 0; i < 8; i++)
        acc[i] = 0;
}

void seqpage_open(int sec)
{
    sec = installed(sec);
    if (sec < 0)
        return;                         /* nothing installed to show */
    section = sec;
    open_ = 1;
    dirty = 1;
    acc_reset();
    keys_seen = 1;          /* opened by a user action: redraws may start */
}

void seqpage_close(void)
{
    int i;
    open_ = 0;
    dirty = 1;
    popup_ticks = 0;
    acc_reset();
    for (i = 0; i < 8; i++)
        enc_held[i] = 0;
    for (i = 0; i < PV_SECTIONS; i++) {
        const struct pv_section *sec = sec_of(i);
        if (sec && sec->close)
            sec->close();
    }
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
    if ((flags & 2) && id != PV_KEY_FUNC && !(id >= KEY_ENC_A_ && id <= KEY_ENC_H_)) {
        if (press)                      /* FUNC + a key: stock's, the page closed (FUNC+PAGE: length) */
            seqpage_close();
        return 0;
    }
    if (id == KEY_PLAY_ || id == KEY_STOP_ || id == KEY_REC_ || id == PV_KEY_FUNC || id == KEY_PAGE_
        || (id >= KEY_STEP1_ && id <= KEY_STEP16_))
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
            if (sec && sec->push)
                sec->push(n, flags & 1, enc_func[n], !enc_turned[n]);
            dirty = 1;
        }
        return 1;
    }
    if ((flags & 2) || !(id == PV_KEY_NO || (id >= KEY_TRIG_ && id <= KEY_LFO_ && sec_of(id - KEY_TRIG_)))) {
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
            popup_ticks = 0;            /* the title of the section shown */
            acc_reset();
        }
        dirty = 1;
    }
    return 1;
}

/* The key-LED frame (core-dn1's ev_key_leds), before the stock views: while
 * the page is open, its section keys show what the page holds: the open
 * section's green, the other installed ones blue, a key no mod fills dark
 * (the stock page underneath cannot light them: the first setter wins). */
typedef void (*ledset_fn)(void *, int, int, int);

void seqp_leds(void *mgr)
{
    int i;
    if (!open_ || (unsigned)mgr < 0x40000000u || (unsigned)mgr >= 0x48000000u)
        return;
    for (i = 0; i < PV_SECTIONS; i++) {
        int c = i == section ? DN_LED_GREEN : sec_of(i) ? DN_LED_BLUE : DN_LED_OFF;
        ((ledset_fn)DN_LED_SET)(mgr, DN_LED_PAGEKEY + i, c == DN_LED_OFF ? DN_LED_MODE_OFF : DN_LED_MODE_ON, c);
    }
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
        const struct pv_slot *b = sec->slot ? &sec->slot[n - 1] : 0;
        int c = (b && b->step) ? b->step
                : (b && (b->fmt == PV_F_TEXT || b->fmt == PV_F_SWITCH)) ? PV_ENC_DISCRETE : PV_ENC_STEP;
        acc[n - 1] += d;
        d = acc[n - 1] / c;
        acc[n - 1] -= c * d;
        if (d) {
            if (b) {
                sec->add(b, enc_held[n - 1] ? d * ENC_FAST : d);        /* pushed: faster */
                if (sec->full && sec->applies(b)) {
                    popup_slot = n - 1;
                    popup_ticks = PV_POPUP_TICKS;
                }
            }
            enc_turned[n - 1] = 1;
        }
    }
    dirty = 1;
    return 1;
}

void seqp_tick(void *ctrl)
{
    static int shown1;                  /* the track the page last showed + 1; 0 none */
    static unsigned shown_step;         /* the step and loop drawn */
    const struct pv_section *sec;
    int i;
    if (open_ && pv_track() + 1 != shown1) {
        shown1 = pv_track() + 1;
        popup_ticks = 0;                /* another track's value: not the one turned */
        dirty = 1;
    }
    if (popup_ticks && !--popup_ticks)
        dirty = 1;                      /* the title again */
    for (i = 0; i < PV_SECTIONS; i++) {
        const struct pv_section *sec = sec_of(i);
        if (sec && sec->tick && sec->tick(open_ && i == section))
            dirty = 1;
    }
    sec = open_ ? sec_of(section) : 0;
    if (sec && sec->per_step) {
        const struct live_clock *ck = &PV_CLOCKS[pv_track()];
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
 * (Euclid), a line between, and the knob at v (0..256); mark >= 0: a hollow
 * knob there too (the value v is offset from). */
static int clus_x(int x, int v)
{
    return x - 9 + (v < 0 ? 0 : v > 256 ? 256 : v) * 18 / 256;
}

static void draw_clus(void *bmp, int x, int y, int v, int mark)
{
    int k = clus_x(x, v), m = clus_x(x, mark);
    FILLRECT(bmp, x - 12, y, x - 12, y + 8, 1);
    FILLRECT(bmp, x + 12, y, x + 12, y + 8, 1);
    FILLRECT(bmp, x, y + 2, x, y + 6, 1);
    FILLRECT(bmp, x - 12, y + 4, x + 12, y + 4, 1);
    if (mark >= 0 && m != k) {          /* the value it is offset from: a hollow knob */
        FILLRECT(bmp, m - 1, y + 1, m + 1, y + 7, 1);
        FILLRECT(bmp, m, y + 2, m, y + 6, 0);
    }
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
    int v;
    if (b->fmt == PV_F_DRAWN)
        return;                         /* the section's draw() has the cell */
    v = sec->get(b);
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
        draw_clus(bmp, x, yl - 11, v, -1);
    else if (b->fmt == PV_F_CLUS2)
        draw_clus(bmp, x, yl - 11, v & 0x1ff, v >> 9);
    else if (b->fmt == PV_F_LEN)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXXX", "%s%d(%d)", v >> 8 > 0 ? "+" : "", v >> 8, v & 0xff);
    else if (b->fmt == PV_F_FRAC)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d/%d", v >> 8, v & 0xff);
    else if (b->fmt == PV_F_SIGNED && v > 0)
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "+%d", v);
    else
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXXX", "%d", v);
}

/* The parameter popup in the title's place, white text (the frame inverts the
 * bar after it): stock's look and font, "Density=5/16". One call: every
 * format takes (name, n, s1, i1, s2, i2), as many as it reads. -> 0 if the
 * section has none for the slot (the title is drawn). */
static int draw_popup(void *bmp, const struct pv_section *sec, const struct pv_slot *b)
{
    static const char *const sub[5] = { "", " 1", " 2", " 3", " 4" };
    int fmt = b->fmt, v = sec->get(b), n = 0, i1 = v, i2 = 0, c;
    const char *name = sec->full(b, &fmt, &v, &n), *f = "%s%s=%s%d", *s1 = "", *s2 = "";
    if (!name)
        return 0;
    i1 = v;
    PV_ASSERT(fmt != PV_F_TEXT || b->text);
    if (fmt == PV_F_SIGNED) {
        s1 = v > 0 ? "+" : "";
    } else if (fmt == PV_F_TEXT || fmt == PV_F_SWITCH) {
        f = "%s%s=%s";
        s1 = fmt == PV_F_SWITCH ? (v ? "ON" : "OFF") : b->text[v < 0 ? 0 : v >= b->ntext ? b->ntext - 1 : v];
        if (fmt == PV_F_TEXT && sec->value && sec->value(b, v))
            s1 = sec->value(b, v);
    } else if (fmt == PV_F_NOTE) {
        s1 = pv_pc[v % 12];
        i1 = v / 12;
    } else if (fmt == PV_F_FRAC) {
        f = "%s%s=%s%d/%s%d";
        i1 = v >> 8;
        i2 = v & 0xff;
    } else if (fmt == PV_F_CLUS || fmt == PV_F_CLUS2) {     /* Euclid, or how far to a cluster */
        c = fmt == PV_F_CLUS2 ? v & 0x1ff : v;
        f = c == GEN_ONE / 2 ? "%s%s=Euclid" : "%s%s=%s%d%%";
        s1 = c < GEN_ONE / 2 ? (n ? "S" : "Start ") : (n ? "E" : "End ");  /* a split's: S18%, to fit */
        i1 = (c < GEN_ONE / 2 ? GEN_ONE / 2 - c : c - GEN_ONE / 2) * 100 / (GEN_ONE / 2);
    } else if (fmt == PV_F_LEN) {      /* its length, the change (+8) */
        f = "%s%s=%s%d (%s%d)";
        i1 = v & 0xff;
        i2 = v >> 8;
        s2 = i2 > 0 ? "+" : "";
    }
    TEXTF(bmp, FONT_MSG, 19, 56, -1, f, name, sub[n < 0 || n > 4 ? 0 : n], s1, i1, s2, i2);
    return 1;
}

void seqp_draw(void *bmp, void *ctrl)
{
    const struct pv_section *sec = sec_of(section);   /* open: always an installed one */
    int i;
    (void)ctrl;
    if (!open_)
        return;
    FILLRECT(bmp, 0, 0, 127, 63, 0);                   /* the whole frame is ours */
    /* the top, rows 55-63 (PV's frame): the track in a rounded box (x 0-13), and
     * the section's title black on a white bar (x 16-127, its right end rounded) */
    FILLRECT(bmp, 1, 63, 12, 63, 1);
    FILLRECT(bmp, 1, 55, 12, 55, 1);
    FILLRECT(bmp, 0, 56, 0, 62, 1);
    FILLRECT(bmp, 13, 56, 13, 62, 1);
    TEXTF(bmp, FONT5, 3, 57, -1, "T%d", pv_track() + 1);
    if (popup_ticks && sec->full && draw_popup(bmp, sec, &sec->slot[popup_slot]))
        ;
    else if (sec->title)
        sec->title(bmp);
    else
        TEXTBOX(bmp, FONT5, PV_TITLE_X, 57, 1, 0, "XXXXXXXXXX", "%s", sec->name);
    FILLRECT(bmp, 16, 55, 127, 63, -1);                /* white text on black, inverted */
    FILLRECT(bmp, 127, 63, 127, 63, 0);                /* the right end rounded, */
    FILLRECT(bmp, 127, 55, 127, 55, 0);
    FILLRECT(bmp, 15, 63, 15, 63, 1);                  /* the top and bottom rows from x 15 */
    FILLRECT(bmp, 15, 55, 15, 55, 1);
    if (sec->draw)
        sec->draw(bmp);
    for (i = 0; sec->slot && i < 4 * sec->rows; i++)
        draw_slot(bmp, sec, &sec->slot[i], 16 + 32 * (i & 3), i < 4 ? 44 : 24);
}
