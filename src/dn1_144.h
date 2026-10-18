/* SPDX-License-Identifier: GPL-2.0-or-later
 * Digitone mk1 MAIN OS 1.44: sequencer / pattern / UI / modulation addresses for mods.
 * Evidence and tags: docs/findings/dn1-144-sequencer.md
 *   [V] verified two ways, [D] read once in disassembly (or ported by byte signature
 *   from 1.43 where it was run; see src/dn1_143.h for the values run in digiemu).
 * Only valid for main OS sha256 fce648a9...68e4. All calls are cdecl
 * (args on the stack, d0-d1/a0-a1 scratch, result in d0).
 * Same macro names as src/dt1_154.h where the concept is the same.
 * Code addresses that did not move 1.43->1.44 were read in the 1.44 image itself
 * and run in 1.43; RAM moved +0x1000 (1.44 = 1.43 + 0x1000).
 */
#ifndef DN1_144_H
#define DN1_144_H

/* ---- object graph ---------------------------------------------------- */
#define DN_PROJECT_PP          0x419f0de0u /* [D] Project** (1.43 0x419efde0 [V])        */
#define DN_GET_PROJECT         0x40149fbau /* [D] Project* getProject(void), allocs 0x37590 */
#define DN_PROJ_SETTINGS_OFF   0x30        /* [V] ProjectSettings object in Project       */
#define DN_PROJ_KITACTIVE_OFF  0x250       /* [V] KitActive object in Project             */
#define DN_PROJ_PATTERN0_OFF   0x1184      /* [V] Pattern objects: +0x1184 + 0x38c*n      */
#define DN_PATTERN_OBJ_SIZE    0x38c       /* [V] 128 Pattern objects                     */
#define DN_PAT_TRACK0_OFF      0x70        /* [V] Track objects: +0x70 + 0x58*t           */
#define DN_TRACK_OBJ_SIZE      0x58        /* [V] 8 tracks: 0-3 synth, 4-7 MIDI           */
#define DN_NUM_TRACKS          8
#define DN_PAT_SETTINGS_OFF    0x2c        /* [V] PatternSettings object in Pattern       */
#define DN_PAT_PLOCKS_OFF      0x330       /* [V] PatternParamLocks object in Pattern     */
#define DN_OBJ_DATA_OFF        0x10        /* [V] any model object: data ptr at +0x10     */
#define DN_TRACK_OBJ_INDEX_OFF 0x38        /* [V] Track: s32 track index                  */
#define DN_TRACK_OBJ_PLOCKS_OFF 0x2c       /* [V] Track: PatternParamLocks*               */
#define DN_TRACK_OBJ_PATTERN_OFF 0x3c      /* [V] Track: owning Pattern*                  */

#define DN_PROJ_ACTIVE_TRACK   0x40025c8cu /* [V] Track* (Project*): active track, current pattern */
#define DN_PROJ_CUR_PATTERN    0x40025c56u /* [D] Pattern* (Project*)                     */
#define DN_PATTERN_TRACK       0x4002325eu /* [D] Track* (Pattern*, int t)                */

/* ---- active track ---------------------------------------------------- */
#define DN_PROJSET_DATA        0x41368cd8u /* [D] ProjectSettings data (1.43 0x41367cd8 [V]) */
#define DN_ACTIVE_TRACK        0x41368ce0u /* [D] s32 active track 0..7, read only (1.43 0x41367ce0 [V]) */
#define DN_GET_ACTIVE_TRACK    0x4002c6bau /* [D] int (ProjectSettings*)                  */
#define DN_SELECT_TRACK        0x4002ffaeu /* [V] void (ProjectSettings*, int t); notifies; the T-key path calls this, then 0x4002ff18 */
#define DN_SELECT_TRACK2       0x4002ff18u /* [V] twin setter, same body                  */

