/* SPDX-License-Identifier: GPL-2.0-or-later */
/* bactmacro: 8 per-track macros built directly on Digitone mk1 OS 1.44's
 * Breath Controller (BC) and Aftertouch (AT) modulation engines.
 *
 * Zero core_projdata bytes (routings live in stock SoundModConf inside each
 * track's Sound/Kit), zero audio ISR hooks (stock's controller stage smooths
 * BC and AT every 32-sample block), zero firmware patch sites (pure core-dn1
 * event subscriber).
 *
 * UI (Mod Menu > BACT MACROS):
 *   A-D             T1-T4 Breath Controller (0..127; FUNC+turn 4x)
 *   E-H             T1-T4 Aftertouch (0..127; FUNC+turn 4x)
 *   LEVEL turn      move all 8 macros together (push+turn 4x)
 *   A-H push        open stock's MODULATION SETUP for that track's BC/AT
 *                   (NO returns to MACROS; a page key leaves both)
 *   FUNC + A-H push reset that macro to 0
 *   FUNC + LEVEL p  reset all 8 macros to 0
 *   FUNC + COPY     copy all 4 tracks' BC & AT routings (destinations + depths)
 *   FUNC + PASTE    paste BC & AT routings to current pattern (again: undo)
 *   FUNC + CLEAR    clear all 4 tracks' BC & AT routings (again: undo)
 *   NO              close MACROS
 *   PLAY/STOP/REC (without FUNC), T1-T4, FUNC, PTN/BANK, trig 1-16, arrows,
 *   and FUNC+YES/NO pass through to stock while MACROS stays open.
 */
#include "digitone-mk1/core3.h"
#include "target/dn1_144.h"

/* ---- hardware / OS 1.44 addresses ([V] verified in digiemu) ------------ */
#define ENGINE_SET      0x4009c250u /* void (void *base, int track, int val)  */
#define SRAM_AT_SET     0x80004630u /* s16[4]: live AT targets, MIDI * 256    */
#define SRAM_BC_SET     0x80004638u /* s16[4]: live BC targets, MIDI * 256    */

#define BC_OPEN_FN      0x4007f7fau /* void (void *any_data) -> ModSetupView  */
#define AT_OPEN_FN      0x4007eec2u /* void (void *any_data) -> ModSetupView  */
#define VIEW_CTRL       0x41a0a7e0u /* ViewController* (read at menu + 0x64)  */
#define VIEW_LIST       0x41a0a7f4u /* View list sentinel: {prev, next, view} */
#define MOD_SETUP_VT    0x401c8ae4u /* ModSetupView vtable (at *view, +0x0)   */
#define POPUP_VT        0x401c68dcu /* Stock PTN/BANK modal popup vtable      */
#define TITLE_TIMER     0x41a5b6eeu /* u16: UI ticks stock top-bar toast runs */
#define VIEWS_MAX       16u

/* Stock PTN/BANK popup vertical bounds in the 128x64 column-major SSD1306 fb:
 * white border top-down r=19..43 (+1px halo: r=18..44). Horizontal bounds vary
 * per popup (SELECT PTN vs SELECT BANK) and are detected from row r=19. */
#define POP_P0          2           /* page 2 = r 40..47, through page 5 = r 16..23 */
#define POP_PN          4
#define POP_MAX_W       128

#define KIT_SOUND0_OFF  0x60u       /* Sound(t) in KitActive: +0x60 + 0x328*t */
#define SOUND_OBJ_SIZE  0x328u
#define MOD_BC_OFF      0xefu       /* 4 x {s16 depth_8_8, s16 dest_slot}     */
#define MOD_AT_OFF      0xffu
#define MOD_OBJ_BC_OFF  0x1e0u      /* Sound(t)'s BC SoundModConf C++ object  */
#define MOD_OBJ_AT_OFF  0x278u      /* Sound(t)'s AT SoundModConf C++ object  */
#define MOD_VT_SETSLOT  0x50u       /* vtable+0x50: setSlot(obj, slot, word)  */

