/* SPDX-License-Identifier: GPL-2.0-or-later */
/* clock: per track, the step the sequencer evaluated last and a parity that
 * flips on every loop wrap. The step-fire gate advances it (interrupt
 * level); the engines (the rhythm in live.c, the register in sreg.c) catch
 * up from it in the UI task and key their double buffers by its parity, so
 * they always agree on which loop is playing. Shared through 32-bit words
 * written whole: the parity is written before the step. */
#ifndef CLOCK_H
#define CLOCK_H

#define CLOCK_NONE 0xffffffffu      /* no step seen yet */

struct live_clock {
    volatile unsigned parity;       /* which buffer is playing; flips on a wrap */
    volatile unsigned last;         /* the last step seen (a wrap = a smaller step) */
    int len;                        /* the track length (UI task) */
};

void clock_reset(struct live_clock *ck);
/* Interrupt level, the first of a step's two reads: a smaller step than the
 * last starts the next loop (a 1-step track never has one, so there every
 * step is a new loop). -> the parity after it. */
unsigned clock_step(struct live_clock *ck, int step);

#endif /* CLOCK_H */
