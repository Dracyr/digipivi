| SPDX-License-Identifier: GPL-2.0-or-later
| pvbase: the step fires' sites (1.44: synth tracks 0x4009451e, MIDI tracks
| 0x400948c0), offered to other mods as the events in src/pv.h (pvbase.c).
| Each jsr site covers whole stock instructions (docs/findings/live-euclid.md,
| punch.md); its routine does the displaced work and changes only what those
| instructions change, saving the C calls' scratch registers (d0-d1/a0-a1)
| where the stock code still needs them (tools/abicheck.py checks each
| site). The C calls no firmware: interrupt level.
| Synth fire: d4 = track, d3 = step, a3 = pattern_t, d5 = 976 * track (from
| 0x40094594). MIDI fire: d4 = track (4..7; t - 4 from 0x40094b9a), d2 =
| step, a2 = pattern_t, d5 = 976 * track (from 0x4009493a). Inside a routine
| the fire's frame is 4 bytes further away (the return address).

        .section .run, "ax"

| ---- the step read (ev_fire_step; the step clock) -----------------------

| 0x40094532, 8 bytes over `move.l 96(sp),d4; move.l 108(sp),d3`: the fire
| loads its track and step once, and everything after reads the step in d3.
| d0 (an offset) and d1 (1) are live.
        .globl  pv_site_sread
pv_site_sread:
        move.l  100(%sp), %d4
        move.l  112(%sp), %d3
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a3, -(%sp)             | pattern_t
        move.l  %d3, -(%sp)             | the real step
        move.l  %d4, -(%sp)             | track
        jsr     pv_step                 | -> the step to read
        lea     12(%sp), %sp
        move.l  %d0, %d3
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        rts

| 0x400948d4 (MIDI), the same over `move.l 96(sp),d4; move.l 108(sp),d2`
        .globl  pv_site_mread
pv_site_mread:
        move.l  100(%sp), %d4
        move.l  112(%sp), %d2
        lea     -16(%sp), %sp
        movem.l %d0-%d1/%a0-%a1, (%sp)
        move.l  %a2, -(%sp)
        move.l  %d2, -(%sp)
        move.l  %d4, -(%sp)
        jsr     pv_step
        lea     12(%sp), %sp
        move.l  %d0, %d2
        movem.l (%sp), %d0-%d1/%a0-%a1
        lea     16(%sp), %sp
        rts

| ---- the step word (ev_gen_trig, ev_fire_trig) --------------------------

| d0 = a step word, d1 = 1 on the first read of a step, 0 on the second;
| 4(sp) = the step, 8(sp) = the track (pushed by the caller).
| Out: d0, the word as pv_gate decides. Keeps all but d0.
apply:
        lea     -12(%sp), %sp
        movem.l %d1/%a0-%a1, (%sp)
        move.l  %d0, -(%sp)             | word
        move.l  %d1, -(%sp)             | first
        move.l  24(%sp), -(%sp)         | step
        move.l  32(%sp), -(%sp)         | track
        jsr     pv_gate
        lea     16(%sp), %sp
        movem.l (%sp), %d1/%a0-%a1
        lea     12(%sp), %sp
        rts

| 0x40094580, over `move.w (a3,d0.l*2),d0; and.l d0,d1` (d1 = 3 on entry):
| the trig test's read of the step word.
        .globl  pv_site_gate
pv_site_gate:
        move.w  (%a3,%d0.l*2), %d0
        move.l  %d4, -(%sp)
        move.l  %d3, -(%sp)
        moveq   #1, %d1
        bsr     apply
        addq.l  #8, %sp
        moveq   #3, %d1
        and.l   %d0, %d1
        rts

| 0x400945f2, over `add.l d3,d2; move.w (a3,d2.l*2),d2`: the fire path's
| second read of the same word.
        .globl  pv_site_word
pv_site_word:
        add.l   %d3, %d2
        move.w  (%a3,%d2.l*2), %d2
        lea     -8(%sp), %sp
        movem.l %d0-%d1, (%sp)
        move.l  %d4, -(%sp)
        move.l  %d3, -(%sp)
        move.l  %d2, %d0
        moveq   #0, %d1
        bsr     apply
        addq.l  #8, %sp
        move.l  %d0, %d2
        movem.l (%sp), %d0-%d1
        lea     8(%sp), %sp
        rts

| 0x40094926 (MIDI), over `move.w (a2,d0.l*2),d0; and.l d0,d1` (d1 = 3)
        .globl  pv_site_mgate
pv_site_mgate:
        move.w  (%a2,%d0.l*2), %d0
        move.l  %d4, -(%sp)
        move.l  %d2, -(%sp)
        moveq   #1, %d1
        bsr     apply
        addq.l  #8, %sp
        moveq   #3, %d1
        and.l   %d0, %d1
        rts

