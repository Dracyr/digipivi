/* SPDX-License-Identifier: GPL-2.0-or-later */
/* perform: scenes and macros (perform.h). The UI task edits the pool and
 * the destinations, then compiles what plays into one of two lists, by
 * record (tracks 0-3, the FX), and flips the index the audio interrupt
 * reads: one aligned store, so the interrupt sees the old list or the new.
 * Per block the interrupt glides the fader and the knobs; when the list or
 * a glide has moved it plans what each entry plays (once a change), then
 * runs only the plan of each voice's track. With nothing compiled, a block
 * costs a test. */
#include "perform.h"
#include "pvassert.h"

struct perform_lock perform_locks[PERFORM_LOCKS];
struct perform_dest perform_dests[PERFORM_MACROS][PERFORM_DESTS];
unsigned char perform_a1, perform_b1;
volatile int perform_fader;
volatile unsigned char perform_knob[PERFORM_MACROS];
short perform_low[2][PERFORM_SLOTS], perform_high[2][PERFORM_SLOTS];
int perform_glide;
int perform_knob_glide[PERFORM_MACROS];
unsigned short perform_locked;

#define SIDE_A 1
#define SIDE_B 2
#define DEST_MAX (PERFORM_MACROS * PERFORM_DESTS)
#define DISCRETE 0x1000                 /* a range this small switches at the middle (the algorithm: 0..7) */

/* a parameter scenes lock on a record: A's value, B's, or the pattern's;
 * its range is perform_low/high's (set once, read where it is planned) */
struct entry {
    unsigned char slot, mode, sides, unused;
    short a, b;
};

struct dest_entry {
    unsigned char macro, slot;
    signed char depth;
    unsigned char unused;
};

