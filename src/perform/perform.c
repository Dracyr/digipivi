/* SPDX-License-Identifier: GPL-2.0-or-later */
/* perform: macros and scenes (perform.h). The UI task edits the scenes and
 * the destinations, then compiles what plays into one of two lists (the
 * destinations by record: tracks 0-3, the FX; the values of the scenes on A
 * and B) and flips the index the audio interrupt reads: one aligned store,
 * so the interrupt sees the old list or the new. Per block the interrupt
 * glides the fader and the knobs; when the list or a glide has moved it
 * plans each destination's offset (once a change), then runs only the plan
 * of each voice's track. With nothing compiled, a block costs a test. */
#include "perform/perform.h"
#include "base/assert.h"

struct perform_dest perform_dests[PERFORM_MACROS][PERFORM_DESTS];
unsigned char perform_scene[PERFORM_SCENES][PERFORM_MACROS];
unsigned char perform_scene_set[PERFORM_SCENES];
unsigned char perform_a1, perform_b1;
volatile int perform_fader;
volatile unsigned char perform_knob[PERFORM_MACROS];
short perform_low[2][PERFORM_SLOTS], perform_high[2][PERFORM_SLOTS];
int perform_glide;
int perform_knob_glide[PERFORM_MACROS];
unsigned short perform_used;

#define DEST_MAX (PERFORM_MACROS * PERFORM_DESTS)

struct dest_entry {
    unsigned char macro, slot;
    signed char depth;
    unsigned char unused;
};

/* a side's scene: the macros it sets (bit m) and their values << 8 */
struct side {
    unsigned set;
    int value[PERFORM_MACROS];
};

/* destinations of record r: [dest_first[r], dest_first[r + 1]) */
struct list {
    unsigned char dest_first[PERFORM_RECORDS + 1];
    struct dest_entry dest[DEST_MAX];
    struct side a, b;
};

static struct list lists[2];
static volatile int live;               /* the list the interrupt reads */
static volatile unsigned generation;    /* lists compiled: the interrupt plans again on a change */

static int kind(int track)
{
    return track == PERFORM_FX;
}

void perform_clear(void)
{
    int i, m, d;
    for (i = 0; i < PERFORM_SCENES; i++)
        perform_scene_set[i] = 0;
    for (m = 0; m < PERFORM_MACROS; m++) {
        perform_knob[m] = 0;
        for (d = 0; d < PERFORM_DESTS; d++)
            perform_dests[m][d].slot1 = 0;
    }
    perform_a1 = perform_b1 = 0;
    perform_fader = 0;
}

void perform_init(void)
{
    int i;
    for (i = 0; i < PERFORM_SLOTS; i++) {
        perform_low[0][i] = perform_low[1][i] = 0;
        perform_high[0][i] = perform_high[1][i] = 0x7f00;
    }
    perform_clear();
}

void perform_scene_value(int scene, int macro, int value)
{
    if ((unsigned)scene >= PERFORM_SCENES || (unsigned)macro >= PERFORM_MACROS)
        return;
    if (value < 0) {
        perform_scene_set[scene] &= (unsigned char)~(1u << macro);
        return;
    }
    perform_scene[scene][macro] = (unsigned char)(value > PERFORM_KNOB_MAX ? PERFORM_KNOB_MAX : value);
    perform_scene_set[scene] |= (unsigned char)(1u << macro);
}

void perform_scene_clear(int scene)
{
    if ((unsigned)scene < PERFORM_SCENES)
        perform_scene_set[scene] = 0;
}

void perform_assign(int a, int b)
{
    perform_a1 = (unsigned)a < PERFORM_SCENES ? (unsigned char)(a + 1) : 0;
    perform_b1 = (unsigned)b < PERFORM_SCENES ? (unsigned char)(b + 1) : 0;
}