/* ---- working pattern buffer (pattern_t) ------------------------------ */
#define DN_PATDATA_PP          0x4138f214u /* [V] pattern_t* active pattern (1.43 0x4138e214) */
#define DN_TRACK_STRIDE        976         /* [V] sizeof(track_t) 0x3d0, 8 at pattern_t+0 */
#define DN_PATDATA_PLOCKS_OFF  0x1e80      /* [V] p-lock data, 10319 bytes per track      */
#define DN_PLOCK_TRACK_STRIDE  10319       /* [D] lock(t,s,p) = s16 @ +t*10319+s*160+p*2, -1 none, p<79 */
#define DN_PATDATA_SETTINGS_OFF 0x160f8    /* [V] PatternSettings data                    */
#define DN_PATDATA_CURPAT_OFF  0x16119     /* [V] s32 (unaligned) current pattern 0..127  */

/* track_t offsets (from track base = *DN_PATDATA_PP + t*976) */
#define DN_TR_STEPS            0x000 /* [V] u16[64] step flag words                   */
#define DN_TR_VEL_LOCK         0x080 /* [D] s8[64], -1 = default                      */
#define DN_TR_LEN_LOCK         0x0c0 /* [D] s8[64], -1 = default                      */
#define DN_TR_MICROTIME        0x100 /* [D] s8[64], +-23                              */
#define DN_TR_COND             0x140 /* [D] s8[64] trig condition, -1 = none (then prob 0x3c8) */
#define DN_TR_NOTE_LOCK        0x1c0 /* [D] s8[64][8], per step 8 bytes (notes/chord) */
#define DN_TR_DEF_NOTE1        0x3c0 /* [V] u8 default note (60); live-euclid.md. Was labelled DEF_VEL */
#define DN_TR_DEF_VEL          0x3c1 /* [V] u8 default velocity (100)                 */
#define DN_TR_DEF_LEN          0x3c2 /* [V] u8 default length (14)                    */
#define DN_TR_DEF_TRIGBITS     0x3c3 /* [D] u16 (unaligned), bits 9/10 = FLT.T/LFO.T defaults */
#define DN_TR_LENGTH           0x3c5 /* [V] s16 (unaligned) per-track length          */
#define DN_TR_SCALE            0x3c7 /* [D] s8 per-track scale index                  */
#define DN_TR_PROB             0x3c8 /* [V] s8 default trig probability (100)         */
/* the KEYBOARD page's setup, per track (pasted/cleared with the track's note config)
 * [V] poked in digiemu, the page shows it; docs/findings/seqpage08.md */
#define DN_TR_KB_ROOT          0x3cb /* [V] u8 ROOT, a MIDI note (67 = "G5")          */
#define DN_TR_KB_TRANSP        0x3cc /* [V] s8 TRANSP                                  */
#define DN_TR_KB_CHORD         0x3cd /* [V] u8 CHORD, 0 = OFF, 1 = MAJ, ...            */
#define DN_TR_KB_SCALE         0x3ce /* [V] s8 SCALE, -1 = CHRO, 0..34 = ION..LO37     */
#define DN_TR_KB_FOLD          0x3cf /* [V] u8 KB FOLD, 0 = OFF                        */
#define DN_KB_SCALE_TABLE      0x401d44b8u /* [V] 35 x s32[8] semitones, -1 padded (tools/kbdtable.py) */
#define DN_KB_SCALE_SHORT      0x40242160u /* [V] const char *[36] "CHRO", "ION", ... (kbdtable) */

/* step flag word bits */
#define DN_STEP_TRIG           0x0001 /* [V] note trig                                */
#define DN_STEP_LOCKTRIG       0x0002 /* [V] lock (trigless) trig; the sequencer fires on (word & 3) */

/* PatternSettings data offsets (same as Digitakt) */
#define DN_PS_TEMPO_X120       0x12  /* [D] u16 BPM*120                               */
#define DN_PS_LENGTH           0x14  /* [V] s16 master length; per-track mode: 1 is INF (perform.md) */
#define DN_PS_CHANGE           0x16  /* [V] s16 per-track mode's master change (CHG); 1: OFF (perform.md) */
#define DN_PS_SCALE_MODE       0x19  /* [D] s8, 1 = per-track                         */
#define DN_PS_MASTER_SCALE     0x1a  /* [D] s8                                        */

