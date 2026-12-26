| SPDX-License-Identifier: GPL-2.0-or-later
| Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
| Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
| core-ar2 0.37: three points where a mod changes what stock plays, and (0.38)
| one where it changes what stock streams, OS 1.74 (modpoints.c;
| analog-rytm-mk2/seq.h, usbmix.h).
        .text
        .globl  core_trig_vel_site, core_param_block_site, core_analog_frame_site, core_ob_send_site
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
| after (pre 0) it; with none, the pass alone.
core_param_block_site:
        tst.l   ev_param_block
        bne.s   1f
        jmp     0x4009e7fc
1:      pea     1.w
        jsr     core_param_block_tell
        addq.l  #4,%sp
        move.l  4(%sp),-(%sp)
        jsr     0x4009e7fc
        addq.l  #4,%sp
        clr.l   -(%sp)
        jsr     core_param_block_tell
        addq.l  #4,%sp
        rts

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

| (0.38) 0x401214b8 and 0x4011fe74, in the audio interrupt: `jsr 0x40005c6e`
| (keep2), stock's Overbridge packet writer (receive buffer, 0, frames), once
| a block, on the normal path and on the hold path. The effects of this block
| have run and stock's sampler and meters have read the buffer, so what an
| ev_ob_send handler writes there changes only the stream to the computer.
| With handlers they run first, given the buffer and the frames; with none, the
| writer alone. The MAC unit is kept as ev_fx_sends keeps it (fx.s): a handler
| starts with MACSR 0xa0 (fractional, saturating) and the accumulators clear,
| and may leave it as it likes. The writer takes %d0, %d1, %a0 and %a1 as any
| C routine does.
|
| Handlers that rest (core_ob_send_rest, obsend.h): when all of them do, the
| writer alone, as with none.
core_ob_send_site:
        move.l  core_ob_send_resting,%d0
        beq.s   1f
        cmp.l   core_ob_send_handlers,%d0
        beq.s   8f
1:      tst.l   ev_ob_send
        bne.s   2f
8:      jmp     0x40005c6e
2:
        lea     (-32,%sp),%sp
        move.l  %macsr,%d0
        move.l  %d0,(%sp)
        clr.l   %d1
        move.l  %d1,%macsr
        move.l  %acc0,%d1
        move.l  %d1,(4,%sp)
        move.l  %acc1,%d1
        move.l  %d1,(8,%sp)
        move.l  %acc2,%d1
        move.l  %d1,(12,%sp)
        move.l  %acc3,%d1
        move.l  %d1,(16,%sp)
        move.l  %accext01,%d1
        move.l  %d1,(20,%sp)
        move.l  %accext23,%d1
        move.l  %d1,(24,%sp)
        move.l  %mask,%d1
        move.l  %d1,(28,%sp)
        movclr.l %acc0,%d1
        movclr.l %acc1,%d1
        movclr.l %acc2,%d1
        movclr.l %acc3,%d1
        moveq   #-1,%d1
        move.l  %d1,%mask
        move.l  #0xa0,%d1
        move.l  %d1,%macsr
        move.l  (44,%sp),-(%sp)         | the frames (12 + 32)
        move.l  (40,%sp),-(%sp)         | the buffer (4 + 32 + 4)
        jsr     core_ob_send_tell
        addq.l  #8,%sp
        clr.l   %d1
        move.l  %d1,%macsr
        move.l  (4,%sp),%d1
        move.l  %d1,%acc0
        move.l  (8,%sp),%d1
        move.l  %d1,%acc1
        move.l  (12,%sp),%d1
        move.l  %d1,%acc2
        move.l  (16,%sp),%d1
        move.l  %d1,%acc3
        move.l  (20,%sp),%d1
        move.l  %d1,%accext01
        move.l  (24,%sp),%d1
        move.l  %d1,%accext23
        move.l  (28,%sp),%d1
        move.l  %d1,%mask
        move.l  (%sp),%d1
        move.l  %d1,%macsr
        lea     (32,%sp),%sp
        jmp     0x40005c6e

| void core_ob_send_rest(int on): one more handler rests (on), or one fewer.
| One instruction each, so any context may
        .globl  core_ob_send_rest
core_ob_send_rest:
        tst.l   4(%sp)
        beq.s   1f
        addq.l  #1,core_ob_send_resting
        rts
1:      subq.l  #1,core_ob_send_resting
        rts

        .bss
        .align  2
        .globl  core_ob_send_handlers
        .hidden core_ob_send_handlers
core_ob_send_resting:
        .space  4
core_ob_send_handlers:                  | how many there are, from their first run (modpoints.c)
        .space  4
        .text