| 0x4009499c (MIDI), over `add.l d2,d0; move.w (a2,d0.l*2),d0`
        .globl  pv_site_mword
pv_site_mword:
        add.l   %d2, %d0
        move.w  (%a2,%d0.l*2), %d0
        move.l  %d1, -(%sp)
        move.l  %d4, -(%sp)
        move.l  %d2, -(%sp)
        moveq   #0, %d1
        bsr     apply
        addq.l  #8, %sp
        move.l  (%sp)+, %d1
        rts

| ---- trig conditions and probability (ev_fire_cond) ---------------------

| d0 = the condition call's answer (0 passes), d1 = the step, 4(sp) = the
| track (pushed by the caller). Out: d0 as pv_cond decides. Keeps all but d0.
cond:
        lea     -12(%sp), %sp
        movem.l %d1/%a0-%a1, (%sp)
        move.l  %d0, -(%sp)             | the answer
        move.l  %d1, -(%sp)             | step
        move.l  24(%sp), -(%sp)         | track
        jsr     pv_cond
        lea     12(%sp), %sp
        movem.l (%sp), %d1/%a0-%a1
        lea     12(%sp), %sp
        rts

| 0x400945d4, over `lea 16(sp),sp; tst.l d0` (after the trig condition's
| call 0x400fdd28; the branches after it read the flags; d0 is dead after)
        .globl  pv_site_scond
pv_site_scond:
        move.l  (%sp), 16(%sp)          | our return, over the call's last argument
        lea     16(%sp), %sp
        move.l  %d1, -(%sp)
        move.l  %d4, -(%sp)
        move.l  %d3, %d1
        bsr     cond
        addq.l  #4, %sp
        move.l  (%sp)+, %d1
        tst.l   %d0
        rts

| 0x4009497a (MIDI), the same instructions
        .globl  pv_site_mcond
pv_site_mcond:
        move.l  (%sp), 16(%sp)
        lea     16(%sp), %sp
        move.l  %d1, -(%sp)
        move.l  %d4, -(%sp)
        move.l  %d2, %d1
        bsr     cond
        addq.l  #4, %sp
        move.l  (%sp)+, %d1
        tst.l   %d0
        rts

| d1 = a probability (track_t + 0x3c8), d0 = the step, 4(sp) = the track.
| Out: d1, the probability 0x400fdce0 is asked with (pv_prob). Keeps all
| but d1.
prob:
        lea     -12(%sp), %sp
        movem.l %d0/%a0-%a1, (%sp)
        move.l  %d1, -(%sp)             | probability
        move.l  %d0, -(%sp)             | step
        move.l  24(%sp), -(%sp)         | track
        jsr     pv_prob
        lea     12(%sp), %sp
        move.l  %d0, %d1
        movem.l (%sp), %d0/%a0-%a1
        lea     12(%sp), %sp
        rts

| 0x400945de, over `mvs.b 968(a0),d1; move.l d1,-(sp)` (a0 = track_t: the
| argument of 0x400fdce0). The push lands under our return: the return is
| copied down and the argument written where it was.
        .globl  pv_site_sprob
pv_site_sprob:
        mvs.b   968(%a0), %d1
        move.l  (%sp), -(%sp)           | our return, once more
        move.l  %d0, -(%sp)
        move.l  %d4, -(%sp)
        move.l  %d3, %d0
        bsr     prob
        addq.l  #4, %sp
        move.l  (%sp)+, %d0
        move.l  %d1, 4(%sp)             | the argument
        rts

| 0x40094984 (MIDI), over `mvs.b 968(a0),d0; move.l d0,-(sp)`
        .globl  pv_site_mprob
pv_site_mprob:
        mvs.b   968(%a0), %d0
        move.l  (%sp), -(%sp)
        move.l  %d1, -(%sp)
        move.l  %d4, -(%sp)
        move.l  %d0, %d1
        move.l  %d2, %d0
        bsr     prob
        addq.l  #4, %sp
        move.l  %d1, %d0
        move.l  (%sp)+, %d1
        move.l  %d0, 4(%sp)
        rts

| ---- notes (ev_gen_notes, ev_fire_notes) --------------------------------