/* ---- trig editing (use these: they notify the UI) -------------------- */
#define DN_SET_TRIG            0x400369a2u /* [V] void (Track*, int step, bool on) = setStepFlags(1,on) */
#define DN_SET_LOCK_TRIG       0x400369e0u /* [V] void (Track*, int step, bool on) = setStepFlags(2,on) */
#define DN_CLEAR_TRIG          0x40036a1eu /* [V] void (Track*, int step, bool keepLocks) */
#define DN_SET_STEP_FLAGS      0x4003673au /* [V] void (Track*, int step, u16 mask, bool set) */
#define DN_STEP_RESET          0x4003666cu /* [D] step defaults on a new trig            */
#define DN_TRACK_LENGTH        0x40035618u /* [D] int (Track*)                            */
#define DN_TRACK_STEP_FLAG     0x40034a4au /* [D] bool (Track*, step, mask)               */
#define DN_TRACK_HAS_TRIG      0x40034aceu /* [V] bool (Track*, step) = stepFlag(1); 0x40034ae4 = stepFlag(2) */
#define DN_TRACK_COPY          0x4003718cu /* [D] bool (Track*)                           */
#define DN_TRACK_PASTE         0x400385a6u /* [D] bool (Track*, 1)                        */
#define DN_TRACK_CLEAR         0x4003879au /* [D] bool (Track*, 1)                        */
#define DN_TRACK_UNDO          0x40037cc2u /* [D] bool (Track*, kind) 1 clear, 2 paste    */

/* ---- pattern save / reload (FUNC+YES / FUNC+NO) ---------------------- */
#define DN_PATTERN_SAVE        0x40027a00u /* [D] (Project*, toTemp=1, ptn, 1, 1), via a job */
#define DN_PATTERN_RELOAD      0x40027e4au /* [D] (Project*, fromTemp=1, ptn, 1, 1)       */

/* ---- UI --------------------------------------------------------------- */
#define DN_VIEW_INVALIDATE     0x400e539eu /* [V] void (View*) (1.43 0x400e512a)          */
#define DN_VIEW_LEDS_DIRTY     0x400e53d6u /* [V] void (View*) (1.43 0x400e5162)          */
#define DN_VIEW_POPUP          0x400e54a2u /* [V] bool (View*, shared_ptr<View>*, 0): pushes a view (decompiled; not a text popup) */
/* The top-bar message (docs/findings/seqpage.md, "The parameter popup"): a page
 * view's message object (+0x6c) holds a string the top bar shows for a while,
 * sliding in (0x400b0fae), black on the white title bar: a page's full name on
 * opening ("Multi-mode Filter (1/2)"), a turned parameter's "Frequency=105.50". */
#define DN_MSG_SET             0x400ae202u /* [V] void (Msg*, std::string*): copy (32 chars), show 0x400ae1dc's ticks */
#define DN_MSG_SETF            0x400ae25cu /* [D] void (Msg*, const char *fmt, ...): the same, formatted ("Knob %d: %s") */
#define DN_MSG_TICKS           0x400ae1dcu /* [D] int (void): 120, 30 in song mode */
#define DN_PARAM_KNOB          0x400452dau /* [V] a parameter page's encoder event: applies, then DN_MSG_SET "%s=%s" (long name, value) */
#define DN_FONT_MSG            0x4022e088u /* [V] the top-bar message's font (mixed case; drawn at x 19, y 56) */
#define DN_KEYDISP             0x40016fc0u /* [D] top-level key dispatcher (core ev_key)  */
#define DN_MAINSCREEN_KEY      0x4003f3c8u /* [D] MainScreenView::consumeKeyEvent         */
#define DN_GRID_KEY            0x4004704eu /* [D] PatternGridView::consumeKeyEvent        */
#define DN_KEY_ID_OFF          12          /* [D] KeyEvent: s32 key id                    */
#define DN_KEY_FLAGS_OFF       16          /* [D] bit0 pressed, bit1 FUNC, bit3 repeat    */
#define DN_KEY_FUNC            1           /* [V] firmware ids = digiemu panel codes      */
#define DN_KEY_YES             13          /* [V] */
#define DN_KEY_NO              14          /* [V] */
#define DN_KEY_TRIG            20          /* [V] page keys TRIG..LFO = 20..25            */
#define DN_KEY_SYN1            21
#define DN_KEY_SYN2            22
#define DN_KEY_FLTR            23
#define DN_KEY_AMP             24
#define DN_KEY_LFO             25
#define DN_KEY_TRIG1           26          /* [V] trig n = 25+n                           */
#define DN_KEY_T1              42          /* [V] T1..T4 = 42..45                         */

