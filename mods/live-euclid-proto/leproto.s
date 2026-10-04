| SPDX-License-Identifier: GPL-2.0-or-later
| live-euclid-proto: a gate in the synth-track step fire (1.43 0x400944fe,
| 1.44 0x4009451e). Three jsr sites, each over whole stock instructions;
| every routine does the displaced work and keeps every register the stock
| code still needs. Interrupt level: no firmware calls, no locks.
|   gate  (0x40094560): the trig test's read of the step word
|   word  (0x400945d2): the fire path's second read of the same word
|   notes (0x400945fe): where the fire path points at the step's note list
| d4 = track, d3 = step, a3 = pattern_t, d5 = 976*track (from 0x40094574 on).

        .section .run, "ax"

| d0 = a step word. If track d4 is gated, bit 0 := the mask bit of step d3.
| Keeps every register but d0.
apply:
        move.l  %a0, -(%sp)
        move.l  %d1, -(%sp)
        addq.l  #1, leproto_calls
        lea     leproto_on, %a0
        move.b  (%a0), %d1
        btst    %d4, %d1                | bit d4 mod 32 of the byte (d4 is 0..3)
        beq.s   9f
        lea     leproto_mask, %a0
        move.l  %d4, %d1
        lsl.l   #3, %d1
        adda.l  %d1, %a0                | &mask[t][0]
        move.l  %d3, %d1
        lsr.l   #5, %d1
        move.l  (%a0,%d1.l*4), %d1      | mask[t][step >> 5]
        btst    %d3, %d1                | bit step mod 32
        beq.s   1f
        bset    #0, %d0
        bra.s   9f
1:      bclr    #0, %d0
9:      move.l  (%sp)+, %d1
        move.l  (%sp)+, %a0
        rts

| 0x40094560, over `move.w (a3,d0.l*2),d0; and.l d0,d1` (d1 = 3 on entry).
        .globl  leproto_gate
leproto_gate:
        move.w  (%a3,%d0.l*2), %d0
        bsr.s   apply
        moveq   #3, %d1
        and.l   %d0, %d1
        rts

| 0x400945d2, over `add.l d3,d2; move.w (a3,d2.l*2),d2`. d0 is free here.
        .globl  leproto_word
leproto_word:
        add.l   %d3, %d2
        move.w  (%a3,%d2.l*2), %d2
        move.l  %d2, %d0
        bsr.s   apply
        move.l  %d0, %d2
        rts

| 0x400945fe, over `lea (a3,d0.l),a1; clr.l d0` (d0 = 976t + 8 step; the loop
| after it reads the step's notes at a1 + 0x1c0 + i, i = 0..7). d0, d1, a0 are
| free here. A forced fire (a gated track, firing as a note trig, no stored note
| trig) gets one note: the track's default note, track_t + 0x3c0.
        .globl  leproto_notes
leproto_notes:
        lea     (%a3,%d0.l), %a1
        btst    #0, %d2                 | firing as a note trig?
        beq.s   9f
        lea     leproto_on, %a0
        move.b  (%a0), %d1
        btst    %d4, %d1
        beq.s   9f
        lea     (%a3,%d5.l), %a0        | track_t
        move.l  %d3, %d1
        add.l   %d1, %d1
        move.w  (%a0,%d1.l), %d1        | the stored step word
        btst    #0, %d1
        bne.s   9f                      | a stored note trig keeps its notes
        addq.l  #1, leproto_forced
        lea     leproto_buf, %a1
        move.l  %d4, %d1
        lsl.l   #3, %d1
        adda.l  %d1, %a1                | buf[t]: note, then 7 zero bytes
        move.b  0x3c0(%a0), (%a1)
        lea     -0x1c0(%a1), %a1
9:      clr.l   %d0
        rts

        .section .bss
        .globl  leproto_calls, leproto_forced
        .align  4
leproto_calls:  .space 4                | gate calls (both reads)
leproto_forced: .space 4                | forced fires (no stored note trig)
leproto_buf:    .space 64               | 8 notes per track
