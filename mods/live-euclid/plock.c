/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live-euclid on core-dn1 2.2 (LE_CORE22): DENS, CLU and PART (the part
 * heard) as stock parameters (docs/findings/plocks.md).
 *
 * Three parameter slots (core_params, ids 182-184) on one mod page
 * (core_pages, idx 27, after AMP's second page: AMP 3/3), knobs A-C. Each
 * id edits a Sound parameter slot that no synth-track parameter uses and
 * that every factory kit holds at 0 (plock_snd below), so its value lives
 * in the kit (per pattern), is saved with it, and is p-locked, copied and
 * pasted by the stock UI. The value is an offset from the SEQUENCER page's
 * value of its target (src/live.h, LIVE_KN; PART: 1-4 = hear that part):
 * 0 = no change.
 *
 * le_plock_tick (UI task, ev_tick) reads, per synth track, the kit's value
 * of each slot (sound_struct + 0x14 + 2*slot, s16 8.8) and the pattern's
 * lock column (pattern_t + 0x1e80 + t*10319 + step*160 + slot*2, s16, -1 =
 * none) and hands them to the engine, which rebuilds only on a change.
 * Only gated tracks (ON) are read, and a column costs a compare per step,
 * so an idle UI tick stays cheap (the settle of a first boot, and the
 * Digitone's own UI, wait on idle ticks). */
#include "dn1_144.h"
#include "live.h"
#include "plock.h"

#ifndef EMPTYSTR_AT
#error EMPTYSTR_AT (the firmware's empty string) comes from mod.json
#endif

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)
#define SND_PARAMS 0x14                 /* sound_struct: s16 parameter slots 0-78 */

/* k -> the Sound parameter slot that holds it. A table, so a later build can
 * move a slot or give each k another target (live_set_target) per track. */
const unsigned char plock_snd[LIVE_KN] = { PLOCK_SLOT_A, PLOCK_SLOT_B, PLOCK_SLOT_C };
unsigned plock_ticks, plock_bad;        /* evidence */

static int s16_at(const unsigned char *p)      /* unaligned, big-endian */
{
    return (short)(p[0] << 8 | p[1]);
}

static int active_track(void)
{
    int t = *(volatile int *)ACTIVE_TRACK_AT;
    return t >= 0 && t < 4 ? t : 0;
}

void le_plock_tick(void)
{
    const unsigned char *proj = *(const unsigned char **)PROJECT_PP_AT;
    const unsigned char *pat = *(const unsigned char **)PATDATA_PP_AT;
    int t, k, s;
    if (!IN_DDR(proj) || !IN_DDR(pat)) {
        plock_bad++;
        return;
    }
    plock_ticks++;
    for (t = 0; t < 4; t++) {
        struct live_track *tr = &live_tracks[t];
        const unsigned char *snd, *locks;
        if (!tr->p[LP_ON])
            continue;                   /* only a gated track's values matter */
        snd = *(const unsigned char *const *)
            (proj + DN_PROJ_KITACTIVE_OFF + DN_KIT_SOUND0_OFF + DN_SOUND_OBJ_SIZE * t + DN_OBJ_DATA_OFF);
        locks = pat + DN_PATDATA_PLOCKS_OFF + DN_PLOCK_TRACK_STRIDE * t;
        for (k = 0; k < LIVE_KN; k++) {
            const unsigned char *col = locks + 2 * plock_snd[k];
            const signed char *have = tr->lock[k];
            if (IN_DDR(snd))
                live_set_offset(t, k, s16_at(snd + SND_PARAMS + 2 * plock_snd[k]) >> 8);
            for (s = 0; s < 64; s++, col += 160) {
                /* -1 (none) reads 0xff 0xff = LIVE_NOLOCK's byte in our column only
                 * when equal: compare the whole value, call only on a change */
                int v = col[0] == 0xff && col[1] == 0xff ? LIVE_NOLOCK : (signed char)col[0];
                if (v != have[s])
                    live_set_lock(t, k, s, v);
            }
        }
    }
}

/* ---- the parameters (core_params) --------------------------------------- */

/* "+16", "-4", "0": no C library in a mod. */
static void put_signed(char *b, int v)
{
    char tmp[8];
    int n = 0;
    if (v > 0)
        *b++ = '+';
    else if (v < 0) {
        *b++ = '-';
        v = -v;
    }
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n)
        *b++ = tmp[--n];
    *b = 0;
}

/* value: the slot's 8.8 value; shown in the target's own units (DENS +16
 * = 16/256 more density), for the active track's target; LISTEN: the part
 * heard, 1-4, or "--" for the page's */
static void fmt(int k, int value, char *buf)
{
    int f = live_tracks[active_track()].target[k], v = value >> 8;
    if (f == LP_LISTEN) {
        buf[0] = v > 0 ? (char)('0' + (v > 4 ? 4 : v)) : '-';
        buf[1] = v > 0 ? 0 : '-';
        buf[2] = 0;
        return;
    }
    put_signed(buf, v * live_target_unit(f));
}
void le_fmt_a(int value, char *buf) { fmt(0, value, buf); }
void le_fmt_b(int value, char *buf) { fmt(1, value, buf); }
void le_fmt_c(int value, char *buf) { fmt(2, value, buf); }

/* The descriptor core reads at boot (docs/ADAPTING.md "Parameter slots"):
 * id, the 60-byte stock record, the look (0: PTIM's plain knob). */
struct le_param {
    int id, group, slot, min, max, def, flags, cc, w0, w1, w2;
    const char *name, *group_name, *short_name;
    void (*format)(int, char *);
    unsigned empty;
    int look;
};
#define LE_PARAM(id_, slot_, min_, max_, name_, short_, fmt_) \
    { id_, 1 /* Amp: the page's group */, slot_, (min_) * 256, (max_) * 256, 0, 0, -1, -1, -1, 0, \
      name_, "Euclid", short_, fmt_, EMPTYSTR_AT, 0 }
/* the defaults of live_init's targets: DENS and CLU offsets, the part heard */
const struct le_param le_param_a = LE_PARAM(182, PLOCK_SLOT_A, -127, 127, "Euclid Density", "DENS", le_fmt_a);
const struct le_param le_param_b = LE_PARAM(183, PLOCK_SLOT_B, -127, 127, "Euclid Cluster", "CLU", le_fmt_b);
const struct le_param le_param_c = LE_PARAM(184, PLOCK_SLOT_C, 0, 4, "Euclid Part", "PART", le_fmt_c);

/* ---- the page (core_pages): AMP 3/3, A DENS, B CLU, C PART -------------- */
struct le_page {
    int idx, after;
    const char *short_title, *title;
    int ids[8];
    int kind;
    void *view;                         /* core writes these two */
    int pos;
};
struct le_page le_page = { 27, 9, "EUC", "Euclid", { 182, 183, 184, 0, 0, 0, 0, 0 }, 9, 0, 0 };