void perform_dest_set(int m, int d, int track, int slot, int depth)
{
    struct perform_dest *e;
    if ((unsigned)m >= PERFORM_MACROS || (unsigned)d >= PERFORM_DESTS)
        return;
    e = &perform_dests[m][d];
    if (slot < 0 || slot >= PERFORM_SLOTS || (unsigned)track > PERFORM_FX) {
        e->slot1 = 0;
        return;
    }
    e->track = (unsigned char)track;
    e->depth = (signed char)(depth < -128 ? -128 : depth > 127 ? 127 : depth);
    e->slot1 = (unsigned char)(slot + 1);
}

/* the routed destinations (a depth, a slot), by record */
static void compile_dests(struct list *l)
{
    int r, m, d, n = 0;
    for (r = 0; r < PERFORM_RECORDS; r++) {
        l->dest_first[r] = (unsigned char)n;
        for (m = 0; m < PERFORM_MACROS; m++)
            for (d = 0; d < PERFORM_DESTS; d++) {
                const struct perform_dest *e = &perform_dests[m][d];
                int slot = e->slot1 - 1;
                if (!e->slot1 || e->track != r || !e->depth || slot >= PERFORM_SLOTS)
                    continue;
                l->dest[n].macro = (unsigned char)m;
                l->dest[n].slot = (unsigned char)slot;
                l->dest[n].depth = e->depth;
                n++;
            }
    }
    l->dest_first[PERFORM_RECORDS] = (unsigned char)n;
}

/* scene + 1 (0 none) as a side */
static void compile_side(struct side *s, int scene1)
{
    int m;
    s->set = scene1 ? perform_scene_set[scene1 - 1] : 0;
    for (m = 0; m < PERFORM_MACROS; m++)
        s->value[m] = scene1 ? perform_scene[scene1 - 1][m] << 8 : 0;
}

void perform_compile(void)
{
    int next = !live, i;
    unsigned used = 0;
    compile_dests(&lists[next]);
    compile_side(&lists[next].a, perform_a1);
    compile_side(&lists[next].b, perform_b1);
    live = next;
    generation++;
    for (i = 0; i < PERFORM_SCENES; i++)
        if (perform_scene_set[i])
            used |= 1u << i;
    perform_used = (unsigned short)used;
}

/* ---- the audio interrupt ------------------------------------------------- */

static int clamp(int v, int low, int high)
{
    return v < low ? low : v > high ? high : v;
}

/* a one-pole glide per block (~1500 a second): no zipper from a knob that
 * moves in steps; close to its target, it lands there */
static int glide(int at, int to, int near)
{
    if (at - to < near && to - at < near)
        return to;
    return at + ((to - at) >> 4);
}

/* The plan: each destination's offset, worked out when the list, the fader
 * or a knob has moved (once a change), then added to each voice's words of
 * its record in a tight loop. An op: a slot, the offset, the range it is
 * clamped to. */
struct op { unsigned short slot; short value, low, high; };
static struct op adds[DEST_MAX];
/* record r's ops: [add, add_end) */
struct record_ops {
    const struct op *add, *add_end;
};
static struct record_ops record_ops[PERFORM_RECORDS];
static unsigned record_busy;            /* bit r: record r has an op */
/* The list planned for: its generation and index. A compile writes the list
 * the interrupt does not read, flips the index, then counts a generation,
 * so a list read is the one planned for only while both are unchanged. */
static unsigned planned;
static int planned_live;
/* The targets the glides last settled on: while they hold, a block glides
 * nothing (a test of the targets, not 9 glides) */
static int settled, settled_fader;
static unsigned char settled_knob[PERFORM_MACROS];

/* macro m's value << 8: A's (or the knob) to B's (or the knob) by the fader */
static int macro_value(const struct list *l, int m)
{
    int knob = perform_knob_glide[m];
    int a = l->a.set >> m & 1 ? l->a.value[m] : knob;
    int b = l->b.set >> m & 1 ? l->b.value[m] : knob;
    return a + (((b - a) * perform_glide) >> 12);  /* |b - a| < 2^15, glide <= 2^12 */
}

