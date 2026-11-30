/* SPDX-License-Identifier: GPL-2.0-or-later */
/* punch (punch.h). Per track, per fire, the four rows in order:
 *
 * position   the step read. The first fire after a position effect engages
 *            sets the anchor a; n counts fires since. Half-time first
 *            (time): odd n are muted, o = n / 2; then repeat o %= R;
 *            fragment picks a 4-step slice of a's bar by a hash of the slice
 *            number (with repeat: one slice, repeated); reverse reads
 *            backwards (o = -o, or within the slice when fragmenting).
 *            read = a + o (mod len).
 * density    whether the step plays: gate pattern (by real step), thin
 *            (drop note trigs), thicken (fire empty steps), force
 *            conditions (punch_cond).
 * pitch      the notes: octave up / down (both: doubled at the octave),
 *            Camelot (a fifth up, or down while octave down is held: the
 *            wheel's direction), scale swap (parallel major <-> minor around
 *            the key root).
 * expression harmonize (+ a second note), velocity ramp (25% -> 100% over
 *            16 fires), dub throw and device slot (lock values).
 *
 * Quantize: punch_want (UI) becomes a track's punch_active at a fire whose
 * real step is on the grid (step, beat = 4, bar = 16), on the tracks in
 * punch_conf.tracks (none: nothing happens).
 * Writers: the UI task punch_conf and punch_want; the interrupt the rest. */
#include "punch/punch.h"

struct punch_conf punch_conf;
volatile unsigned short punch_want;
unsigned short punch_active[PUNCH_TRACKS];
unsigned punch_remaps, punch_skips, punch_forced, punch_thinned, punch_repitched;

#define POSITION PUNCH_ROW_BITS(PUNCH_ROW_POSITION)
#define NOTES 8                         /* a step's note list */
#define RAMP_FIRES 16
#define SLICE 4                         /* fragment's slice, steps */
#define BAR 16

static struct {
    unsigned char anchor1;          /* anchor step + 1, 0 = none */
    unsigned char last1;            /* last real step + 1: a fire built twice counts once */
    unsigned short n;               /* fires since the anchor */
    unsigned short ramp;            /* fires since velocity ramp engaged */
    unsigned short count;           /* fires ever (the hash's clock) */
    unsigned char real, skip, word_set;
    unsigned short word;            /* the first read's answer */
} trk[PUNCH_TRACKS];

static signed char note_buf[PUNCH_TRACKS][NOTES];

void punch_init(void)
{
    punch_conf.tracks = 0;              /* none: an effect does nothing until a track is in */
    punch_conf.quant = PUNCH_Q_STEP;
    punch_conf.repeat_len = 4;
    punch_conf.gate_pattern = 0x3333;   /* x x . . : a chopped gate */
    punch_conf.thin_pct = 50;
    punch_conf.thicken_pct = 35;
    punch_conf.harmonize = 7;
    punch_conf.dub_slot = 0xff;         /* none: the glue sets the slots */
    punch_conf.dub_value = 127;
    punch_conf.dev_slot = 0xff;
    punch_conf.dev_value = 127;
}

void punch_reset(void)
{
    unsigned char *p = (unsigned char *)trk;
    unsigned i;
    int t;
    for (i = 0; i < sizeof trk; i++)
        p[i] = 0;
    for (t = 0; t < PUNCH_TRACKS; t++)
        punch_active[t] = 0;
}

static unsigned hash(unsigned x)
{
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}


void punch_stop(void)
{
    int t;
    for (t = 0; t < PUNCH_TRACKS; t++) {
        trk[t].anchor1 = trk[t].last1 = 0;
        trk[t].n = trk[t].ramp = 0;
        punch_active[t] = 0;
    }
}

static int on_grid(int real)
{
    switch (punch_conf.quant) {
    case PUNCH_Q_BEAT: return (real & 3) == 0;
    case PUNCH_Q_BAR: return (real & (BAR - 1)) == 0;
    default: return 1;
    }
}