/* ---- panel key & encoder ids (OS 1.44) --------------------------------- */
#define KEY_PTN         4
#define KEY_BANK        5
#define KEY_RECORD      10
#define KEY_PLAY        11
#define KEY_STOP        12
#define KEY_UP          15
#define KEY_RIGHT       18
#define KEY_TRIG16      (DN_KEY_TRIG1 + 15)
#define KEY_T4          (DN_KEY_T1 + 3)
#define KEY_PUSH_A      46
#define KEY_PUSH_H      53
#define KEY_PUSH_LEVEL  54
#define KEY_REPEAT      8u

#define ENC_A           1
#define ENC_H           8
#define ENC_LEVEL       9

#define TRACKS          4
#define SRCS            2           /* 0 = BC, 1 = AT */
#define SLOTS           4
#define MACRO_MAX       127
#define MSG_TICKS       45          /* ~1.5 s header feedback banner          */

#define IN_DDR(p)       ((uint32_t)(p) >= 0x40000000u && (uint32_t)(p) < 0x48000000u)

typedef void (*engine_set_fn)(void *base, int32_t track, int32_t value);
typedef void (*mod_open_fn)(void *any_data);
typedef void (*select_track_fn)(void *proj_settings, int32_t track);
typedef void (*mod_set_slot_fn)(void *mod_obj, int32_t slot, uint32_t word);

enum {
    MSG_NONE = 0,
    MSG_COPIED,
    MSG_PASTED,
    MSG_UNDO_PASTE,
    MSG_CLEARED,
    MSG_UNDO_CLEAR,
    MSG_EMPTY
};

enum {
    UNDO_NONE = 0,
    UNDO_PASTE,
    UNDO_CLEAR
};

/* ---- state (static, UI task only) -------------------------------------- */
uint8_t macro_on;                   /* 1 while the MACROS page is active      */
uint8_t macro_in_setup;             /* 1 while yielding to stock ModSetupView */
static uint8_t func_held;
static uint8_t level_held;
static uint8_t ptn_held;
static uint8_t bank_held;
static uint8_t swallow_no_release;
static uint8_t swallow_transport;   /* bit 0: REC, bit 1: PLAY, bit 2: STOP   */
static uint8_t dirty;
static uint8_t wipe;
static uint8_t last_popup;
static uint8_t toast_arm;
static uint8_t last_pat1;           /* current pattern 0..127 + 1; 0 = unset  */
static int16_t last_seen[SRCS][TRACKS];
static uint32_t last_pips[SRCS];
static uint8_t last_track1;         /* fw_active_track + 1; 0 = unset (.bss)  */
static uint8_t popup_buf[POP_MAX_W * POP_PN];
static uint8_t popup_x0, popup_x1;
static uint32_t clip_buf[SRCS][TRACKS][SLOTS];
static uint32_t undo_buf[SRCS][TRACKS][SLOTS];
static uint8_t clip_valid;
static uint8_t undo_kind;
static uint8_t undo_pat;
static uint8_t msg_id;
static uint8_t msg_ticks;

/* Double-indirection shim for BC_OPEN_FN / AT_OPEN_FN:
 * &setup_any_data -> &setup_menu_ptr -> setup_dummy_menu (VIEW_CTRL at +0x64). */
static uint32_t setup_dummy_menu[0x70 / 4];
static void *setup_menu_ptr;
static void *setup_any_data;

/* ---- engine helpers ---------------------------------------------------- */
static int16_t s16_be(const uint8_t *p)
{
    return (int16_t)(((uint32_t)p[0] << 8) | (uint32_t)p[1]);
}

static int32_t s32_be(const uint8_t *p)
{
    return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
                     | ((uint32_t)p[2] << 8) | (uint32_t)p[3]);
}

static int current_pattern(void)
{
    const uint8_t *pat = fw_pattern;
    int32_t n;
    if (!IN_DDR(pat))
        return 0;
    n = s32_be(pat + DN_PATDATA_CURPAT_OFF);
    return (n >= 0 && n < 128) ? (int)n : 0;
}

static int toast_up(void)
{
    return *(const volatile uint16_t *)TITLE_TIMER != 0;
}

static volatile int16_t *sram_base(int src)
{
    return (volatile int16_t *)(src == 0 ? SRAM_BC_SET : SRAM_AT_SET);
}

