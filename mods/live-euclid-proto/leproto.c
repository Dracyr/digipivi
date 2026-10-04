/* SPDX-License-Identifier: GPL-2.0-or-later */
/* live-euclid-proto: the masks the step-fire gate (leproto.s) reads.
 *
 * leproto_mask[t][w] bit b = step 32w + b of track t (0..63): 1 = fire.
 * leproto_on bit t = track t is gated (its stored trigs are ignored).
 * Written here from ev_tick (UI task); read by the gate at interrupt level.
 * Each mask word is one aligned 32-bit store, and the gate reads one word per
 * step, so it never sees a torn word; a mask change lands between steps.
 */
typedef unsigned int u32;

u32 leproto_mask[8][2];
unsigned char leproto_on;
static int leproto_ready;

/* DN2's rule: step i on when (i * k) mod n < k; repeated over 64 steps. */
static void leproto_set(int t, int k, int n)
{
	u32 w[2] = {0, 0};
	int i;
	for (i = 0; i < 64; i++)
		if (((i % n) * k) % n < k)
			w[i >> 5] |= 1u << (i & 31);
	leproto_mask[t][0] = w[0];
	leproto_mask[t][1] = w[1];
}

void leproto_tick(void *ctrl)
{
	(void)ctrl;
	if (leproto_ready)
		return;
	leproto_set(0, 5, 16);  /* track 1: E(5,16) = steps 0 4 7 10 13 */
	leproto_on = 1;          /* gate track 1 only */
	leproto_ready = 1;
}
