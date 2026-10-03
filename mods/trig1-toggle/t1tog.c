/* SPDX-License-Identifier: GPL-2.0-or-later */
/* t1tog: Phase 1 probe for digi-euclid. FUNC+UP toggles trig 1 (step 0) of the
 * active track. Addresses and their evidence: dt1_154.h and
 * docs/findings/dt1-154-sequencer.md (Digitakt mk1 OS 1.54 only). */
#include "dt1_154.h"

#define KEY_UP 14  /* digiemu devices/digitakt.toml [panel.labels] */

typedef void *(*proj_track_t)(void *project);
typedef void (*set_trig_t)(void *track, int step, int on);

int t1tog_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + DT_KEY_ID_OFF);
    unsigned flags = *(unsigned *)((char *)ev + DT_KEY_FLAGS_OFF);
    void *project, *track;
    unsigned short *steps;
    (void)brain;

    if (id != KEY_UP || !(flags & 2))       /* FUNC held */
        return 0;
    if (!(flags & 1) || (flags & 8))        /* act on a fresh press only... */
        return 1;                           /* ...but swallow release and repeat too */
    project = *(void **)DT_PROJECT_PP;
    if (!project)
        return 0;
    track = ((proj_track_t)DT_PROJ_ACTIVE_TRACK)(project);
    if (!track)
        return 0;
    steps = *(unsigned short **)((char *)track + DT_OBJ_DATA_OFF);  /* track_t* */
    ((set_trig_t)DT_SET_TRIG)(track, 0, !(steps[0] & DT_STEP_TRIG));
    return 1;
}
