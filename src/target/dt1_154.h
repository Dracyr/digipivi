/* SPDX-License-Identifier: GPL-2.0-or-later
 * Digitakt mk1 MAIN OS 1.54: sequencer / pattern / UI addresses for mods.
 * Evidence and tags: docs/findings/dt1-154-sequencer.md
 *   [V] verified two ways (disassembly + emulator), [D] read once in disassembly.
 * Only valid for main OS sha256 5c58bf9e...31a2. All calls are cdecl
 * (args on the stack, d0-d1/a0-a1 scratch, result in d0).
 */
#ifndef DT1_154_H
#define DT1_154_H

/* ---- object graph ---------------------------------------------------- */
#define DT_PROJECT_PP          0x421fab90u /* [V] Project** (heap singleton)          */
#define DT_GET_PROJECT         0x40138882u /* [D] Project* getProject(void)           */
#define DT_PROJ_SETTINGS_OFF   0x30        /* [V] ProjectSettings object in Project   */
#define DT_PROJ_PATTERN0_OFF   0xafc       /* [V] Pattern objects: +0xafc + 0x64c*n   */
#define DT_PATTERN_OBJ_SIZE    0x64c       /* [V] 128 Pattern objects                 */
#define DT_PAT_TRACK0_OFF      0x70        /* [V] Track objects: +0x70 + 0x58*t       */
#define DT_TRACK_OBJ_SIZE      0x58        /* [V] 16 tracks, 0-7 audio, 8-15 MIDI     */
#define DT_PAT_SETTINGS_OFF    0x2c        /* [V] PatternSettings object in Pattern   */
#define DT_PAT_PLOCKS_OFF      0x5f0       /* [V] PatternParamLocks object in Pattern */
#define DT_OBJ_DATA_OFF        0x10        /* [V] any model object: data ptr at +0x10 */
#define DT_TRACK_OBJ_INDEX_OFF 0x38        /* [V] Track: s32 track index              */

#define DT_PROJ_ACTIVE_TRACK   0x400157bcu /* [V] Track* (Project*): active track of current pattern */
#define DT_PROJ_CUR_PATTERN    0x40015786u /* [D] Pattern* (Project*)                 */
#define DT_PATTERN_TRACK       0x40012a02u /* [D] Track* (Pattern*, int t)            */

/* ---- active track ---------------------------------------------------- */
#define DT_PROJSET_DATA        0x4197c6acu /* [V] ProjectSettings data (static)       */
#define DT_ACTIVE_TRACK        0x4197c6b4u /* [V] s32 active track 0..15 (read only!) */
#define DT_SELECT_TRACK        0x400204e0u /* [V] void (ProjectSettings*, int t); notifies */

/* ---- working pattern buffer (pattern_t) ------------------------------ */
#define DT_PATDATA_PP          0x4199ec38u /* [V] pattern_t* of the active pattern    */
#define DT_TRACK_STRIDE        911         /* [V] sizeof(track_t), 16 at pattern_t+0  */
#define DT_PATDATA_PLOCKS_OFF  0x38f0      /* [V] p-lock data, 6965 bytes per track   */
#define DT_PLOCK_TRACK_STRIDE  6965        /* [D] lock(t,s,p) = s16 @ +t*6965+s*108+p*2, -1 none, p<53 */
#define DT_PATDATA_SETTINGS_OFF 0x1ec40    /* [V] PatternSettings data                */
#define DT_PATDATA_CURPAT_OFF  0x1ec64     /* [D] s32 current pattern 0..127          */

/* track_t offsets (from track base = *DT_PATDATA_PP + t*911) */
#define DT_TR_STEPS            0x000 /* [V] u16[64] step flag words                   */
#define DT_TR_VEL_LOCK         0x080 /* [D] s8[64], -1 = default 0x380                */
#define DT_TR_LEN_LOCK         0x0c0 /* [D] s8[64], -1 = default 0x381                */
#define DT_TR_MICROTIME        0x100 /* [D] s8[64], +-23                              */
#define DT_TR_COND             0x200 /* [D] s8[64] trig condition, -1 = none          */
#define DT_TR_NOTE1_LOCK       0x280 /* [D] s8[64], -1 = default 0x384 (MIDI: +0x2c0/0x300/0x340) */
#define DT_TR_DEF_VEL          0x380 /* [D] u8                                        */
#define DT_TR_DEF_LEN          0x381 /* [D] u8                                        */
#define DT_TR_DEF_TRIGBITS     0x382 /* [D] u16, bits 0x80/0x200/0x400                */
#define DT_TR_DEF_NOTE         0x384 /* [D] u8[4]                                     */
#define DT_TR_LENGTH           0x388 /* [D] s16 per-track length (per-track scale mode) */
#define DT_TR_SCALE            0x38b /* [D] s8 per-track scale index                  */
#define DT_TR_PROB             0x38c /* [D] s8 default trig probability               */