static int macro_read_val(int src, int track)
{
    int32_t raw = (int32_t)sram_base(src)[track];
    int32_t v = (raw + 128) >> 8;
    if (v < 0)
        return 0;
    if (v > MACRO_MAX)
        return MACRO_MAX;
    return (int)v;
}

static void macro_write_val(int src, int track, int val)
{
    if (val < 0)
        val = 0;
    if (val > MACRO_MAX)
        val = MACRO_MAX;
    ((engine_set_fn)ENGINE_SET)((void *)sram_base(src), (int32_t)track, (int32_t)(val << 8));
}

/* -> 1 if a view with vtable `vt` is within the top `limit` entries of VIEW_LIST. */
static int view_is_up(uint32_t vt, uint32_t limit)
{
    const volatile uint32_t *node = (const volatile uint32_t *)VIEW_LIST;
    uint32_t i;
    for (i = 0; i < limit; i++) {
        node = (const volatile uint32_t *)node[1];
        if ((uint32_t)node == VIEW_LIST || !IN_DDR(node))
            return 0;
        if (IN_DDR(node[2]) && *(const volatile uint32_t *)node[2] == vt)
            return 1;
    }
    return 0;
}

static int setup_view_up(void)
{
    return view_is_up(MOD_SETUP_VT, VIEWS_MAX);
}

static int popup_view_up(void)
{
    return view_is_up(POPUP_VT, 2u);
}

/* Check whether stock ModSetupView has popped; if so, resume MACROS. */
static void sync_setup_state(void)
{
    if (macro_in_setup && !setup_view_up()) {
        macro_in_setup = 0;
        dirty = 1;
    }
}

/* Select synth track t (0..3) so stock BC_OPEN/AT_OPEN targets that track. */
static void select_synth_track(int track)
{
    uint8_t *proj = fw_project;
    if (!IN_DDR(proj) || fw_active_track == track)
        return;
    ((select_track_fn)DN_SELECT_TRACK)(proj + DN_PROJ_SETTINGS_OFF, (int32_t)track);
    ((select_track_fn)DN_SELECT_TRACK2)(proj + DN_PROJ_SETTINGS_OFF, (int32_t)track);
}

/* Push stock's genuine MODULATION SETUP view for (src: 0=BC/1=AT, track: 0..3).
 * Must only be called from ev_key (never from ev_tick / drawAll). */
static void open_stock_setup(int src, int track)
{
    setup_dummy_menu[0x64 / 4] = VIEW_CTRL;
    setup_menu_ptr = setup_dummy_menu;
    setup_any_data = &setup_menu_ptr;
    select_synth_track(track);
    ((mod_open_fn)(src == 0 ? BC_OPEN_FN : AT_OPEN_FN))(&setup_any_data);
    macro_in_setup = 1;
    undo_kind = UNDO_NONE;
}

static uint32_t u32_be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
           | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

/* Read all 4 tracks' BC and AT SoundModConf slots (32 x 4 bytes) into dst. */
static int routings_read(uint32_t dst[SRCS][TRACKS][SLOTS])
{
    uint8_t *proj = fw_project;
    int s, t, i;
    if (!IN_DDR(proj))
        return 0;
    for (t = 0; t < TRACKS; t++) {
        const uint8_t *snd_obj = proj + DN_PROJ_KITACTIVE_OFF + KIT_SOUND0_OFF
                                 + SOUND_OBJ_SIZE * (uint32_t)t;
        const uint8_t *snd_data = *(const uint8_t *const *)(snd_obj + DN_OBJ_DATA_OFF);
        if (!IN_DDR(snd_data))
            return 0;
        for (s = 0; s < SRCS; s++) {
            const uint8_t *base = snd_data + (s == 0 ? MOD_BC_OFF : MOD_AT_OFF);
            for (i = 0; i < SLOTS; i++)
                dst[s][t][i] = u32_be(base + 4u * (uint32_t)i);
        }
    }
    return 1;
}

/* Write all 4 tracks' BC and AT SoundModConf slots via stock SoundModConf::setSlot
 * (vtable+0x50), which updates KitActive, syncs the audio engine, and marks dirty.
 * Pass src_buf == 0 to clear all 32 slots to 0. */
