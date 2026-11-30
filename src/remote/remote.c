/* SPDX-License-Identifier: GPL-2.0-or-later */
/* remote: see remote.h. tools/test_remote.py checks it. */
#include "remote/remote.h"
#include "base/assert.h"

static rm_stock_fn stock;

/* The UI task writes want (a request: its count << 4 | the mode, so that
 * picking the mode already wanted counts too); the interrupt reads it at a
 * message's header and owns everything else here but tail. */
static volatile unsigned want;
static unsigned want_seen;
static volatile int mode;

static unsigned char msg[RM_MSG_MAX];
static int have, need;                  /* the message's bytes so far; still to come, 0: a header next */
static int pass, input;                 /* the message goes to the stock parser; is a tag 2-4 */
static unsigned char masks[RM_GROUPS];  /* each group's buttons, as the panel last reported them */

static unsigned char ring[RM_RING];     /* input messages, 2 bytes each */
static volatile unsigned head;          /* the interrupt's */
static volatile unsigned tail;          /* the UI task's */

unsigned rm_lost, rm_sent;

void rm_init(rm_stock_fn fn)
{
    int g;
    stock = fn;
    want = want_seen = 0;
    mode = RM_OFF;
    have = need = 0;
    pass = 1;
    input = 0;
    for (g = 0; g < RM_GROUPS; g++)
        masks[g] = 0;
    head = tail = 0;
    rm_lost = rm_sent = 0;
}

void rm_sync(int remaining)
{
    PV_ASSERT(remaining >= 0 && remaining < RM_MSG_MAX);
    need = remaining;                   /* mid-message: passed on, never queued */
    msg[0] = 0;                         /* a tag the parser ignores */
    have = 1;
    pass = 1;
    input = 0;
}

void rm_want(int m)
{
    PV_ASSERT(m >= 0 && m < RM_MODES);
    want = ((want >> 4) + 1) << 4 | (unsigned)m;
}

int rm_mode(void)
{
    return mode;
}

static int payload_len(int tag)
{
    return tag == 7 ? 9 : tag == 5 || tag == 6 ? 2 : 1;
}

static void feed(int group, int mask)
{
    stock(RM_TAG_BUTTONS << 4 | group);
    stock(mask);
}

static void queue(int hdr, int payload)
{
    if (RM_RING - (head - tail) < 2) {
        rm_lost++;
        return;
    }
    ring[head % RM_RING] = (unsigned char)hdr;
    ring[(head + 1) % RM_RING] = (unsigned char)payload;
    head += 2;
}

static unsigned chord_bits(int g)
{
    return (g == RM_MIDI_GROUP ? 1u << RM_MIDI_BIT : 0) | (g == RM_BANK_GROUP ? 1u << RM_BANK_BIT : 0);
}

static int chord_down(void)
{
    return (masks[RM_MIDI_GROUP] >> RM_MIDI_BIT & 1) && (masks[RM_BANK_GROUP] >> RM_BANK_BIT & 1);
}

/* At a header (the stock parser waits for one too): a new request. Into
 * REMOTE the stock parser hears every key go up; out of it, the keys as
 * they are. */
static void apply(void)
{
    unsigned w = want;
    int m = (int)(w & 15), g;
    if (w == want_seen)
        return;
    want_seen = w;
    if (m == mode)
        return;
    for (g = 0; g < RM_GROUPS; g++)
        if (masks[g] && (m == RM_REMOTE) != (mode == RM_REMOTE))
            feed(g, m == RM_REMOTE ? 0 : masks[g]);
    mode = m;
}

/* The chord, in REMOTE: OFF. The stock parser hears the other held keys
 * down, the emulator the chord's go up (the first; the last it never heard);
 * the chord's keys themselves stay up for the stock parser until pressed
 * again. */
static void leave(void)
{
    int g;
    for (g = 0; g < RM_GROUPS; g++) {
        unsigned rest = masks[g] & ~chord_bits(g);
        if (rest)
            feed(g, (int)rest);
        if (chord_bits(g))
            queue(RM_TAG_BUTTONS << 4 | g, (int)rest);
    }
    mode = RM_OFF;
}

