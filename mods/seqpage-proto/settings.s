| SPDX-License-Identifier: GPL-2.0-or-later
| seqpage-proto adapter (b): a SEQUENCER row in GLOBAL SETTINGS through
| core's ev_settings (no site of our own), as digihealth adds SYSTEM INFO.

        .section .run, "ax"
        .globl  seqp_settings
seqp_settings:
        pea     seqp_row
        move.l  8(%sp), -(%sp)          | the menu
        jsr     core_additem
        addq.l  #8, %sp
        rts