static void routings_write(const uint32_t src_buf[SRCS][TRACKS][SLOTS])
{
    uint8_t *proj = fw_project;
    int s, t, i;
    if (!IN_DDR(proj))
        return;
    for (t = 0; t < TRACKS; t++) {
        uint8_t *snd_obj = proj + DN_PROJ_KITACTIVE_OFF + KIT_SOUND0_OFF
                           + SOUND_OBJ_SIZE * (uint32_t)t;
        for (s = 0; s < SRCS; s++) {
            uint8_t *mod_obj = snd_obj + (s == 0 ? MOD_OBJ_BC_OFF : MOD_OBJ_AT_OFF);
            uint32_t vt = *(const uint32_t *)mod_obj;
            uint32_t fn;
            if (!IN_DDR(vt))
                continue;
            fn = *(const uint32_t *)(vt + MOD_VT_SETSLOT);
            if (!IN_DDR(fn))
                continue;
            for (i = 0; i < SLOTS; i++) {
                uint32_t word = src_buf ? src_buf[s][t][i] : 0u;
                ((mod_set_slot_fn)fn)(mod_obj, (int32_t)i, word);
            }
        }
    }
}

static void show_msg(uint8_t id)
{
    msg_id = id;
    msg_ticks = MSG_TICKS;
    dirty = 1;
}

/* Read track's SoundModConf slot status:
 *   0 = empty (dest <= 0), 1 = routed with depth 0, 2 = routed with depth != 0 */
static int slot_state(int src, int track, int slot)
{
    uint8_t *proj = fw_project;
    const uint8_t *snd_obj;
    const uint8_t *snd_data;
    const uint8_t *p;
    int16_t depth, dest;
    if (!IN_DDR(proj))
        return 0;
    snd_obj = proj + DN_PROJ_KITACTIVE_OFF + KIT_SOUND0_OFF + SOUND_OBJ_SIZE * (uint32_t)track;
    snd_data = *(const uint8_t *const *)(snd_obj + DN_OBJ_DATA_OFF);
    if (!IN_DDR(snd_data))
        return 0;
    p = snd_data + (src == 0 ? MOD_BC_OFF : MOD_AT_OFF) + 4u * (uint32_t)slot;
    depth = s16_be(p);
    dest = s16_be(p + 2);
    if (dest <= 0)
        return 0;
    return depth != 0 ? 2 : 1;
}

/* ---- keys (UI task, ev_key) -------------------------------------------- */
static void leave(void)
{
    macro_on = 0;
    macro_in_setup = 0;
    level_held = 0;
    msg_ticks = 0;
    wipe = 1;
}

/* Keys that pass straight through to stock while MACROS stays open.
 * Transport keys pass through only without FUNC; FUNC+REC/PLAY/STOP are
 * COPY/CLEAR/PASTE for the 4-track BC/AT routings. */
static int stock_stays(int id, uint32_t flags)
{
    int func = (int)((flags & 2u) != 0);
    return (!func && (id == KEY_PLAY || id == KEY_STOP || id == KEY_RECORD))
           || id == DN_KEY_FUNC
           || (id >= DN_KEY_T1 && id <= KEY_T4)
           || id == KEY_PTN || id == KEY_BANK
           || (id >= DN_KEY_TRIG1 && id <= KEY_TRIG16)
           || (id >= KEY_UP && id <= KEY_RIGHT)
           || (func && (id == DN_KEY_YES || id == DN_KEY_NO));
}