/* ---- key LEDs (docs/findings/live-leds.md) --------------------------- */
/* LedManager rebuilds the whole key-LED frame every UI frame (~30 Hz): it
 * clears the claims, each visible view sets its LEDs (the first setter of an
 * LED in a frame wins), then every unclaimed LED goes dark and only changes
 * are sent to the panel MCU. */
#define DN_LEDMGR_GET          0x4014a540u /* [D] LedManager* (void), StaticSingleton (1.43 0x4014a2cc [V]) */
#define DN_LED_SET             0x40016e62u /* [V] void (LedManager*, led, mode, colour); same address in 1.43 */
#define DN_LED_OF_KEY          0x40016f78u /* [V] int led id (trig key 0..15), same address in 1.43 */
#define DN_GRID_LEDS           0x4004842cu /* [D] PatternGridView LED update (1.43 0x4004840e [V]) */
#define DN_GRID_LED_TRIGTEST   0x40048954u /* [D] its per-key `jsr 0x40034ace` = stepFlag(trk, step, 1) (1.43 0x40048936 [V]) */
#define DN_LED_FRAME_VIEWS     0x40018332u /* [D] the frame's `jsr 0x400e5f96` (views set their LEDs), after the clear;
                                              same site in 1.43, `jsr 0x400e5d22` */
#define DN_LED_PAGEKEY         20          /* [V] DN_LED_SET ids 20..25 = keys TRIG..LFO: one above the LED
                                              stream's ids (digiemu devices/digitone.toml, ledsnap: 19..24) */
#define DN_LED_TRACKKEY        47          /* [V] DN_LED_SET ids 47..50 = keys T1..T4 (LED stream 46..49; the
                                              firmware's id table at *0x4052b1c4 [D]; pvpunch's goldens) */
#define DN_LED_MIDIKEY         41          /* [V] DN_LED_SET id of the MIDI key (LED stream 40; pvpunch's goldens) */
#define DN_LED_MODE_OFF        1           /* [V] (colour forced to DN_LED_OFF)           */
#define DN_LED_MODE_ON         2           /* [V] solid                                   */
/* palette indices (41 RGB entries sent by the firmware, 0..31 per channel) [V] */
#define DN_LED_OFF             2           /* (1,1,1)                                     */
#define DN_LED_RED             3           /* (31,0,0) note trig                          */
#define DN_LED_RED_HALF        4           /* (15,0,0)                                    */
#define DN_LED_GREEN           9           /* (0,31,0)                                    */
#define DN_LED_BLUE            14          /* (0,0,31): leuclid's generated trigs (0.9)   */
#define DN_LED_BLUE_HALF       15          /* (0,0,15)                                    */
#define DN_LED_PURPLE          35          /* (31,0,31)                                   */
#define DN_LED_PURPLE_HALF     36          /* (15,0,15)                                   */
#define DN_LED_WHITE           20          /* (31,31,31) playhead                         */
#define DN_LED_YELLOW          23          /* (31,31,0) lock trig                         */

/* ---- sequencer -------------------------------------------------------- */
#define DN_TRANSPORT_STATE     0x4138f208u /* [V] u32: 1 playing (digiemu transport_state); [D] 2 paused
                                              (PLAY again: playheads kept), 0 stopped (playheads 0) */
#define DN_MASTER_STEP         0x4138f20cu /* [V] u8: the bar in eighths (0..7, 12 ticks each), not a step (perform.md) */
#define DN_MASTER_COUNT        0x4138f1c8u /* [V] u16: master steps of the pattern, the next to play; wraps at the
                                              master length (INF: counts on); 0 at a pattern switch (perform.md) */
