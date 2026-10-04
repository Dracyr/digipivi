/* SPDX-License-Identifier: GPL-2.0-or-later */
/* seqpage-proto adapter (c): TRIG pressed on the TRIG page opens the page.
 * "On the TRIG page" is approximated as: the previous key press (no FUNC)
 * was TRIG too, with no other key pressed between (stock does nothing on a
 * repeated TRIG: dn1-144-sequencer.md 3.2). Runs after the page's own
 * ev_key handler, so it only sees keys while the page is closed. */
#include "seqpage.h"

#define KEY_TRIG_ 20

static int prev_trig;

int seqp_trig_key(void *brain, void *ev)
{
    int id = *(int *)((char *)ev + 12);
    unsigned flags = *(unsigned *)((char *)ev + 16);
    (void)brain;
    if (!(flags & 1) || (flags & 8))        /* releases and repeats: ignore */
        return 0;
    if (id == KEY_TRIG_ && !(flags & 2)) {
        if (prev_trig) {
            prev_trig = 0;
            seqpage_open(0);
            return 1;
        }
        prev_trig = 1;
        return 0;
    }
    prev_trig = 0;
    return 0;
}
