/* SPDX-License-Identifier: GPL-2.0-or-later
 * Digitone mk1 MAIN OS 1.43: the values used for emulator tests (digiemu runs 1.43 only).
 * Main OS sha256 3831a477...7414. Evidence: docs/findings/dn1-144-sequencer.md.
 * Only what differs from src/dn1_144.h is listed; everything else in dn1_144.h
 * (offsets, and the code addresses 0x40016fc0..0x40047325) is the same in 1.43.
 * Code from 0x40047326 to 0x4004ffff moved (by +-0x1e/0x3a; live-leds.md).
 * RAM globals are 1.44 - 0x1000. Tags as in dn1_144.h.
 */
#ifndef DN1_143_H
#define DN1_143_H

#define DN143_PROJECT_PP        0x419efde0u /* [V] */
#define DN143_GET_PROJECT       0x40149d46u /* [D] */
#define DN143_PROJSET_DATA      0x41367cd8u /* [V] */
#define DN143_ACTIVE_TRACK      0x41367ce0u /* [V] written by 0x40030000 on a T key */
#define DN143_PATDATA_PP        0x4138e214u /* [V] */
#define DN143_TRANSPORT_STATE   0x4138e208u /* [V] */
#define DN143_MASTER_STEP       0x4138e20cu /* [V] */
#define DN143_TICK_IN_STEP      0x4138e20du /* [V] */
#define DN143_TRACK_PLAYHEADS   0x4138e1f0u /* [V] u8[8] */
#define DN143_TRACK_TICKS       0x4138e1f8u /* [D] u8[8] */

#define DN143_VIEW_INVALIDATE   0x400e512au /* [V] */
#define DN143_VIEW_LEDS_DIRTY   0x400e5162u /* [V] */
#define DN143_VIEW_POPUP        0x400e522eu /* [D] */
#define DN143_TRANSPORT_START   0x4009391au /* [D] */
#define DN143_SEQ_MAIN_ISR      0x40095518u /* [D] */
#define DN143_AUDIO_STEP_FIRE   0x400944feu /* [V] */
#define DN143_AUDIO_STEP_PASSED 0x40094574u /* [V] */
#define DN143_MIDI_STEP_FIRE    0x400948a0u /* [V] */

#define DN143_MODCONF_SET_DEPTH 0x400ab632u /* [V] */
#define DN143_MODCONF_SET_DEST  0x400ab770u /* [V] */
#define DN143_MODCONF_GET_DEST  0x400ab5deu /* [D] */
#define DN143_MODCONF_GET_DEPTH 0x400ab6d0u /* [D] */
#define DN143_PARAM_DESC_TABLE  0x4018d104u /* [D] */
#define DN143_GET_SMSTATES      0x4014a230u /* [D] */
#define DN143_MEMCPY            0x400fb864u /* [V] (dst, src, n) */
#define DN143_ENG_LOAD_SOUND    0x4009c266u /* [V] copies sound_struct+0xb2 (148 bytes, incl. mod slots) to SRAM */

#define DN143_LEDMGR_GET        0x4014a2ccu /* [V] LedManager singleton getter */
#define DN143_GRID_LEDS         0x4004840eu /* [V] PatternGridView LED update, every UI frame */
#define DN143_GRID_LED_TRIGTEST 0x40048936u /* [V] jsr 0x40034ace in its trig-key loop (live-euclid site) */

#endif /* DN1_143_H */