| 0x4009461e, over `lea (a3,d0.l),a1; clr.l d0` (d0 = 976t + 8*step; the
| loop after it reads the step's notes at a1 + 0x1c0 + i, i = 0..7). d0,
| d1, a0 are free here; d2 = the step word.
        .globl  pv_site_notes
pv_site_notes:
        lea     (%a3,%d0.l), %a1
        move.l  %a1, -(%sp)
        pea     (%a3,%d5.l)             | track_t
        move.l  %d2, -(%sp)             | the word as fired
        move.l  %d3, -(%sp)             | step
        move.l  %d4, -(%sp)             | track
        jsr     pv_notes                | -> an 8-note list, or 0
        lea     16(%sp), %sp
        move.l  (%sp)+, %a1
        tst.l   %d0
        beq.s   9f
        move.l  %d0, %a1
        lea     -0x1c0(%a1), %a1        | the loop reads a1 + 0x1c0 + i
9:      clr.l   %d0
        rts

| 0x400949c4 (MIDI), over `lea (a2,d0.l),a4; clr.l d0` (the loop reads
| a4 + 0x1c0 + i); d1, a0, a1 are free here; d3 = the step word.
        .globl  pv_site_mnotes
pv_site_mnotes:
        lea     (%a2,%d0.l), %a4
        pea     (%a2,%d5.l)             | track_t
        move.l  %d3, -(%sp)
        move.l  %d2, -(%sp)
        move.l  %d4, -(%sp)
        jsr     pv_notes
        lea     16(%sp), %sp
        tst.l   %d0
        beq.s   9f
        move.l  %d0, %a4
        lea     -0x1c0(%a4), %a4
9:      clr.l   %d0
        rts

| ---- velocity (ev_fire_vel) ---------------------------------------------

| 0x4009480a, over `move.l 48(sp),d0; moveq #1,d1` (the velocity, shifted
| into the event after); the target of the note-copy loop's exit too.
        .globl  pv_site_svel
pv_site_svel:
        lea     -8(%sp), %sp
        movem.l %a0-%a1, (%sp)
        move.l  60(%sp), -(%sp)         | the velocity (the fire's 48(sp))
        move.l  %d3, -(%sp)
        move.l  %d4, -(%sp)
        jsr     pv_vel
        lea     12(%sp), %sp
        movem.l (%sp), %a0-%a1
        lea     8(%sp), %sp
        moveq   #1, %d1
        rts

| 0x40094bc2 (MIDI), over `move.l 52(sp),d1; move.l a3,d0`; d4 = t - 4 here
        .globl  pv_site_mvel
pv_site_mvel:
        lea     -8(%sp), %sp
        movem.l %a0-%a1, (%sp)
        move.l  64(%sp), -(%sp)         | the velocity (the fire's 52(sp))
        move.l  %d2, -(%sp)
        move.l  %d4, %d0
        addq.l  #4, %d0
        move.l  %d0, -(%sp)
        jsr     pv_vel
        lea     12(%sp), %sp
        move.l  %d0, %d1
        movem.l (%sp), %a0-%a1
        lea     8(%sp), %sp
        move.l  %a3, %d0
        rts

| ---- locks (ev_fire_locks) ----------------------------------------------

| 0x400947ce, over `move.l #1500,d0` (after the step's lock resolve, and the
| target of the branch that skips it when d5, the event's lock list, is 0)
        .globl  pv_site_slocks
pv_site_slocks:
        lea     -12(%sp), %sp
        movem.l %d1/%a0-%a1, (%sp)
        move.l  %d5, -(%sp)             | the lock list, or 0
        move.l  %d3, -(%sp)
        move.l  %d4, -(%sp)
        jsr     pv_locks
        lea     12(%sp), %sp
        movem.l (%sp), %d1/%a0-%a1
        lea     12(%sp), %sp
        move.l  #1500, %d0
        rts

| ---- the key-LED frame (UI task) ----------------------------------------

| 0x40018332 (1.43 see mod.json), over `jsr VIEWLEDS` (the visible views set
| their LEDs, right after the frame's clear; the first setter of an LED
| wins). Stack: 4(sp) = the views' argument, 8(sp) = the LedManager. The
| page and the mods claim their keys first (pv_leds), then the stock call
| runs as it was (a tail jump: it returns to the frame).
        .globl  pv_site_leds
pv_site_leds:
        move.l  8(%sp), -(%sp)          | the LedManager
        jsr     pv_leds
        addq.l  #4, %sp
        jmp     VIEWLEDS

| ---- the audio block (ev_render_params; the audio interrupt) --------------

| 0x4009dba0, over `jsr CONTROLLERS` (the audio ISR's controller stage; its
| argument, blk + 80, the block's smoothed parameter words, is at 4(sp)):
| the handlers change the words first, then the stock call runs as it was
| (a tail jump: it returns to the ISR), so the controllers and the LFOs
| still ride on what they leave. With no handler, only the test and the
| jump: this runs ~1500 times a second.
        .globl  pv_site_block
pv_site_block:
        tst.l   ev_render_params
        beq.s   1f
        move.l  4(%sp), -(%sp)          | blk + 80
        jsr     pv_block
        addq.l  #4, %sp
1:      jmp     CONTROLLERS
