/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pveuclid: the Euclidean rhythm (src/euc.c) on pvbase (src/pv.h).
 *   ev_tick (order 40, after the register's): the stored note trigs from
 *     pvbase -> euc_tick; re-arm while stopped. A part with source SR reads
 *     pvturing's register (pv_register), or is silent without one.
 *   ev_gen_trig: a track whose EUCL is on fires where its pattern has a hit.
 *   The Mod Menu entry: the page on EUCLID.
 *   The trig-key LEDs of a gated track (grid view): what fires in the loop
 *     playing, generated trigs blue, stored ones that stay silent half red
 *     (docs/findings/live-leds.md).
 *   Freeze: FUNC + EUCL off, then YES (sec_euclid.c) writes the loop into
 *     the track's trigs.
 *   Project data: block 'PVEU' (src/pdblock.h; euc.h's EP_* then the parts'
 *     EPP_*, never EP_LEN: the track's length is used). */
#include "target/dn1_144.h"
#include "base/pv.h"
#include "rhythm/rhythm.h"
#include "turing/turing.h"
#include "base/pdblock.h"

typedef int (*stepflag_fn)(void *, int);
typedef unsigned (*getter_fn)(void);   /* the firmware returns pointers in d0 */
typedef int (*ledid_fn)(int);
typedef void (*ledset_fn)(void *, int, int, int);
typedef void (*trig_fn)(void *track, int step, int on);

#define IN_DDR(p) ((unsigned)(p) >= 0x40000000u && (unsigned)(p) < 0x48000000u)
#define EUC_PD_SIZE 124                 /* 4-byte variable length + 120 bytes (global + pat_on) */
#define PD_FIELDS (EP_COUNT + PARTS_N * EPP_COUNT)

static int inited;

static int u16_at(const unsigned char *p)  /* unaligned, big-endian */
{
    return (p[0] << 8) | p[1];
}

static int current_pattern(void)
{
    const unsigned char *pat = fw_pattern;
    int n;
    if (!IN_DDR(pat))
        return -1;
    n = (int)((unsigned)u16_at(pat + DN_PATDATA_CURPAT_OFF) << 16 |
              (unsigned)u16_at(pat + DN_PATDATA_CURPAT_OFF + 2));
    return (unsigned)n < PDB_PATTERNS ? n : -1;
}

static const struct euc_reg *reg_now(void)
{
    return pv_register[0] ? &pv_register[0]->reg : 0;
}

/* ---- project data ------------------------------------------------------- */
unsigned euc_pd_data[EUC_PD_SIZE / 4];  /* core copies this to/from the project */
static unsigned pd_tmp[EUC_PD_SIZE / 4];
static short pd_def[PDB_TRACKS * PD_FIELDS];
static unsigned short pat_on[PDB_PATTERNS]; /* bit t = track t EUCL ON on pattern p */
static int cur_pat1;                    /* current pattern + 1; 0 before first sync */
static unsigned char last_on;           /* bit t = euc_tracks[t].on at last sync */
static unsigned pd_gen1;                /* euc_gen + 1 when the block was packed; 0 never */
static unsigned pd_full;                /* entries left out at the last packing (evidence) */
unsigned euc_pd_loads, euc_pd_found;    /* evidence */

static int pd_skip(int f)
{
    return f == EP_LEN;
}

static int pd_get(int t, int f)
{
    if (f < EP_COUNT)
        return euc_get(t, f);
    f -= EP_COUNT;
    return euc_get_part(t, f / EPP_COUNT, f % EPP_COUNT);
}

static void pd_set(int t, int f, int v)
{
    if (f < EP_COUNT)
        euc_set(t, f, v);
    else {
        f -= EP_COUNT;
        euc_set_part(t, f / EPP_COUNT, f % EPP_COUNT, v);
    }
}

/* Version 1 (0.11): the default MODE was SPLT4, every part enabled. */
static void pd_prior(int on)
{
    int t, k;
    for (t = 0; on && t < PDB_TRACKS; t++)
        for (k = 1; k < PARTS_N; k++)
            euc_set_part(t, k, EPP_EN, 1);
}

static const struct pdb pd = { euc_pd_data, pd_tmp, pd_def, EUC_PD_SIZE, PD_FIELDS, 2,
                         pd_get, pd_set, pd_skip, &pd_full, pd_prior, pat_on, EP_ON };

static unsigned char pack_on(void)
{
    unsigned char m = 0;
    int t;
    for (t = 0; t < PV_SYNTH; t++)
        if (euc_tracks[t].on)
            m |= (unsigned char)(1u << t);
    return m;
}

static void apply_pat_on(unsigned short mask)
{
    int t;
    for (t = 0; t < PV_SYNTH; t++)
        euc_set(t, EP_ON, (mask >> t) & 1);
    last_on = (unsigned char)(mask & 0xf);
}

static void init(void)
{
    int p;
    euc_init(PV_CLOCKS);
    euc_set_reg(reg_now());
    pdb_defaults(&pd);
    for (p = 0; p < PDB_PATTERNS; p++)
        pat_on[p] = 0;
    cur_pat1 = 0;
    last_on = 0;
    inited = 1;
}

/* core: after a project's data is in RAM or a new project (found 0): the
 * defaults, then a block of ours on top. */
void euc_pd_loaded(int found)
{
    int r = 0, p;
    euc_pd_loads++;
    init();
    if (found) {
        r = pdb_apply(&pd);
        if (r)
            euc_pd_found++;
    }
    p = current_pattern();
    if (p < 0)
        p = 0;
    cur_pat1 = p + 1;
    if (r == 2)
        apply_pat_on(pat_on[p]);
    else {
        last_on = pack_on();            /* legacy block (or fresh): apply EP_ON to current pattern */
        pat_on[p] = last_on;
    }
    pd_gen1 = 0;
}

const struct core_projdata euc_pd = { 0x50564555u /* 'PVEU' */, EUC_PD_SIZE | CORE_PROJDATA_VARIABLE,
                                      euc_pd_data, euc_pd_loaded };

/* ---- the tick ----------------------------------------------------------- */
static int lens[PV_SYNTH];              /* the tracks' lengths at the last tick with a pattern */
static int have_pattern;                /* the last tick had one: the LED hook reads this */

static void pattern_sync(void)
{
    int p = current_pattern();
    unsigned char mask;
    if (p < 0)
        p = 0;
    if (cur_pat1 && p + 1 != cur_pat1) {
        cur_pat1 = p + 1;
        apply_pat_on(pat_on[p]);
        pv_redraw();
        return;
    }
    if (!cur_pat1)
        cur_pat1 = p + 1;
    mask = pack_on();
    if (mask != last_on || pat_on[p] != mask) {
        pat_on[p] = mask;
        last_on = mask;
        pd_gen1 = 0;
    }
}

void euc_ev_tick(void *ctrl)
{
    struct sq_track info;
    int t;
    (void)ctrl;
    if (!inited)
        init();
    euc_set_reg(reg_now());
    pattern_sync();
    if (euc_gen + 1 != pd_gen1) {       /* a save holds the settings as they are */
        pd_gen1 = euc_gen + 1;
        pdb_store(&pd);
    }
    have_pattern = 0;
    for (t = 0; t < PV_SYNTH; t++) {
        if (sq_track_info(t, &info, sizeof info))
            return;                     /* no pattern yet */
        lens[t] = info.len;
    }
    have_pattern = 1;
    for (t = 0; t < PV_SYNTH; t++)      /* a TRK source: only a change rebuilds */
        euc_set_stored(t, sq_stored(t));
    sq_rearm(euc_tick(lens));
}

/* ---- the step fire (interrupt level) ------------------------------------ */
static int active_on(int t)
{
    int p = current_pattern();
    if (p >= 0 && cur_pat1 && p + 1 != cur_pat1)
        return (pat_on[p] >> t) & 1;
    return euc_tracks[t].on;
}

void euc_ev_trig(int t, int step, int first, unsigned *trig)
{
    int fires;
    (void)first;
    if (!inited || (unsigned)t >= EUC_TRACKS || !active_on(t))
        return;                         /* EUCL off on this pattern: the stored step */
    if ((fires = euc_gate(t, step, sq_clock[t].parity)) < 0)
        return;
    *trig = fires ? *trig | SQ_TRIG : *trig & ~SQ_TRIG;
}

/* ---- the rhythm, for the register's PTCH (pv_rhythm) --------------------- */
static int rhythm_on(int t)
{
    return inited && (unsigned)t < EUC_TRACKS && active_on(t);
}

const struct pv_rhythm euc_rhythm = { rhythm_on };

/* ---- the Mod Menu entry (core_menu): the page on EUCLID ----------------- */
static void menu_open(void *brain, void *ev, int track)
{
    (void)brain; (void)ev; (void)track;   /* the track key held is the active track */
    seqpage_open(0);
}

/* its icon in the Mod Menu's grid (core-dn1 2.3+), 16 rows, bit 15 the left:
 * E(5,8) as a necklace: five beads filled, three open */
static const unsigned short euc_icon[16] = {
    0x0000, 0x0000, 0x01c0, 0x1ddc, 0x15d4, 0x1c1c, 0x0000, 0x380e,
    0x380e, 0x380e, 0x0000, 0x1c1c, 0x1ddc, 0x1d5c, 0x01c0, 0x0000
};

const struct core_menu_item euc_menu = { "EUCLID SEQ", menu_open, CORE_MENU_ICON, euc_icon };

/* ---- the trig-key LEDs -------------------------------------------------- */
/* UI task: the grid view's LED update (1.44 0x4004842c) calls this in place
 * of its note-trig test, stepFlag(trk, step, 1), for each visible trig key
 * (step = page * 16 + key) and draws a key red when it returns 1. The update
 * runs every UI frame and the first LED set in a frame wins (the playhead is
 * set before the keys), so a mask change shows on the next frame.
 * Gated synth track: 1 where the step fires in the current loop; a step that
 * fires with no stored note trig is set blue here, a stored note trig that
 * fires stays stock red, one that does not fire is set half red. Other
 * tracks: the stock answer. */
int euc_led_trig(void *trk, int step)
{
    int stored = ((stepflag_fn)DN_TRACK_HAS_TRIG)(trk, step) & 0xff, t, on, colour;
    void *mgr;
    if (!inited || !have_pattern || !IN_DDR(trk))
        return stored;
    t = *(int *)((char *)trk + DN_TRACK_OBJ_INDEX_OFF);
    if ((unsigned)t >= PV_SYNTH || (unsigned)step >= 64 || !euc_get(t, EP_ON))
        return stored;
    on = (int)((euc_display_mask(t) >> step) & 1);     /* a change: every step at once */
    colour = on && !stored ? DN_LED_BLUE : !on && stored ? DN_LED_RED_HALF : 0;
    if (colour) {
        mgr = (void *)((getter_fn)LEDMGR_AT)();
        if (IN_DDR(mgr))                /* first setter wins: stock's red comes after */
            ((ledset_fn)DN_LED_SET)(mgr, ((ledid_fn)DN_LED_OF_KEY)(step & 15), DN_LED_MODE_ON, colour);
    }
    return on;
}

/* ---- freeze ------------------------------------------------------------- */
/* UI task (the page's FUNC + EUCL off, then YES): freeze track t's loop as
 * the page and LEDs show it into its trigs, as the DN2's FUNC + Euclidean
 * off: a note trig on every step that fires, none on the others (clearTrig,
 * its locks too; lock trigs stay), through the firmware's setTrig/clearTrig
 * (they notify the grid and LEDs). With a register and PTCH ABS or WALK a
 * new trig gets the note it played, with ABS+ or WALK+ every trig does (no chord, as it
 * played); a stored trig kept with ABS or WALK keeps its own. Then EUCL off and
 * PTCH OFF: the trigs hold the melody. The
 * Track object comes from [V] fields only (Project + 0x1184 + 0x38c * the
 * current pattern, + 0x70 + 0x58 * t) and must own track t's data in the
 * working pattern. -> 0, or -1 (nothing written). */
unsigned euc_frozen;                    /* evidence: freezes done */
gen_mask euc_frozen_mask;               /* evidence: the last freeze's loop */

int euc_freeze(int t)
{
    unsigned char *pat = fw_pattern, *proj = fw_project, *trk, *tobj;
    const struct pv_register *r = pv_register[0];
    gen_mask m, next;
    unsigned par;
    int cur, len, s, repl;
    if ((unsigned)t >= PV_SYNTH || !IN_DDR(pat) || !IN_DDR(proj))
        return -1;
    cur = current_pattern();
    if (cur < 0)
        return -1;
    tobj = proj + DN_PROJ_PATTERN0_OFF + DN_PATTERN_OBJ_SIZE * cur + DN_PAT_TRACK0_OFF + DN_TRACK_OBJ_SIZE * t;
    trk = pat + DN_TRACK_STRIDE * t;
    if (*(unsigned char **)(tobj + DN_OBJ_DATA_OFF) != trk || *(int *)(tobj + DN_TRACK_OBJ_INDEX_OFF) != t)
        return -1;
    len = euc_snapshot(t, &m, &next);
    if (len != lens[t])
        return -1;                      /* built for another length: the next tick fixes it */
    par = sq_clock[t].parity & 1;
    repl = r && tur_pitch_all(r->pitch(t));
    for (s = 0; s < len; s++) {
        int has = trk[DN_TR_STEPS + 2 * s + 1] & DN_STEP_TRIG, want = (int)(m >> s & 1), i;
        int note = r ? r->note(t, (next >> s & 1) ? par ^ 1 : par, s) : -1;
        unsigned char *nb = trk + DN_TR_NOTE_LOCK + 8 * s;
        if (want && !has)
            ((trig_fn)DN_SET_TRIG)(tobj, s, 1);     /* a new trig: the step's defaults */
        else if (!want && has)
            ((trig_fn)DN_CLEAR_TRIG)(tobj, s, 0);
        if (want && note >= 0 && (!has || repl)) {
            nb[0] = (unsigned char)note;
            for (i = 1; i < 8; i++)
                nb[i] = 0;
        }
    }
    euc_frozen_mask = m;
    euc_frozen++;
    euc_set(t, EP_ON, 0);
    if (r && r->pitch(t))
        r->baked(t);
    return 0;
}
