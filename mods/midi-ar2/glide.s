| SPDX-License-Identifier: GPL-2.0-or-later
| midi-ar2: ev_pitch_block (audio interrupt), called once a block while a
| track glides. Steps the tracks whose turn it is (own.c: struct glides,
| midi_glide_step). In assembly for its size: in a block the caches hold
| none of this, and each 16 bytes run cost a line fill of about 43 cycles,
| more than the work itself. %d0 returns nonzero while a track glides.
        .text
        .globl  midi_pitch_block
        .balign 16
midi_pitch_block:
        lea     midi_glides,%a1
        moveq   #6,%d1
        addq.l  #2,12(%a1)
        and.l   12(%a1),%d1
        move.l  %d2,-(%sp)
        mvz.w   (0,%a1,%d1.l),%d2       | the tracks due, track 0 in bit 15
        beq.s   9f
        swap    %d2
1:      move.l  %d2,%d0
        ff1     %d0                     | the track
        moveq   #31,%d1
        sub.l   %d0,%d1
        bclr    %d1,%d2
        lea     0x80006388,%a0          | CORE_PITCH
        lea     (0,%a0,%d0.l*4),%a0
        lsl.l   #4,%d0
        move.l  (%a0),%d1
        lsr.l   #1,%d1
        bcc.s   5f                      | not a glide's: a new note
        tst.w   10(%a1)
        bne.s   5f                      | GLISS somewhere
        subq.l  #1,(28,%a1,%d0.l)       | left
        beq.s   5f
        move.l  (20,%a1,%d0.l),%d1      | step
        add.l   (16,%a1,%d0.l),%d1      | at
        move.l  %d1,(16,%a1,%d0.l)
        bset    #0,%d1                  | OURS
        move.l  %d1,(%a0)
2:      tst.l   %d2
        bne.s   1b
9:      move.l  (%sp)+,%d2
        mvz.w   8(%a1),%d0
        rts

5:      lsr.l   #4,%d0
        move.l  %d0,-(%sp)
        jsr     midi_glide_step
        addq.l  #4,%sp
        lea     midi_glides,%a1
        bra.s   2b