/* step flag word bits */
#define DT_STEP_TRIG           0x0001 /* [V] trig present: the sequencer tests this   */
#define DT_STEP_LOCKTRIG_MASK  0x6801 /* [V] value a FUNC+step lock trig gets          */
#define DT_STEP_NOTETRIG_VAL   0x0281 /* [V] value a plain grid trig got (track defaults) */

/* PatternSettings data offsets */
#define DT_PS_TEMPO_X120       0x12  /* [D] u16 BPM*120                               */
#define DT_PS_LENGTH           0x14  /* [D] s16 master length                         */
#define DT_PS_SCALE_MODE       0x19  /* [D] s8, 1 = per-track                         */
#define DT_PS_MASTER_SCALE     0x1a  /* [D] s8                                        */

/* ---- trig editing (use these, not raw writes: they notify the UI) ---- */
#define DT_SET_TRIG            0x400261c2u /* [V] void (Track*, int step, bool on)    */
#define DT_SET_LOCK_TRIG       0x4002622au /* [V] void (Track*, int step, bool on)    */
#define DT_CLEAR_TRIG          0x400262c8u /* [D] void (Track*, int step, bool)       */
#define DT_SET_STEP_FLAGS      0x40026050u /* [V] void (Track*, int step, u16 mask, bool set) */
#define DT_TRACK_LENGTH        0x40024700u /* [D] int (Track*)                        */
#define DT_TRACK_COPY          0x400268c4u /* [V] bool (Track*)                       */
#define DT_TRACK_PASTE         0x400277f2u /* [V] bool (Track*, 1)                    */
#define DT_TRACK_CLEAR         0x400279e6u /* [V] bool (Track*, 1)                    */
#define DT_TRACK_UNDO          0x40027360u /* [V] bool (Track*, kind) 1 clear, 2 paste */

/* ---- pattern save / reload (FUNC+YES / FUNC+NO) ---------------------- */
#define DT_PATTERN_SAVE        0x40016b16u /* [V] (Project*, toTemp, ptn, seq, kit) dispatch only */
#define DT_PATTERN_RELOAD      0x40017c16u /* [V] (Project*, fromTemp, ptn, seq, kit) dispatch only */

/* ---- UI --------------------------------------------------------------- */
#define DT_VIEW_INVALIDATE     0x400c9a3au /* [D] void (View*)                        */
#define DT_VIEW_LEDS_DIRTY     0x400c9a72u /* [D] void (View*)                        */
#define DT_VIEW_POPUP          0x400c9b3eu /* [D] (View*, std::string*, 0)           */
#define DT_STATUS_MSG          0x40093ab0u /* [V] (obj, const char*)                  */
#define DT_KEYDISP             0x400084feu /* [D] top-level key dispatcher (core ev_key site) */
#define DT_MAINSCREEN_KEY      0x4002dea6u /* [V] MainScreenView::consumeKeyEvent     */
#define DT_KEY_ID_OFF          12          /* [V] KeyEvent: s32 key id                */
#define DT_KEY_FLAGS_OFF       16          /* [V] bit0 pressed, bit1 FUNC, bit3 repeat */
#define DT_KEY_YES             12          /* [V] */
#define DT_KEY_NO              13          /* [V] */
#define DT_KEY_TRIG1           24          /* [V] trig n = 23+n                       */

/* ---- sequencer -------------------------------------------------------- */
#define DT_TRANSPORT_STATE     0x4199ec2cu /* [V] u32: 1 playing, 2 stopped (1.53: 0x4199dc2c) */
#define DT_MASTER_STEP         0x4199ec30u /* [V] u8 (1.53: 0x4199dc30)               */
#define DT_TICK_IN_STEP        0x4199ec31u /* [V] u8 (1.53: 0x4199dc31)               */
#define DT_TRACK_PLAYHEADS     0x4199ebfcu /* [D] u8[16] per-track step               */
#define DT_SEQ_TICK_ISR        0x4006e75au /* [D] unchanged from 1.53                 */
#define DT_SEQ_MAIN_ISR        0x4007041cu /* [D] main sequencer tick (rte)           */
#define DT_AUDIO_STEP_FIRE     0x4006f4beu /* [V] interrupt level; tests step & 1     */
#define DT_MIDI_STEP_FIRE      0x4006f846u /* [V] interrupt level                     */

#endif /* DT1_154_H */
