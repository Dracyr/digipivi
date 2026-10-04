| SPDX-License-Identifier: GPL-2.0-or-later
| seqpage-proto: a SEQUENCER row at the end of the SOUND menu (FUNC+TRIG).
| Site (mod.json): the SOUND menu's item builder (1.43 0x4007d4f0, 1.44
| 0x4007d510), its register restore after the last addItem (AFTERTOUCH):
|   movem.l 24(sp),d2-d7/a2-a6     (6 bytes) -> jsr seqp_menu_hook
| a4 = the menu there. The next instructions are lea 132(sp),sp ; rts.
| Addresses per OS come from defsym: STR_CTOR, DRAWDOTS.

        .section .run, "ax"

        .globl  seqp_menu_hook
seqp_menu_hook:
        pea     seqp_row
        move.l  %a4, -(%sp)             | the menu
        jsr     core_additem
        addq.l  #8, %sp
        movem.l 28(%sp), %d2-%d7/%a2-%a6 | the displaced restore (+4: our return)
        rts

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
        movea.l 4(%sp), %a0
        move.l  (%a0), -(%sp)
        jsr     seqp_open
        addq.l  #4, %sp
        rts

| change(payload, item, delta): nothing
seqp_change:
        rts

        .section .rodata
        .balign 4
seqp_row:
        .long   seqp_label, seqp_select, DRAWDOTS, seqp_change
str_label:
        .asciz  "SEQUENCER"
