| SPDX-License-Identifier: GPL-2.0-or-later
| Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
| Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
| core-ar2 0.37: three points where a mod changes what stock plays, OS 1.74
| (modpoints.c; analog-rytm-mk2/seq.h).
        .text
        .globl  core_trig_vel_site, core_param_block_site, core_analog_frame_site
        .align  2

| 0x4009b00c, in the sequencer's trig fire (0x4009aa28, the clock's
| software interrupt; frame 88, the track at 92(%sp)), where the trig's
| velocity is read: `move.l 60(%sp),%d0; adda.l %a2,%a3`. The step's own
| velocity, shifted left 8, is at 72(%sp), -1 for none. With ev_trig_vel
| handlers, the velocity goes through them and back into both words; with
| none, the two instructions alone. %d1, %a0 and %a1 are kept.
core_trig_vel_site:
        tst.l   ev_trig_vel
        beq.s   9f
        lea     -12(%sp),%sp
        movem.l %d1/%a0-%a1,(%sp)
        move.l  72(%sp),-(%sp)          | the velocity (60 + 12)
        move.l  108(%sp),-(%sp)         | the track (92 + 12 + 4)
        jsr     core_trig_vel_tell
        addq.l  #8,%sp
        move.l  %d0,72(%sp)
        moveq   #-1,%d1
        cmp.l   84(%sp),%d1             | the step's own (72 + 12)
        beq.s   1f
        move.l  %d0,%d1
        lsl.l   #8,%d1
        move.l  %d1,84(%sp)
1:      movem.l (%sp),%d1/%a0-%a1
        lea     12(%sp),%sp
9:      move.l  60(%sp),%d0
        adda.l  %a2,%a3
        jmp     0x4009b012

| 0x4012101a, in the audio interrupt: `jsr 0x4009e7fc` (keep2), stock's
| LFO pass over the tracks' parameter words, once a block, its one argument
| on the stack. With ev_param_block handlers they run before (pre 1) and
| after (pre 0) it; with none, the pass alone. (0.43) Then ev_pitch_block's
| handlers, only while core_pitch_want (hot.s) is set: a byte test a block
| otherwise. The voices read the pitch words later in the same block.
core_param_block_site:
        tst.l   ev_param_block
        bne.s   1f
        tst.b   core_pitch_want
        bne.s   2f
        jmp     0x4009e7fc
2:      move.l  4(%sp),-(%sp)
        jsr     0x4009e7fc
        addq.l  #4,%sp
        bra.s   core_pitch_block_tell
1:      pea     1.w
        jsr     core_param_block_tell
        addq.l  #4,%sp
        move.l  4(%sp),-(%sp)
        jsr     0x4009e7fc
        addq.l  #4,%sp
        clr.l   -(%sp)
        jsr     core_param_block_tell
        addq.l  #4,%sp
        tst.b   core_pitch_want
        bne.s   core_pitch_block_tell
        rts

| (0.44; C before) ev_pitch_block's handlers, each asked once; the gate shuts
| when none wants the next block. Here, right after the site, and short: a
| block finds none of it in the cache. An open cannot come between: nothing
| that opens the gate can break into the audio interrupt.
core_pitch_block_tell:
        clr.l   -(%sp)                  | the answers, ORed
        pea     ev_pitch_block
4:      movea.l (%sp),%a0
        move.l  (%a0)+,%d0
        beq.s   5f
        move.l  %a0,(%sp)
        movea.l %d0,%a0
        jsr     (%a0)
        or.l    %d0,4(%sp)
        bra.s   4b
5:      addq.l  #4,%sp
        move.l  (%sp)+,%d0
        bne.s   6f
        clr.b   core_pitch_want
6:      rts

| 0x401214d0, at the audio render's end: `jsr 0x4007a5a4` (keep2), stock's
| send of the analog voices' control frame (0x800063c0, pushed as its one
| argument), once a block. With ev_analog_frame handlers they run first,
| given the frame; with none, the send alone.
core_analog_frame_site:
        tst.l   ev_analog_frame
        beq.s   1f
        move.l  4(%sp),-(%sp)
        jsr     core_analog_frame_tell
        addq.l  #4,%sp
1:      jmp     0x4007a5a4