int32_t macro_key(void *brain, void *ev)
{
    int32_t id = *(int32_t *)((uint8_t *)ev + DN_KEY_ID_OFF);
    uint32_t flags = *(uint32_t *)((uint8_t *)ev + DN_KEY_FLAGS_OFF);
    int press = (int)(flags & 1u);
    int func = (int)((flags & 2u) != 0);
    int repeat = (int)((flags & KEY_REPEAT) != 0);
    (void)brain;

    if (id == DN_KEY_FUNC && !repeat) {
        func_held = (uint8_t)press;
        if (macro_on && !macro_in_setup)
            dirty = 1;
    }
    if (id == KEY_PTN && !repeat) {
        ptn_held = (uint8_t)press;
        if (macro_on && !macro_in_setup)
            dirty = 1;
    }
    if (id == KEY_BANK && !repeat) {
        bank_held = (uint8_t)press;
        if (macro_on && !macro_in_setup)
            dirty = 1;
    }

    if (!macro_on) {
        if (swallow_no_release && id == DN_KEY_NO && !press) {
            swallow_no_release = 0;
            return 1;
        }
        if (swallow_transport && !press && id >= KEY_RECORD && id <= KEY_STOP) {
            uint8_t bit = (uint8_t)(1u << (id - KEY_RECORD));
            if (swallow_transport & bit) {
                swallow_transport &= (uint8_t)~bit;
                return 1;
            }
        }
        return 0;
    }

    sync_setup_state();

    if (macro_in_setup) {
        /* While stock's ModSetupView is on top, let it handle every key.
         * If the user hits a page key (TRIG..LFO), close MACROS too so
         * stock lands cleanly on that page instead of snapping back. */
        if (press && !repeat && id >= DN_KEY_TRIG && id <= DN_KEY_LFO) {
            macro_on = 0;
            macro_in_setup = 0;
        }
        return 0;
    }

    /* Consume release of a transport key whose press was taken as FUNC+COPY/CLEAR/PASTE,
     * even if FUNC was let go first. */
    if (id >= KEY_RECORD && id <= KEY_STOP) {
        uint8_t bit = (uint8_t)(1u << (id - KEY_RECORD));
        if (!press && (swallow_transport & bit)) {
            swallow_transport &= (uint8_t)~bit;
            return 1;
        }
        if (func) {
            if (press && !repeat) {
                int pat = current_pattern();
                swallow_transport |= bit;
                if (id == KEY_RECORD) {
                    /* FUNC + COPY: snapshot all 4 tracks' BC + AT routings */
                    if (routings_read(clip_buf)) {
                        clip_valid = 1;
                        undo_kind = UNDO_NONE;
                        show_msg(MSG_COPIED);
                    }
                } else if (id == KEY_STOP) {
                    /* FUNC + PASTE (second press: UNDO PASTE) */
                    if (undo_kind == UNDO_PASTE && undo_pat == (uint8_t)pat) {
                        routings_write(undo_buf);
                        undo_kind = UNDO_NONE;
                        show_msg(MSG_UNDO_PASTE);
                    } else if (!clip_valid) {
                        show_msg(MSG_EMPTY);
                    } else if (routings_read(undo_buf)) {
                        undo_kind = UNDO_PASTE;
                        undo_pat = (uint8_t)pat;
                        routings_write(clip_buf);
                        show_msg(MSG_PASTED);
                    }
                } else if (id == KEY_PLAY) {
                    /* FUNC + CLEAR (second press: UNDO CLEAR) */
                    if (undo_kind == UNDO_CLEAR && undo_pat == (uint8_t)pat) {
                        routings_write(undo_buf);
                        undo_kind = UNDO_NONE;
                        show_msg(MSG_UNDO_CLEAR);
                    } else if (routings_read(undo_buf)) {
                        undo_kind = UNDO_CLEAR;
                        undo_pat = (uint8_t)pat;
                        routings_write(0);
                        show_msg(MSG_CLEARED);
                    }
                }
            }
            return 1;
        }
    }

    if (stock_stays((int)id, flags)) {
        if (func && press && !repeat && (id == DN_KEY_YES || id == DN_KEY_NO)) {
            toast_arm = 1;
            msg_ticks = 0;
        }
        return 0;
    }

    if (id == DN_KEY_NO) {
        if (popup_view_up())
            return 0;               /* let stock cancel the PTN/BANK popup (press & release) */
        if (press && !repeat) {
            leave();
            swallow_no_release = 1;
        }
        return 1;
    }

    if (id >= KEY_PUSH_A && id <= KEY_PUSH_H) {
        if (press && !repeat) {
            int k = (int)(id - KEY_PUSH_A);
            int src = k >> 2;
            int trk = k & 3;
            if (func) {
                macro_write_val(src, trk, 0);
                dirty = 1;
            } else {
                open_stock_setup(src, trk);
            }
        }
        return 1;
    }

    if (id == KEY_PUSH_LEVEL) {
        if (!repeat)
            level_held = (uint8_t)press;
        if (func && press && !repeat) {
            int s, t;
            for (s = 0; s < SRCS; s++)
                for (t = 0; t < TRACKS; t++)
                    macro_write_val(s, t, 0);
            dirty = 1;
        }
        return 1;
    }

    /* Any other key (page keys TRIG..LFO, SETTINGS, etc.): close MACROS and
     * let stock handle it. */
    if (press && !repeat)
        leave();
    return 0;
}

