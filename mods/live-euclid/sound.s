| SPDX-License-Identifier: GPL-2.0-or-later
| seqpage-proto adapter (a): the SEQUENCER row at the end of the SOUND menu
| (FUNC+TRIG, SoundSetupMenuView). Site (mod.json): in the menu's item
| builder (1.43 0x4007d4f0, 1.44 0x4007d510), the register restore after
| the last addItem (AFTERTOUCH):
|   1.43 0x4007dec2 / 1.44 0x4007dee2: movem.l 24(sp),d2-d7/a2-a6 (6 bytes)
| followed by lea 132(sp),sp ; rts. a4 = the menu there.

        .section .run, "ax"
        .globl  seqp_sound_hook
seqp_sound_hook:
        pea     seqp_row
        move.l  %a4, -(%sp)             | the menu
        jsr     core_additem
        addq.l  #8, %sp
        movem.l 28(%sp), %d2-%d7/%a2-%a6 | the displaced restore (+4: our return)
        rts
