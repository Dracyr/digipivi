/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage-proto: a full-screen mod page in "overlay mode".
 * Opened by the SEQUENCER row of the SOUND menu (seqp.s) or by TRIG pressed
 * twice in a row. While open:
 *   ev_draw clears the composed frame and draws the whole page;
 *   ev_key takes every key but PLAY/STOP/RECORD: TRIG..LFO pick the section,
 *     NO closes (and its release is taken too);
 *   ev_enc takes every encoder: value[section][enc-1] += delta.
 * The stock view underneath (the SOUND menu) stays where it was.
 * Nothing is drawn and no redraw is forced before the first key event.
 * Addresses per OS come from mod.json cflags (FILLRECT_AT, TEXTF_AT,
 * TEXTBOX_AT, FONT5_AT). Slot names follow src/live.h (LP_*). */

#define KEY_PLAY_ 11
#define KEY_STOP_ 12
#define KEY_REC_  10
#define KEY_NO_   14
#define KEY_TRIG_ 20
#define KEY_LFO_  25

typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
typedef void (*textf_t)(void *bmp, const void *font, int x, int y, int maxlen, const char *fmt, ...);
/* (bmp, font, x, y, align 0 left / 1 centre / 2 right, deco, template, fmt, ...):
 * clears a box as wide as template (or a default) and draws aligned text */
typedef void (*textbox_t)(void *bmp, const void *font, int x, int y, int align, int deco,
                          const char *tmpl, const char *fmt, ...);
#define FILLRECT ((fillrect_t)FILLRECT_AT)
#define TEXTF    ((textf_t)TEXTF_AT)
#define TEXTBOX  ((textbox_t)TEXTBOX_AT)
#define FONT5    ((const void *)FONT5_AT)

static const char *const sec_name[6] = {
    "EUCLID", "GLOBAL", "SHIFT REG", "PITCH", "MUTATE", "VIEW"
};
static const char *const slot_name[6][8] = {
    {"PL1", "RO1", "PL2", "RO2", "OP", "TRO", "LEN", "ON"},
    {"DENS", "CLU1", "CLU2", "ROT", "LMOD", "OFS2", "OFS3", "OFS4"},
    {"SRC2", "LEN", "PROB", "SEED", "GATE", "-", "-", "-"},
    {"MODE", "BASE", "ROOT", "SCAL", "5THS", "RNGE", "DLTA", "RHO"},
    {"-", "-", "-", "-", "-", "-", "-", "-"},
    {"TRK", "-", "-", "-", "-", "-", "-", "-"},
};

static int open_, section, value[6][8];
static int swallow_no_release, prev_trig, keys_seen, dirty;
/* evidence counters, shown on the page's bottom row */
unsigned seqp_n_select, seqp_n_enc, seqp_last_enc, seqp_n_key;
int seqp_last_delta;
void *seqp_menu;

void seqp_open(void *menu)          /* the SOUND menu row's select */
{
    seqp_menu = menu;
    seqp_n_select++;
    open_ = 1;
    dirty = 1;
}

int seqp_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    int press = (flags & 1) && !(flags & 8);
    (void)brain;
    keys_seen = 1;
    if (!open_) {
        if (swallow_no_release && id == KEY_NO_ && !(flags & 1)) {
            swallow_no_release = 0;
            return 1;
        }
        if (!press)
            return 0;
        /* TRIG twice in a row (no FUNC, no other key between): open */
        if (id == KEY_TRIG_ && !(flags & 2)) {
            if (prev_trig) {
                prev_trig = 0; open_ = 1; dirty = 1;
                return 1;
            }
            prev_trig = 1;
            return 0;
        }
        prev_trig = 0;
        return 0;
    }
    seqp_n_key++;
    if (id == KEY_PLAY_ || id == KEY_STOP_ || id == KEY_REC_)
        return 0;
    if (press) {
        if (id == KEY_NO_) {
            open_ = 0; swallow_no_release = 1; prev_trig = 0;
        } else if (id >= KEY_TRIG_ && id <= KEY_LFO_) {
            section = id - KEY_TRIG_;
        }
        dirty = 1;
    }
    return 1;
}

int seqp_enc(void *brain, void *ev)
{
    int n = *(int *)((char *)ev + 12);
    int d = *(int *)((char *)ev + 16);
    int *v;
    (void)brain;
    if (!open_)
        return 0;
    seqp_n_enc++; seqp_last_enc = n; seqp_last_delta = d;
    if (n >= 1 && n <= 8) {
        v = &value[section][n - 1];
        *v += d;
        if (*v < 0) *v = 0;
        if (*v > 127) *v = 127;
    }
    dirty = 1;
    return 1;
}

void seqp_tick(void *ctrl)
{
    if (dirty && keys_seen) {
        *((unsigned char *)ctrl + 0x20) = 1;
        dirty = 0;
    }
}

void seqp_draw(void *bmp, void *ctrl)
{
    int i, x, yl;
    (void)ctrl;
    if (!open_)
        return;
    FILLRECT(bmp, 0, 0, 127, 63, 0);                   /* the whole frame is ours */
    FILLRECT(bmp, 0, 54, 127, 63, 1);                  /* title bar */
    FILLRECT(bmp, 1, 55, 126, 62, 0);
    TEXTF(bmp, FONT5, 3, 57, -1, "SEQ");
    TEXTBOX(bmp, FONT5, 64, 57, 1, 0, "XXXXXXXXXX", "%s", sec_name[section]);
    TEXTF(bmp, FONT5, 110, 57, -1, "%d/6", section + 1);
    for (i = 0; i < 8; i++) {
        x = 16 + 32 * (i & 3);
        yl = (i < 4) ? 44 : 24;
        TEXTBOX(bmp, FONT5, x, yl, 1, 0, "XXXXX", "%s", slot_name[section][i]);
        TEXTBOX(bmp, FONT5, x, yl - 9, 1, 0, "XXXX", "%d", value[section][i]);
    }
    for (i = 0; i < 6; i++)                            /* section tabs */
        FILLRECT(bmp, 4 + 20 * i, 0, 20 + 20 * i, 1, i == section);
    /* evidence: selects, encoder events, last encoder and delta */
    TEXTF(bmp, FONT5, 2, 4, -1, "s%u e%u E%u d%d", seqp_n_select, seqp_n_enc,
          seqp_last_enc, seqp_last_delta);
}