/* ---- encoders (UI task, ev_enc) ---------------------------------------- */
int32_t macro_enc(void *brain, void *ev)
{
    int32_t n = *(int32_t *)((uint8_t *)ev + DN_KEY_ID_OFF);
    int32_t d = *(int32_t *)((uint8_t *)ev + DN_KEY_FLAGS_OFF);
    int k, src, trk, step, v;
    (void)brain;

    if (!macro_on)
        return 0;
    sync_setup_state();
    if (macro_in_setup)
        return 0;

    if (n == ENC_LEVEL) {
        int s, t;
        step = level_held ? 4 : 1;
        for (s = 0; s < SRCS; s++)
            for (t = 0; t < TRACKS; t++)
                macro_write_val(s, t, macro_read_val(s, t) + (int)d * step);
        dirty = 1;
        return 1;
    }
    if (n < ENC_A || n > ENC_H)
        return 0;

    step = func_held ? 4 : 1;

    k = (int)(n - ENC_A);
    src = k >> 2;
    trk = k & 3;
    v = macro_read_val(src, trk) + (int)d * step;
    macro_write_val(src, trk, v);
    dirty = 1;
    return 1;
}

/* ---- track-key hold (UI task, ev_hold) --------------------------------- */
int32_t macro_hold(void *brain, void *ev, int32_t track)
{
    (void)brain; (void)ev; (void)track;
    return (macro_on && !macro_in_setup) ? 1 : 0;
}

static uint32_t slot_mask(int src)
{
    uint32_t m = 0;
    int t, s;
    for (t = 0; t < TRACKS; t++)
        for (s = 0; s < SLOTS; s++)
            m = (m << 2) | (uint32_t)slot_state(src, t, s);
    return m;
}

/* ---- tick (UI task, ev_tick) ------------------------------------------- */
void macro_tick(void *ctrl)
{
    int s, t;
    if (!macro_on) {
        if (wipe) {
            *((uint8_t *)ctrl + 0x20) = 1;
            wipe = 0;
        }
        return;
    }
    sync_setup_state();
    if (macro_in_setup)
        return;

    /* Reflect external MIDI CC2/AT updates, active track switches, kit/pattern
     * changes, and stock PTN/BANK popup or top-bar toast transitions live. */
    {
        uint8_t pop = (uint8_t)popup_view_up();
        uint8_t pat1 = (uint8_t)(current_pattern() + 1);
        if (pop != last_popup) {
            last_popup = pop;
            dirty = 1;
        }
        if (toast_arm && !toast_up()) {
            toast_arm = 0;
            dirty = 1;
        }
        if (pat1 != last_pat1) {
            last_pat1 = pat1;
            undo_kind = UNDO_NONE;
            msg_ticks = 0;
            dirty = 1;
        }
        if (msg_ticks > 0) {
            msg_ticks--;
            if (msg_ticks == 0)
                dirty = 1;
        }
    }
    if ((uint8_t)(fw_active_track + 1) != last_track1) {
        last_track1 = (uint8_t)(fw_active_track + 1);
        dirty = 1;
    }
    for (s = 0; s < SRCS; s++) {
        const volatile int16_t *base = sram_base(s);
        uint32_t pm = slot_mask(s);
        if (pm != last_pips[s]) {
            last_pips[s] = pm;
            dirty = 1;
        }
        for (t = 0; t < TRACKS; t++) {
            int16_t cur = base[t];
            if (cur != last_seen[s][t]) {
                last_seen[s][t] = cur;
                dirty = 1;
            }
        }
    }
    if (dirty) {
        *((uint8_t *)ctrl + 0x20) = 1;
        dirty = 0;
    }
}