#define DN_TICK_IN_STEP        0x4138f20du /* [V] u8                                      */
#define DN_TRACK_PLAYHEADS     0x4138f1f0u /* [V] u8[8] per-track step (1.43 0x4138e1f0)  */
#define DN_TRACK_TICKS         0x4138f1f8u /* [D] u8[8] per-track tick in step            */
#define DN_TRANSPORT_START     0x4009393au /* [D] digiemu transport_start                 */
#define DN_SEQ_MAIN_ISR        0x40095538u /* [D] main sequencer tick (rte)               */
#define DN_AUDIO_STEP_FIRE     0x4009451eu /* [V] (t, pattern_t*, ?, step, ...) synth tracks 0-3, interrupt level */
#define DN_AUDIO_STEP_PASSED   0x40094594u /* [V] first insn past the (word & 3) test; d4 = t, d3 = step */
#define DN_MIDI_STEP_FIRE      0x400948c0u /* [V] tracks 4-7                              */

/* ---- the audio interrupt (vector 191, 0x4009d120; docs/findings/perform.md) ---- */
/* Once per 32-frame block (~1500 a second): the voices' parameter words are
 * smoothed into blk + 80, then the controllers (mod wheel, breath,
 * aftertouch), the LFOs, pitch, pan and gain ride on them, then they are
 * packed for the second CPU. */
#define DN_AUDIO_CONTROLLERS   0x4009c078u /* [V] void (short *blk80): the controller stage */
#define DN_AUDIO_BLOCK_SITE    0x4009dba0u /* [V] its `jsr` in the ISR; blk80 at 4(sp) (pvbase's site) */
#define DN_BLOCK_VOICE0        9           /* [V] blk80 + 2 * (9 + 79 v + s): voice v, slot s (8.8); v = 8: the global FX */
#define DN_VOICE_TRACK         0x80003f8cu /* [V] s32[8]: the track each voice plays, set at note-on */
/* The block is double-buffered and a stage behind: the ISR fills block k (header, smoothed words,
 * pvbase's site), then packs block k-1's words for the second CPU, filters each voice with them and
 * runs its amp envelope with k-1's header. So a note started in block k reaches the envelope in the
 * next ISR, and the words of k are heard (filtered, rendered, enveloped) in the next two. */
#define DN_BLOCK_STARTED       (-72)       /* [V] blk80 + this: u32, bit v: voice v starts a note in this block (blk + 8) */
#define DN_VOICE_STARTED_LAST  0x80001f70u /* [V] u32: the previous block's DN_BLOCK_STARTED (copied after the site) */
#define DN_AMP_ENV             0x4138f2f0u /* [V] each voice's amp envelope, 12 bytes: s32 phase at +0, s32 level at +8
                                              (0: silent, 0x80000000 full; it scales the voice last, 0x40096926) */
#define DN_AMP_ENV_SIZE        12
#define DN_AMP_IDLE            0           /* [V] phase: never started since boot (level 0) */
#define DN_AMP_RELEASE         4           /* [V] phase: released, the level decays toward 0 (2 attack, 1 decay
                                              and sustain, 5 a ramp down before a retrigger) */
#define DN_AMP_SILENT          0x10000     /* a level above -this (-90 dB) is not heard; a release settles at -354 */
#define DN_ENGINE_SET          0x4009c992u /* [V] void (s16 value, track, slot): the engine's target for every
                                              voice of a track (8: the FX record), as the UI after a knob turn */
#define DN_ENGINE_KIT          0x80003f54u /* [D] the engine's kit data; its FX record (79 s16) at +0x530 */
#define DN_ENGINE_KIT_FX       0x530

