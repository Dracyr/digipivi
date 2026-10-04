| SPDX-License-Identifier: GPL-2.0-or-later
| seqpage-proto: the "SEQUENCER" menu row, shared by the menu adapters
| (sound.s, settings.s). Four callbacks in the MenuItem conventions
| core_additem expects; select only calls seqpage_open(0).
| STR_CTOR and DRAWDOTS (the stock "..." drawer of the SOUND menu's
| controller rows) come from defsym per OS.

        .section .run, "ax"

| label() -> std::string through a0 (the stock labels' convention)
seqp_label:
        link    %a6, #-4
        move.l  %d2, -(%sp)
        pea     -1(%a6)
        pea     str_label
        move.l  %a0, %d2
        move.l  %a0, -(%sp)
        jsr     STR_CTOR
        lea     12(%sp), %sp
        move.l  %d2, %d0
        move.l  -8(%a6), %d2
        unlk    %a6
        rts

| select(payload, item): payload holds the menu (core_additem)
seqp_select:
        addq.l  #1, seqp_n_select
        clr.l   -(%sp)                  | section 0
        jsr     seqpage_open
        addq.l  #4, %sp
        rts

| change(payload, item, delta): nothing
seqp_change:
        rts

        .section .rodata
        .balign 4
        .globl  seqp_row
seqp_row:
        .long   seqp_label, seqp_select, DRAWDOTS, seqp_change
str_label:
        .asciz  "SEQUENCER"

        .section .bss
        .balign 4
        .globl  seqp_n_select
seqp_n_select:  .skip 4