static void complete(void)
{
    int tag = msg[0] >> 4, g = msg[0] & 15;
    if (tag == RM_TAG_BUTTONS)
        masks[g] = msg[1];
    if (!input || mode == RM_OFF)
        return;
    if (mode == RM_REMOTE && tag == RM_TAG_BUTTONS && chord_down())
        leave();                        /* the completing key: not sent */
    else
        queue(msg[0], msg[1]);
}

void rm_rx(int byte)
{
    byte &= 0xff;
    if (need == 0) {
        int tag = byte >> 4;
        apply();
        need = payload_len(tag);
        input = tag >= RM_TAG_BUTTONS && tag <= RM_TAG_ENC2;
        pass = !(input && mode == RM_REMOTE);
        have = 0;
    } else {
        need--;
    }
    PV_ASSERT(have < RM_MSG_MAX);
    msg[have++] = (unsigned char)byte;
    if (pass)
        stock(byte);
    if (have > 1 && need == 0)
        complete();
}

/* ---- the UI task's side ------------------------------------------------- */
static unsigned char raw[RM_RAW_MAX];
static signed char enc_sum[RM_ENCS];
static unsigned char enc_order[RM_ENCS];
static unsigned enc_pending;            /* a bit per encoder with a sum in enc_sum */

static int put(int n, int hdr, int payload)
{
    PV_ASSERT(n + 2 <= RM_RAW_MAX);
    raw[n] = (unsigned char)hdr;
    raw[n + 1] = (unsigned char)payload;
    return n + 2;
}

static int enc_hdr(int e)
{
    return (RM_TAG_ENC + e / 16) << 4 | (e & 15);
}

/* The summed turns, in the order each encoder first moved. */
static int flush(int n, int *count)
{
    int i;
    for (i = 0; i < *count; i++) {
        int e = enc_order[i];
        n = put(n, enc_hdr(e), enc_sum[e] & 0xff);
    }
    *count = 0;
    enc_pending = 0;
    return n;
}

static int coalesce(void)
{
    unsigned t = tail, h = head, k;
    int n = 0, count = 0;
    PV_ASSERT(h - t <= RM_RING && (h - t) % 2 == 0);
    for (k = 0; k < RM_RING / 2 && t != h; k++, t += 2) {
        int hdr = ring[t % RM_RING], payload = ring[(t + 1) % RM_RING], tag = hdr >> 4;
        if (tag == RM_TAG_BUTTONS) {
            n = flush(n, &count);
            n = put(n, hdr, payload);
        } else {
            int e = (tag - RM_TAG_ENC) * 16 + (hdr & 15), s;
            PV_ASSERT(e >= 0 && e < RM_ENCS);
            if (!(enc_pending >> e & 1)) {
                enc_pending |= 1u << e;
                enc_order[count++] = (unsigned char)e;
                enc_sum[e] = 0;
            }
            s = enc_sum[e] + (signed char)payload;
            if (s > 127 || s < -128) {  /* a byte's worth: send it, sum on */
                n = put(n, hdr, enc_sum[e] & 0xff);
                s = (signed char)payload;
            }
            enc_sum[e] = (signed char)s;
        }
    }
    tail = t;
    return flush(n, &count);
}

int rm_drain(unsigned char *sysex)
{
    int n = coalesce(), i, j, out = 3;
    if (n == 0)
        return 0;
    sysex[0] = 0xf0;
    sysex[1] = 0x7d;
    sysex[2] = 0x50;
    for (i = 0; i < n; i += 7) {
        int hi = out++;
        sysex[hi] = 0;
        for (j = 0; j < 7 && i + j < n; j++) {
            sysex[hi] |= (unsigned char)((raw[i + j] >> 7) << (6 - j));
            sysex[out++] = raw[i + j] & 0x7f;
        }
    }
    sysex[out++] = 0xf7;
    PV_ASSERT(out <= RM_SYSEX_MAX);
    rm_sent++;
    return out;
}
