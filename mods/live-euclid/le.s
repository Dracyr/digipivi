| SPDX-License-Identifier: GPL-2.0-or-later
| live-euclid: the step-fire gate (synth tracks; 1.43 function 0x400944fe,
| 1.44 0x4009451e). Three jsr sites, each over whole stock instructions, found
| by mods/live-euclid-proto (docs/findings/live-euclid.md). Each routine does
| the displaced work and keeps every register the stock code still needs; the
| decisions are C (src/live.c live_gate, le.c le_notes_for), which may
| clobber d0-d1/a0-a1, so those are saved here where the stock code needs them.
| Interrupt level: live_gate and le_notes_for call no firmware.
| d4 = track, d3 = step, a3 = pattern_t, d5 = 976*track (from the fire path on).

        .section .run, "ax"

| d0 = a step word, d1 = 1 on the first read of a step, 0 on the second.
| Out: d0 with bit 0 set or cleared when the track is gated (live_gate
| combines the generated bit with the word's own bit 0: LP_TRIG). Keeps all but d0.
apply:
        lea     -16(%sp), %sp
        movem.l %d1/%a0-%a1, (%sp)
        move.l  %d0, 12(%sp)            | the word
        move.l  %d0, -(%sp)             | stored: the word as read now (TRIG combine)
        move.l  %d1, -(%sp)             | first
        move.l  %d3, -(%sp)             | step
        move.l  %d4, -(%sp)             | track
        jsr     live_gate
        lea     16(%sp), %sp
        move.l  12(%sp), %d1            | the word
        tst.l   %d0
        bmi.s   9f                      | -1: not gated, leave it
        beq.s   1f
        bset    #0, %d1
        bra.s   9f
1:      bclr    #0, %d1
9:      move.l  %d1, %d0
        movem.l (%sp), %d1/%a0-%a1
        lea     16(%sp), %sp
        rts

| 0x40094560 (1.44 0x40094580), over `move.w (a3,d0.l*2),d0; and.l d0,d1`
| (d1 = 3 on entry): the trig test's read of the step word.
        .globl  le_gate
le_gate:
        move.w  (%a3,%d0.l*2), %d0
        moveq   #1, %d1
        bsr.s   apply
        moveq   #3, %d1
        and.l   %d0, %d1
        rts

| 0x400945d2 (1.44 0x400945f2), over `add.l d3,d2; move.w (a3,d2.l*2),d2`:
| the fire path's second read of the same word. d0 is free here.
        .globl  le_word
le_word:
        add.l   %d3, %d2
        move.w  (%a3,%d2.l*2), %d2
        move.l  %d1, -(%sp)
        move.l  %d2, %d0
        moveq   #0, %d1
        bsr.s   apply
        move.l  %d0, %d2
        move.l  (%sp)+, %d1
        rts

| 0x400945fe (1.44 0x4009461e), over `lea (a3,d0.l),a1; clr.l d0`
| (d0 = 976t + 8*step; the loop after it reads the step's notes at
| a1 + 0x1c0 + i, i = 0..7). d0, d1, a0 are free here; d2 = the step word.
        .globl  le_notes
le_notes:
        lea     (%a3,%d0.l), %a1
        move.l  %a1, -(%sp)
        pea     (%a3,%d5.l)             | track_t
        move.l  %d2, -(%sp)             | the word as fired
        move.l  %d3, -(%sp)             | step
        move.l  %d4, -(%sp)             | track
        jsr     le_notes_for            | -> our 8-note buffer, or 0
        lea     16(%sp), %sp
        move.l  (%sp)+, %a1
        tst.l   %d0
        beq.s   9f
        move.l  %d0, %a1
        lea     -0x1c0(%a1), %a1        | the loop reads a1 + 0x1c0 + i
9:      clr.l   %d0
        rts

| The key-LED frame (1.44 0x40018332, 1.43 see mod.json), over `jsr VIEWLEDS`
| (the visible views set their LEDs, right after the frame's clear; the first
| setter of an LED wins). Stack: 4(sp) = the views' argument, 8(sp) = the
| LedManager. The page claims its section keys first (seqp_leds), then the
| stock call runs as it was (a tail jump: it returns to the frame).
        .globl  le_view_leds
le_view_leds:
        move.l  8(%sp), -(%sp)          | the LedManager
        jsr     seqp_leds
        addq.l  #4, %sp
        jmp     VIEWLEDS
