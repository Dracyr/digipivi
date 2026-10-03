/* SPDX-License-Identifier: GPL-2.0-or-later */
/* t1dbg: t1tog with a debug overlay. Bottom rows of the screen, bit 0 leftmost:
 *   y=0: last key id (8 bits) | last flags (8 bits) | key events seen (8) | matches (8)
 *   y=2: active track's step-1 word (16 bits) | active track index (8) | setTrig calls (8) */
#include "dt1_154.h"

#define KEY_UP 14
#define FILLRECT ((void (*)(void *, int, int, int, int, int))0x400c1bceu)

typedef void *(*proj_track_t)(void *project);
typedef void (*set_trig_t)(void *track, int step, int on);

static unsigned last_id, last_flags, n_ev, n_match, n_set;

static unsigned short *step_words(void **trk)
{
    void *project = *(void **)DT_PROJECT_PP, *track;
    if (!project) return 0;
    track = ((proj_track_t)DT_PROJ_ACTIVE_TRACK)(project);
    if (trk) *trk = track;
    return track ? *(unsigned short **)((char *)track + DT_OBJ_DATA_OFF) : 0;
}

int t1dbg_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + DT_KEY_ID_OFF);
    unsigned flags = *(unsigned *)((char *)ev + DT_KEY_FLAGS_OFF);
    void *track = 0;
    unsigned short *steps;
    (void)brain;
    last_id = id; last_flags = flags; n_ev++;
    if (id != KEY_UP || !(flags & 2))
        return 0;
    n_match++;
    if (!(flags & 1) || (flags & 8))
        return 1;
    steps = step_words(&track);
    if (!steps) return 0;
    ((set_trig_t)DT_SET_TRIG)(track, 0, !(steps[0] & DT_STEP_TRIG));
    n_set++;
    return 1;
}

static void bits(void *bmp, int x, int y, unsigned v, int n)
{
    int i;
    FILLRECT(bmp, x, y, x + 2 * n, y, 0);
    for (i = 0; i < n; i++)
        if (v & (1u << i)) FILLRECT(bmp, x + 2 * i, y, x + 2 * i, y, 1);
}

void t1dbg_draw(void *bmp, void *ctrl)
{
    unsigned short *s = step_words(0);
    (void)ctrl;
    bits(bmp, 0, 0, last_id, 8);  bits(bmp, 16, 0, last_flags, 8);
    bits(bmp, 32, 0, n_ev, 8);    bits(bmp, 48, 0, n_match, 8);
    bits(bmp, 0, 2, s ? s[0] : 0xffff, 16);
    bits(bmp, 32, 2, *(int *)DT_ACTIVE_TRACK, 8);
    bits(bmp, 48, 2, n_set, 8);
}

void t1dbg_tick(void *ctrl)
{
    *((unsigned char *)ctrl + 0x20) = 1;  /* redraw every tick, so the overlay is live */
}