/* a new fire (not the same step built again): take punch_want at the grid */
static void advance(int t, int real)
{
    unsigned want = (punch_conf.tracks >> t) & 1 ? punch_want : 0;
    if (want != punch_active[t] && on_grid(real)) {
        if ((want & PUNCH_BIT(PUNCH_VRAMP)) && !(punch_active[t] & PUNCH_BIT(PUNCH_VRAMP)))
            trk[t].ramp = 0;
        punch_active[t] = (unsigned short)want;
    }
    trk[t].count++;
    trk[t].ramp++;
}

int punch_step(int t, int real, int len)
{
    unsigned act;
    int a, o, n, w, read, fresh;
    if ((unsigned)t >= PUNCH_TRACKS || len < 1 || (unsigned)real >= (unsigned)len)
        return real;
    fresh = trk[t].last1 != real + 1;
    trk[t].last1 = (unsigned char)(real + 1);
    if (fresh)
        advance(t, real);
    act = punch_active[t];
    trk[t].real = (unsigned char)real;
    trk[t].skip = 0;
    trk[t].word_set = 0;
    if (!(act & POSITION)) {
        trk[t].anchor1 = 0;
        return real;
    }
    if (!trk[t].anchor1) {
        trk[t].anchor1 = (unsigned char)(real + 1);
        trk[t].n = 0;
    } else if (fresh)
        trk[t].n++;
    a = trk[t].anchor1 - 1;
    n = trk[t].n;
    o = n;
    if (act & PUNCH_BIT(PUNCH_HALF)) {
        trk[t].skip = (unsigned char)(n & 1);
        o = n >> 1;
    }
    if (act & PUNCH_BIT(PUNCH_REPEAT))
        o %= punch_conf.repeat_len ? punch_conf.repeat_len : 4;
    if (act & PUNCH_BIT(PUNCH_FRAGMENT)) {
        w = o & (SLICE - 1);
        if (act & PUNCH_BIT(PUNCH_REVERSE))
            w = SLICE - 1 - w;
        o = SLICE * (int)(hash((unsigned)(t << 16) ^ (unsigned)(o >> 2) ^ (unsigned)(a << 8)) & 3)
            + w - (a & (BAR - 1));  /* a slice of a's 16-step bar */
    } else if (act & PUNCH_BIT(PUNCH_REVERSE))
        o = -o;
    read = (a + o) % len;
    if (read < 0)
        read += len;
    if (read != real)
        punch_remaps++;
    if (trk[t].skip)
        punch_skips++;
    return read;
}

unsigned punch_word(int t, unsigned word, int first)
{
    unsigned act, h;
    int stored, fire;
    if ((unsigned)t >= PUNCH_TRACKS)
        return word;
    if (!first && trk[t].word_set)
        return (word & ~3u) | (trk[t].word & 3u);
    act = punch_active[t];
    if (!trk[t].skip && !(act & PUNCH_ROW_BITS(PUNCH_ROW_DENSITY) & ~PUNCH_BIT(PUNCH_COND)))
        return word;                /* nothing to decide: both reads alike */
    stored = word & 1;
    fire = stored;
    if (trk[t].skip || ((act & PUNCH_BIT(PUNCH_GATE)) &&
                        !((punch_conf.gate_pattern >> (trk[t].real & (BAR - 1))) & 1))) {
        word &= ~3u;                /* muted: not even a lock trig */
        goto done;
    }
    h = hash(((unsigned)t << 24) ^ trk[t].count) % 100;
    if (stored && (act & PUNCH_BIT(PUNCH_THIN)) && h < punch_conf.thin_pct) {
        fire = 0;
        punch_thinned++;
    }
    if (!stored && !(word & 2) && (act & PUNCH_BIT(PUNCH_THICKEN)) &&
        hash(h + 0x9e3779b9u) % 100 < punch_conf.thicken_pct) {
        fire = 1;
        punch_forced++;
    }
    word = (word & ~1u) | (unsigned)fire;
done:
    trk[t].word = (unsigned short)word;
    trk[t].word_set = 1;
    return word;
}

int punch_cond(int t, int outcome)
{
    if ((unsigned)t < PUNCH_TRACKS && (punch_active[t] & PUNCH_BIT(PUNCH_COND)))
        return 1;
    return outcome;
}

static int add_note(int *b, int k, int note)
{
    int i;
    if (note < 0 || note > 127 || k >= NOTES)
        return k;
    for (i = 0; i < k; i++)
        if (b[i] == note)
            return k;
    b[k] = note;
    return k + 1;
}