/* the offsets, then which records have one */
static void plan(const struct list *l)
{
    struct op *a = adds;
    int r, i, m, add, value[PERFORM_MACROS];
    unsigned busy = 0;
    for (m = 0; m < PERFORM_MACROS; m++)
        value[m] = macro_value(l, m);
    for (r = 0; r < PERFORM_RECORDS; r++) {
        struct record_ops *p = &record_ops[r];
        p->add = a;
        for (i = l->dest_first[r]; i < l->dest_first[r + 1]; i++) {
            const struct dest_entry *e = &l->dest[i];
            if ((add = e->depth * value[e->macro] / PERFORM_KNOB_MAX) != 0) {   /* 8.8 */
                PV_ASSERT(a < adds + DEST_MAX);
                a->slot = e->slot;
                a->value = (short)add;
                a->low = perform_low[kind(r)][e->slot];
                a->high = perform_high[kind(r)][e->slot];
                a++;
            }
        }
        p->add_end = a;
        if (p->add != p->add_end)
            busy |= 1u << r;
    }
    record_busy = busy;
}

/* the glides a block on, unless they have settled on targets that still
 * hold (force: a new list, glide anyway) -> 1: one moved */
static int glides(int force)
{
    int i, k, at, fader = perform_fader, moved = 0, still;
    if (settled && !force && fader == settled_fader) {
        for (i = 0; i < PERFORM_MACROS && perform_knob[i] == settled_knob[i]; i++)
            ;
        if (i == PERFORM_MACROS)
            return 0;
    }
    at = glide(perform_glide, clamp(fader, 0, PERFORM_FULL), 16);
    moved |= at != perform_glide;
    perform_glide = at;
    still = at == clamp(fader, 0, PERFORM_FULL);
    for (i = 0; i < PERFORM_MACROS; i++) {
        k = perform_knob[i];
        at = glide(perform_knob_glide[i], k << 8, 64);
        moved |= at != perform_knob_glide[i];
        perform_knob_glide[i] = at;
        still &= at == k << 8;
        settled_knob[i] = (unsigned char)k;
    }
    settled_fader = fader;
    settled = still;
    return moved;
}

/* record r's offsets on its words w */
static void apply_record(short *w, const struct record_ops *p)
{
    const struct op *o;
    int v;
    for (o = p->add; o < p->add_end; o++) {
        v = w[o->slot] + o->value;
        w[o->slot] = (short)(v < o->low ? o->low : v > o->high ? o->high : v);
    }
}

unsigned perform_plan(void)
{
    int now = live;
    const struct list *l = &lists[now];
    int fresh = planned != generation || planned_live != now;
    if (!l->dest_first[PERFORM_RECORDS])
        return 0;                       /* nothing routed: the glides wait (idle costs a test) */
    if (glides(fresh) || fresh)
        plan(l);
    planned = generation;
    planned_live = now;
    return record_busy;
}

void perform_write(short *words, const int *voice_track, unsigned sounding)
{
    int v, r;
    sounding |= 1u << PERFORM_VOICES;   /* the FX record always plays */
    for (v = 0; record_busy && v <= PERFORM_VOICES; v++) {   /* the voices, then the FX (record 8) */
        if (!(sounding >> v & 1))
            continue;                   /* silent: the next mix cannot hear its words */
        r = v < PERFORM_VOICES ? voice_track[v] : PERFORM_FX;
        if ((v < PERFORM_VOICES && (unsigned)r >= PERFORM_TRACKS) || !(record_busy >> r & 1))
            continue;
        apply_record(words + PERFORM_SLOTS * v, &record_ops[r]);
    }
}

void perform_apply(short *words, const int *voice_track, unsigned sounding)
{
    if (perform_plan())
        perform_write(words, voice_track, sounding);
}
