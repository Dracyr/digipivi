/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pvbase: what the sequencer mods built on it share (src/pv.h,
 * docs/plans/split.md), beside seq-events' step fire and core-dn1's key LEDs
 * and audio-block parameters: the SEQUENCER page frame (seqpage.c: each
 * mod's Mod Menu entry opens it on its section, its keys lit first in the
 * key-LED frame), the transport, and ev_hold. */
#include "pv.h"

int pv_playing(void)
{
    return fw_transport == 1;
}

int pv_stopped(void)
{
    return fw_transport == 0;           /* 2: paused, the playheads kept */
}

/* ev_hold: a track key held while our page is open stays ours (the page
 * takes every key; the Mod Menu would otherwise open over it). */
int pv_hold(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;
    return seqpage_is_open();
}