static int swap_mode(int note, int root)
{
    int pc = ((note - root) % 12 + 12) % 12;
    if (pc == 4 || pc == 9 || pc == 11)     /* major 3rd, 6th, 7th -> minor */
        return note - 1;
    if (pc == 3 || pc == 8 || pc == 10)     /* minor -> major */
        return note + 1;
    return note;
}

/* one note through the pitch row and harmonize, into out (m notes so far) */
static int pitch_one(unsigned act, int *out, int m, int n, int root)
{
    int up = (act & PUNCH_BIT(PUNCH_OCT_UP)) != 0, down = (act & PUNCH_BIT(PUNCH_OCT_DOWN)) != 0;
    int cam = (act & PUNCH_BIT(PUNCH_CAMELOT)) != 0;
    if (act & PUNCH_BIT(PUNCH_SCALE))
        n = swap_mode(n, root);
    if (cam)                        /* a fifth: up = +7, down (octave-down key) = -7 */
        n += down ? -7 : 7;
    else if (up && !down)
        n += 12;
    else if (down && !up)
        n -= 12;
    m = add_note(out, m, n);
    if (up && down && !cam)
        m = add_note(out, m, n + 12);
    if (act & PUNCH_BIT(PUNCH_HARMONIZE))
        m = add_note(out, m, n + punch_conf.harmonize);
    return m;
}

int punch_notes_active(int t)
{
    return (unsigned)t < PUNCH_TRACKS &&
           (punch_active[t] & (PUNCH_ROW_BITS(PUNCH_ROW_PITCH) | PUNCH_BIT(PUNCH_HARMONIZE))) != 0;
}

const signed char *punch_notes(int t, const signed char *notes, int root)
{
    signed char *b;
    int in[NOTES], out[NOTES];
    unsigned act;
    int i, k = 0, m = 0;
    if ((unsigned)t >= PUNCH_TRACKS)
        return 0;
    act = punch_active[t];
    if (!(act & (PUNCH_ROW_BITS(PUNCH_ROW_PITCH) | PUNCH_BIT(PUNCH_HARMONIZE))))
        return 0;
    b = note_buf[t];
    /* the notes as the fires read them: byte 0 the note, bytes 1..7 that
     * are not 0 intervals added to it (a chord) */
    if (notes[0] >= 0)
        for (i = 0; i < NOTES; i++)
            if (i == 0 || notes[i] != 0)
                in[k++] = notes[0] + (i ? notes[i] : 0);
    for (i = 0; i < k; i++)
        if (in[i] >= 0 && in[i] <= 127)
            m = pitch_one(act, out, m, in[i], root);
    /* back to the fires' form: byte 0 the first note, then intervals from
     * it (an interval outside s8, or 0, cannot be said: dropped) */
    k = 0;
    if (!m)
        b[k++] = -1;                /* nothing playable: the fire drops a note trig */
    else {
        b[k++] = (signed char)out[0];
        for (i = 1; i < m; i++) {
            int d = out[i] - out[0];
            if (d != 0 && d >= -128 && d <= 127)
                b[k++] = (signed char)d;
        }
    }
    for (i = k; i < NOTES; i++)
        b[i] = 0;
    punch_repitched++;
    return b;
}

int punch_velocity(int t, int v)
{
    int k;
    if ((unsigned)t >= PUNCH_TRACKS || !(punch_active[t] & PUNCH_BIT(PUNCH_VRAMP)))
        return v;
    k = trk[t].ramp > RAMP_FIRES ? RAMP_FIRES : trk[t].ramp;
    return v * (16 + 3 * k) / 64;
}

int punch_lock(int t, int slot, int value)
{
    unsigned act;
    if ((unsigned)t >= PUNCH_TRACKS)
        return value;
    act = punch_active[t];
    if ((act & PUNCH_BIT(PUNCH_DUB)) && slot == punch_conf.dub_slot)
        return punch_conf.dub_value << 8;
    if ((act & PUNCH_BIT(PUNCH_DEVICE)) && slot == punch_conf.dev_slot)
        return punch_conf.dev_value << 8;
    return value;
}
