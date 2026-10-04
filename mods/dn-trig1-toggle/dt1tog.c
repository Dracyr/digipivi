/* SPDX-License-Identifier: GPL-2.0-or-later */
/* dt1tog: Phase 1 probe on the Digitone mk1. FUNC+RIGHT toggles trig 1 (step 0)
 * of the active track through setTrig, and an overlay shows the state.
 * Addresses: src/dn1_144.h (code addresses there are the same in 1.43);
 * the Project pointer and fillRect differ per OS and come from mod.json.
 * Overlay, bottom rows, bit 0 leftmost:
 *   y=0: last key id (8) | last flags (8) | key events (8) | FUNC+RIGHT matches (8)
 *   y=2: active track's step-1 word (16) | track index (8) | setTrig calls (8)
 * The overlay and the forced redraw start at the first key event, so the boot
 * looks stock: digiemu's settle waits for frames without an overlay, and a
 * live overlay from power-on kept it from ever settling. */
#include "dn1_144.h"

#define KEY_RIGHT 18  /* digiemu devices/digitone.toml [panel.labels] */
#define FILLRECT ((void (*)(void *, int, int, int, int, int))FILLRECT_AT)

typedef void *(*proj_track_t)(void *project);
typedef void (*set_trig_t)(void *track, int step, int on);

static unsigned last_id, last_flags, n_ev, n_match, n_set;

static void *active_track(void)
{
    void *project = *(void **)PROJECT_PP_AT;
    return project ? ((proj_track_t)DN_PROJ_ACTIVE_TRACK)(project) : 0;
}

static unsigned short *step_words(void *track)
{
    return track ? *(unsigned short **)((char *)track + DN_OBJ_DATA_OFF) : 0;
}

int dt1tog_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + DN_KEY_ID_OFF);
    unsigned flags = *(unsigned *)((char *)ev + DN_KEY_FLAGS_OFF);
    void *track;
    unsigned short *steps;
    (void)brain;
    last_id = id; last_flags = flags; n_ev++;
    if (id != KEY_RIGHT || !(flags & 2))     /* FUNC held */
        return 0;
    n_match++;
    if (!(flags & 1) || (flags & 8))         /* act on a fresh press; swallow the rest */
        return 1;
    track = active_track();
    steps = step_words(track);
    if (!steps)
        return 0;
    ((set_trig_t)DN_SET_TRIG)(track, 0, !(steps[0] & DN_STEP_TRIG));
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

void dt1tog_draw(void *bmp, void *ctrl)
{
    void *track = active_track();
    unsigned short *s = step_words(track);
    (void)ctrl;
    if (!n_ev)
        return;
    bits(bmp, 0, 0, last_id, 8);  bits(bmp, 16, 0, last_flags, 8);
    bits(bmp, 32, 0, n_ev, 8);    bits(bmp, 48, 0, n_match, 8);
    bits(bmp, 0, 2, s ? s[0] : 0xffff, 16);
    bits(bmp, 32, 2, track ? *(unsigned *)((char *)track + 0x38) : 0xff, 8);
    bits(bmp, 48, 2, n_set, 8);
}

void dt1tog_tick(void *ctrl)
{
    if (n_ev)
        *((unsigned char *)ctrl + 0x20) = 1;  /* redraw every tick so the overlay is live */
}