/* entries of record r: [first[r], first[r + 1]) */
struct list {
    unsigned char scene_first[PERFORM_RECORDS + 1];
    unsigned char dest_first[PERFORM_RECORDS + 1];
    struct entry scene[PERFORM_LOCKS];
    struct dest_entry dest[DEST_MAX];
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
    for (i = 0; i < PERFORM_LOCKS; i++)
        perform_locks[i].scene1 = 0;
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

int perform_lock_find(int scene, int track, int slot)
{
    int i;
    for (i = 0; i < PERFORM_LOCKS; i++)
        if (perform_locks[i].scene1 == scene + 1 && perform_locks[i].track == track
            && perform_locks[i].slot == slot)
            return i;
    return -1;
}

int perform_room(void)
{
    int i, m, d, used = 0;
    for (i = 0; i < PERFORM_LOCKS; i++)
        used += perform_locks[i].scene1 ? PERFORM_LOCK_BYTES : 0;
    for (m = 0; m < PERFORM_MACROS; m++)
        for (d = 0; d < PERFORM_DESTS; d++)
            used += perform_dests[m][d].slot1 ? PERFORM_DEST_BYTES : 0;
    return PERFORM_ROOM - used;
}

int perform_default_mode(int track, int slot)
{
    if ((unsigned)slot < PERFORM_SLOTS
        && perform_high[kind(track)][slot] - perform_low[kind(track)][slot] <= DISCRETE)
        return PERFORM_MID;
    return PERFORM_LINEAR;
}

int perform_lock_set(int scene, int track, int slot, int value)
{
    int i;
    if ((unsigned)scene >= PERFORM_SCENES || (unsigned)track > PERFORM_FX || (unsigned)slot >= PERFORM_SLOTS)
        return 0;
    i = perform_lock_find(scene, track, slot);
    if (i < 0) {
        if (perform_room() < PERFORM_LOCK_BYTES)
            return 0;
        for (i = 0; i < PERFORM_LOCKS && perform_locks[i].scene1; i++)
            ;
        if (i == PERFORM_LOCKS)
            return 0;
        perform_locks[i].track = (unsigned char)track;
        perform_locks[i].slot = (unsigned char)slot;
        perform_locks[i].mode = (unsigned char)perform_default_mode(track, slot);
        perform_locks[i].scene1 = (unsigned char)(scene + 1);
    }
    perform_locks[i].value = (short)value;
    return 1;
}

void perform_lock_clear_scene(int scene)
{
    int i;
    for (i = 0; i < PERFORM_LOCKS; i++)
        if (perform_locks[i].scene1 == scene + 1)
            perform_locks[i].scene1 = 0;
}

int perform_lock_count(int scene)
{
    int i, n = 0;
    for (i = 0; i < PERFORM_LOCKS; i++)
        n += perform_locks[i].scene1 == scene + 1;
    return n;
}

int perform_lock_index(int scene, int k)
{
    int i;
    for (i = 0; i < PERFORM_LOCKS; i++)
        if (perform_locks[i].scene1 == scene + 1 && !k--)
            return i;
    return -1;
}

void perform_lock_mode(int index, int mode)
{
    if ((unsigned)index < PERFORM_LOCKS)
        perform_locks[index].mode = (unsigned char)(mode & 3);
}

void perform_assign(int a, int b)
{
    perform_a1 = (unsigned)a < PERFORM_SCENES ? (unsigned char)(a + 1) : 0;
    perform_b1 = (unsigned)b < PERFORM_SCENES ? (unsigned char)(b + 1) : 0;
}

int perform_dest_set(int m, int d, int track, int slot, int depth)
{
    struct perform_dest *e;
    if ((unsigned)m >= PERFORM_MACROS || (unsigned)d >= PERFORM_DESTS)
        return 0;
    e = &perform_dests[m][d];
    if (slot < 0 || slot >= PERFORM_SLOTS || (unsigned)track > PERFORM_FX) {
        e->slot1 = 0;
        return 1;
    }
    if (!e->slot1 && perform_room() < PERFORM_DEST_BYTES)
        return 0;
    e->track = (unsigned char)track;
    e->depth = (signed char)(depth < -128 ? -128 : depth > 127 ? 127 : depth);
    e->slot1 = (unsigned char)(slot + 1);
    return 1;
}

/* the entry for slot among [first, *n), else a new one */
static struct entry *entry_of(struct list *l, int first, int *n, int slot)
{
    struct entry *e;
    int i;
    for (i = first; i < *n; i++)
        if (l->scene[i].slot == slot)
            return &l->scene[i];
    PV_ASSERT(*n < PERFORM_LOCKS);
    e = &l->scene[(*n)++];
    e->slot = (unsigned char)slot;
    e->sides = 0;
    e->mode = PERFORM_LINEAR;
    return e;
}

/* the scenes on A and B, by record; B's mode decides, else A's */
static void compile_scenes(struct list *l)
{
    int r, i, n = 0, sides;
    for (r = 0; r < PERFORM_RECORDS; r++) {
        l->scene_first[r] = (unsigned char)n;
        for (i = 0; i < PERFORM_LOCKS; i++) {
            const struct perform_lock *k = &perform_locks[i];
            struct entry *e;
            if (!k->scene1 || k->track != r || k->slot >= PERFORM_SLOTS)
                continue;
            sides = (k->scene1 == perform_a1 ? SIDE_A : 0) | (k->scene1 == perform_b1 ? SIDE_B : 0);
            if (!sides)
                continue;
            e = entry_of(l, l->scene_first[r], &n, k->slot);
            if (sides & SIDE_A)
                e->a = k->value;
            if (sides & SIDE_B) {
                e->b = k->value;
                e->mode = k->mode;
            } else if (!(e->sides & SIDE_B))
                e->mode = k->mode;
            e->sides = (unsigned char)(e->sides | sides);
        }
    }
    l->scene_first[PERFORM_RECORDS] = (unsigned char)n;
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

void perform_compile(void)
{
    int next = !live, i;
    unsigned locked = 0;
    compile_scenes(&lists[next]);
    compile_dests(&lists[next]);
    live = next;
    generation++;
    for (i = 0; i < PERFORM_LOCKS; i++)
        if (perform_locks[i].scene1)
            locked |= 1u << (perform_locks[i].scene1 - 1);
    perform_locked = (unsigned short)locked;
}

int perform_interp(int a, int b, int x, int mode)
{
    switch (mode) {
    case PERFORM_START: return x > 0 ? b : a;
    case PERFORM_MID: return x >= PERFORM_FULL / 2 ? b : a;
    case PERFORM_END: return x >= PERFORM_FULL ? b : a;
    default: return a + (((b - a) * x) >> 12);     /* |b - a| < 2^16, x <= 2^12 */
    }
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

/* The plan: what each record's words get, worked out when the list, the
 * fader or a knob has moved (once a change), then read per voice in tight
 * loops, a kind each. A scene entry sets a value, keeps the pattern's (no
 * op), or fades between its lock and the pattern's value (linear with one
 * side locked: the one case that depends on the voice); a destination adds
 * its offset (none at 0), after the scenes. An op: a set's value, an add's
 * offset, or a fade's lock (slot | FADE_A when the lock is A's: the pattern
 * is B), and the range it is clamped to. */
struct op { unsigned short slot; short value, low, high; };
#define FADE_A 0x100
/* A record's scene entries are sets or fades, so one pool holds both: the
 * sets from its start, the fades from its end. */
static struct op scene_ops[PERFORM_LOCKS], adds[DEST_MAX];
/* record r's ops, the three kinds' [first, end) */
struct record_ops {
    const struct op *set, *set_end, *fade, *fade_end, *add, *add_end;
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

/* an op on slot (| FADE_A) of a record of kind fx, clamped to its range */
static void op_set(struct op *o, int slot, int value, int fx)
{
    o->slot = (unsigned short)slot;
    o->value = (short)value;
    o->low = perform_low[fx][slot & 0xff];
    o->high = perform_high[fx][slot & 0xff];
}

/* record r's scene entries -> sets up from *sp, fades down from *fp (both moved on) */
static void plan_scenes(const struct list *l, int r, struct op **sp, struct op **fp)
{
    struct op *s = *sp, *f = *fp;
    int i, b, fx = kind(r);
    for (i = l->scene_first[r]; i < l->scene_first[r + 1]; i++) {
        const struct entry *e = &l->scene[i];
        if (e->mode == PERFORM_LINEAR && e->sides != (SIDE_A | SIDE_B)) {
            PV_ASSERT(f > s);
            op_set(--f, e->sides & SIDE_A ? e->slot | FADE_A : e->slot, e->sides & SIDE_A ? e->a : e->b, fx);
            continue;
        }
        if (e->mode == PERFORM_LINEAR)
            b = perform_interp(e->a, e->b, perform_glide, PERFORM_LINEAR);
        else if (e->sides & (perform_interp(0, 1, perform_glide, e->mode) ? SIDE_B : SIDE_A))
            b = perform_interp(e->a, e->b, perform_glide, e->mode);
        else
            continue;                   /* the pattern's side */
        PV_ASSERT(s < f);
        op_set(s, e->slot, 0, fx);
        s->value = (short)clamp(b, s->low, s->high);
        s++;
    }
    *sp = s;
    *fp = f;
}

#define MOVED_FADER 1
#define MOVED_KNOB 2

/* the ops of what moved (MOVED_*), then which records have one */
static void plan(const struct list *l, int moved)
{
    struct op *s = scene_ops, *f = scene_ops + PERFORM_LOCKS, *a = adds;
    int r, i, add;
    unsigned busy = 0;
    for (r = 0; r < PERFORM_RECORDS; r++) {
        struct record_ops *p = &record_ops[r];
        if (moved & MOVED_FADER) {
            p->set = s;
            p->fade_end = f;
            plan_scenes(l, r, &s, &f);
            p->set_end = s;
            p->fade = f;
        }
        if (moved & MOVED_KNOB) {
            p->add = a;
            for (i = l->dest_first[r]; i < l->dest_first[r + 1]; i++) {
                const struct dest_entry *e = &l->dest[i];
                if ((add = e->depth * perform_knob_glide[e->macro] / PERFORM_KNOB_MAX) != 0)  /* 8.8 */
                    op_set(a++, e->slot, add, kind(r));
            }
            p->add_end = a;
        }
        if (p->set != p->set_end || p->fade != p->fade_end || p->add != p->add_end)
            busy |= 1u << r;
    }
    record_busy = busy;
}

/* the glides a block on, unless they have settled on targets that still
 * hold (force: a new list, glide anyway) -> what moved (MOVED_*) */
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
    moved |= at != perform_glide ? MOVED_FADER : 0;
    perform_glide = at;
    still = at == clamp(fader, 0, PERFORM_FULL);
    for (i = 0; i < PERFORM_MACROS; i++) {
        k = perform_knob[i];
        at = glide(perform_knob_glide[i], k << 8, 64);
        moved |= at != perform_knob_glide[i] ? MOVED_KNOB : 0;
        perform_knob_glide[i] = at;
        still &= at == k << 8;
        settled_knob[i] = (unsigned char)k;
    }
    settled_fader = fader;
    settled = still;
    return moved;
}

/* record r's ops on its words w; x the fader's glide */
static void apply_record(short *w, const struct record_ops *p, int x)
{
    const struct op *o;
    int v, slot;
    for (o = p->set; o < p->set_end; o++)
        w[o->slot] = o->value;
    for (o = p->fade; o < p->fade_end; o++) {
        slot = o->slot & 0xff;
        v = w[slot];                    /* perform_interp's linear: a + (b - a) x */
        v = o->slot & FADE_A ? o->value + (((v - o->value) * x) >> 12) : v + (((o->value - v) * x) >> 12);
        w[slot] = (short)(v < o->low ? o->low : v > o->high ? o->high : v);
    }
    for (o = p->add; o < p->add_end; o++) {
        v = w[o->slot] + o->value;
        w[o->slot] = (short)(v < o->low ? o->low : v > o->high ? o->high : v);
    }
}

unsigned perform_plan(void)
{
    int now = live;
    const struct list *l = &lists[now];
    int moved, fresh = planned != generation || planned_live != now;
    if (!l->scene_first[PERFORM_RECORDS] && !l->dest_first[PERFORM_RECORDS])
        return 0;                       /* nothing to play: the glides wait (idle costs a test) */
    moved = glides(fresh);
    if (fresh)
        moved = MOVED_FADER | MOVED_KNOB;
    if (moved)
        plan(l, moved);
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
        apply_record(words + PERFORM_SLOTS * v, &record_ops[r], perform_glide);
    }
}

void perform_apply(short *words, const int *voice_track, unsigned sounding)
{
    if (perform_plan())
        perform_write(words, voice_track, sounding);
}