/* ---- screen (UI task, ev_draw; y grows upward, 63 top) ----------------- */
static const char *const msg_str[] = {
    "",
    "COPIED MACROS",
    "PASTED MACROS",
    "UNDO PASTE",
    "CLEARED MACROS",
    "UNDO CLEAR",
    "NOTHING COPIED"
};

/* Invert a rounded pill box [x0..x1] x [54..63] (stock Digitone header style). */
static void finish_pill(void *bmp, int x0, int x1)
{
    fw_fillrect(bmp, x0, 54, x1, 63, -1);
    fw_fillrect(bmp, x0, 63, x0, 63, 0);
    fw_fillrect(bmp, x1, 63, x1, 63, 0);
    fw_fillrect(bmp, x0, 54, x0, 54, 0);
    fw_fillrect(bmp, x1, 54, x1, 54, 0);
}

static void draw_header(void *bmp)
{
    int pat = current_pattern();
    char bank = (char)('A' + (pat >> 4));

    /* Left pattern pill (x 0..17, y 54..63), black on rounded white box */
    if (bank_held)
        fw_textbox(bmp, fw_font5, 9, 57, 1, 0, "XXX", "%c--", bank);
    else if (ptn_held)
        fw_textbox(bmp, fw_font5, 9, 57, 1, 0, "XXX", "%c??", bank);
    else
        fw_textbox(bmp, fw_font5, 9, 57, 1, 0, "XXX", "%c%02d", bank, (pat & 15) + 1);
    finish_pill(bmp, 0, 17);

    /* Right title pill (x 20..127, y 54..63), stock title font */
    if (msg_ticks > 0 && msg_id < (uint8_t)(sizeof(msg_str) / sizeof(msg_str[0]))) {
        fw_textf(bmp, fw_font_title, 23, 56, -1, "%s", msg_str[msg_id]);
    } else if (func_held) {
        fw_textf(bmp, fw_font5, 23, 57, -1, "PUSH=0  CPY/PST/CLR");
    } else {
        fw_textf(bmp, fw_font_title, 23, 56, -1, "BACT MACROS");
    }
    finish_pill(bmp, 20, 127);
}

/* Preserve stock's centered PTN/BANK popup box from the framebuffer before
 * MACROS clears the screen, then composite it back on top. Finds the exact
 * box width from the longest white run on its top border row (r=19, page 5 bit 3). */
static void popup_save(const uint8_t *fb)
{
    int x, p, i = 0;
    int best_s = 15, best_l = 0, cur_s = 0, cur_l = 0;
    for (x = 0; x < 128; x++) {
        if (fb[5 + 8 * x] & 0x08u) {
            if (!cur_l)
                cur_s = x;
            cur_l++;
            if (cur_l > best_l) {
                best_l = cur_l;
                best_s = cur_s;
            }
        } else {
            cur_l = 0;
        }
    }
    if (best_l < 40) {
        popup_x0 = 1;
        popup_x1 = 0;               /* empty: skip restore */
        return;
    }
    popup_x0 = (uint8_t)(best_s > 0 ? best_s - 1 : 0);
    popup_x1 = (uint8_t)(best_s + best_l < 128 ? best_s + best_l : 127);
    for (x = popup_x0; x <= popup_x1; x++)
        for (p = 0; p < POP_PN; p++)
            popup_buf[i++] = fb[(POP_P0 + p) + 8 * x];
}

static void popup_restore(uint8_t *fb)
{
    static const uint8_t mask[POP_PN] = { 0x1fu, 0xffu, 0xffu, 0xfcu };
    int x, p, i = 0;
    if (popup_x0 > popup_x1)
        return;
    for (x = popup_x0; x <= popup_x1; x++)
        for (p = 0; p < POP_PN; p++) {
            int idx = (POP_P0 + p) + 8 * x;
            uint8_t m = mask[p];
            fb[idx] = (uint8_t)((fb[idx] & ~m) | (popup_buf[i++] & m));
        }
}