/* ---- controller modulation (per Sound, in the pattern's kit) ---------- */
#define DN_KIT_SOUND0_OFF      0x60        /* [V] Sound objects in KitActive: +0x60 + 0x328*t, t 0..3 */
#define DN_SOUND_OBJ_SIZE      0x328
#define DN_SOUND_MW_OFF        0xb0        /* [V] SoundModConf "MOD WHEEL" in Sound       */
#define DN_SOUND_PB_OFF        0x148       /* [V] "PITCH BEND"                            */
#define DN_SOUND_BC_OFF        0x1e0       /* [D] "BREATH CONTROLLER"                     */
#define DN_SOUND_AT_OFF        0x278       /* [D] "AFTERTOUCH"                            */
/* sound_struct (Sound data) offsets, 4 slots x {s16 depth 8.8 (-128..127), s16 dest} */
#define DN_SND_VELMOD          0xbb        /* [D] velocity mod (other class)              */
#define DN_SND_PB_SLOTS        0xcf        /* [V] */
#define DN_SND_MW_SLOTS        0xdf        /* [V] */
#define DN_SND_BC_SLOTS        0xef        /* [V] */
#define DN_SND_AT_SLOTS        0xff        /* [V] */
#define DN_MODCONF_SET_DEPTH   0x400ab6c2u /* [V] void (SoundModConf*, slot 0..3, s32 depth 8.8); notifies */
#define DN_MODCONF_SET_DEST    0x400ab800u /* [V] void (SoundModConf*, slot, descriptor index); notifies */
#define DN_MODCONF_GET_DEST    0x400ab66eu /* [D] */
#define DN_MODCONF_GET_DEPTH   0x400ab760u /* [D] */
#define DN_PARAM_DESC_TABLE    0x4018d454u /* [D] 182 x 60-byte descriptors; +0x24 mod flags; [V] +0x28 the long name
                                              ("Attack Time"), +0x2c its group ("Amp"), +0x30 the short ("ATK") */
#define DN_MODDEST_LIST        0x40021cecu /* [D] vector<int> (ParameterSet*, u32 flagmask) */
#define DN_MODFLAG_CTRL        0x200       /* [V] controllers' list; LFO2 0x600, LFO1 0xe00 [V] */

/* live controller values: SMStates (UI side) and the engine's SRAM arrays */
#define DN_GET_SMSTATES        0x4014a4a4u /* [D] SMStates* (1.43 0x4014a230)             */
#define DN_SMSTATES_SET_PB     0x40030b28u /* [D] (SMStates*, track, value) bipolar       */
#define DN_SMSTATES_GET_PB     0x40030b82u /* [D] (SMStates*, track)                      */
#define DN_SMSTATES_SET_MW     0x40030b92u /* [D] (SMStates*, track, value)               */
#define DN_SMSTATES_GET_MW     0x40030bbau /* [D] */
#define DN_SMSTATES_SET_BC     0x40030bc6u /* [D] */
#define DN_SMSTATES_SET_AT     0x40030af4u /* [D] */
/* engine SRAM, s16 per synth track (+2*t), value = MIDI value * 256; same in 1.43 */
#define DN_LIVE_MW             0x80004690u /* [V] read-back the stock setup page shows   */
#define DN_LIVE_BC             0x80004680u /* [V] breath                                 */
#define DN_LIVE_AT             0x80004670u /* [V] aftertouch                             */
#define DN_LIVE_MW_SET         0x80004640u /* [V] array the SMStates setter writes       */
#define DN_LIVE_BC_SET         0x80004638u /* [V] */
#define DN_LIVE_AT_SET         0x80004630u /* [V] */
#define DN_LIVE_PB_SET         0x80004648u /* [D] bipolar                                */

/* the panel link (UART8) and MIDI OUT (UART9), BSP code (docs/findings/remote.md) */
#define DN_PANEL_RX_CB         0x40528620u /* [V] void (*)(int byte): UART8's receive callback, ISR 154 */
#define DN_PANEL_PARSE         0x400e9076u /* [V] the stock panel parser, that callback's value */
#define DN_PANEL_WANT_HDR      0x40240038u /* [D] u8: the parser waits for a header           */
#define DN_PANEL_LEFT          0x419728dcu /* [D] s32: payload bytes to come, the next included */
#define DN_MIDI_SEND           0x40002a3au /* [V] (int len, const void *buf): MIDI OUT, a 4 KB ring;
                                            * waits while it is full: a task's, never an ISR's */

#endif /* DN1_144_H */