static void draw_cell(void *bmp, int src, int trk)
{
    int x0 = 15 + 28 * trk;
    int x1 = x0 + 25;               /* 26px wide column */
    int cx = x0 + 13;
    int y_top = src == 0 ? 39 : 15;
    int y_bar = src == 0 ? 32 : 8;
    int y_pip = src == 0 ? 27 : 3;
    int val = macro_read_val(src, trk);
    int fill = (23 * val + 63) / MACRO_MAX;
    int s;

    /* Value 0..127 */
    fw_textbox(bmp, fw_font5, cx, y_top, 1, 0, "XXX", "%d", val);

    /* 26x5 framed bar */
    fw_framerect(bmp, x0, y_bar, x1, y_bar + 4, 1);
    if (val > 0)
        fw_fillrect(bmp, x0 + 1, y_bar + 1, x0 + 1 + fill, y_bar + 3, 1);

    /* 4 slot routing pips: solid = active (depth!=0), hollow = depth 0, dash = empty */
    for (s = 0; s < SLOTS; s++) {
        int px = x0 + 2 + 6 * s;
        int st = slot_state(src, trk, s);
        if (st == 2)
            fw_fillrect(bmp, px, y_pip, px + 3, y_pip + 2, 1);
        else if (st == 1)
            fw_framerect(bmp, px, y_pip, px + 3, y_pip + 2, 1);
        else
            fw_fillrect(bmp, px + 1, y_pip + 1, px + 2, y_pip + 1, 1);
    }
}

void macro_draw(void *bmp, void *ctrl)
{
    int t, s;
    int32_t act = fw_active_track;
    int has_popup, has_toast;
    uint8_t *fb;
    (void)ctrl;

    if (!macro_on)
        return;
    sync_setup_state();
    if (macro_in_setup)
        return;

    fb = *(uint8_t *const *)((const uint8_t *)bmp + 0x10);
    has_popup = popup_view_up() && IN_DDR(fb);
    has_toast = toast_arm && toast_up();
    if (has_popup)
        popup_save(fb);

    /* When a stock top-bar toast is active (FUNC+YES/NO, copy/paste/clear),
     * leave stock's header strip (y = 54..63) intact so the user sees it. */
    if (has_toast) {
        fw_fillrect(bmp, 0, 0, 127, 53, 0);
    } else {
        fw_fillrect(bmp, 0, 0, 127, 63, 0);
        draw_header(bmp);
    }

    /* Track column labels T1..T4, active track underlined */
    for (t = 0; t < TRACKS; t++) {
        int x0 = 15 + 28 * t;
        int cx = x0 + 13;
        fw_textbox(bmp, fw_font5, cx, 48, 1, 0, "XX", "T%d", t + 1);
        if (t == act)
            fw_fillrect(bmp, x0 + 6, 46, x0 + 19, 46, 1);
    }

    /* Row labels + vertical divider */
    fw_textf(bmp, fw_font5, 2, 33, -1, "BC");
    fw_textf(bmp, fw_font5, 2, 9, -1, "AT");
    fw_fillrect(bmp, 12, 2, 12, 46, 1);

    for (s = 0; s < SRCS; s++)
        for (t = 0; t < TRACKS; t++)
            draw_cell(bmp, s, t);

    if (has_popup)
        popup_restore(fb);
}

/* ---- Mod Menu entry (core_menu) ---------------------------------------- */
static void menu_open(void *brain, void *ev, int32_t track)
{
    int s, t;
    (void)brain; (void)ev; (void)track;
    macro_on = 1;
    macro_in_setup = 0;
    level_held = 0;
    last_track1 = (uint8_t)(fw_active_track + 1);
    last_pat1 = (uint8_t)(current_pattern() + 1);
    last_popup = (uint8_t)popup_view_up();
    toast_arm = 0;
    msg_ticks = 0;
    for (s = 0; s < SRCS; s++) {
        last_pips[s] = slot_mask(s);
        for (t = 0; t < TRACKS; t++)
            last_seen[s][t] = sram_base(s)[t];
    }
    dirty = 1;
}

/* 16x16 icon: 2x4 macro meters split by a dotted rule */
static const uint16_t macro_icon[16] = {
    0x0000, 0x7777, 0x7557, 0x7577, 0x7577, 0x7777, 0x0000, 0xaaaa,
    0x0000, 0x7777, 0x5755, 0x5775, 0x7775, 0x7777, 0x0000, 0x0000
};

const struct core_menu_item macro_menu = {
    "BACT MACROS", menu_open, CORE_MENU_ICON, macro_icon
};
