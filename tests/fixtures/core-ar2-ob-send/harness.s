| core-ar2's ev_ob_send site (modpoints.s, core_ob_send_site), run in unicorn
| by tests/test_core_ar2_ob_send.py: the block driver's side of the call with
| a MAC unit the test fills, and a stand-in for stock's packet writer (the
| test points 0x40005c6e at stock_writer) that notes its arguments, the
| buffer's words 10 and 11 as it finds them, and the MAC unit.
        .text
        .globl  _start
_start:
        lea     in_mac,%a0
        bsr     mac_load
        move.l  #0x2222,%d2
        movea.l #0xa2a2,%a2
        pea     32.w
        clr.l   -(%sp)
        pea     rx
        jsr     core_ob_send_site       | in place of jsr 0x40005c6e
        lea     (12,%sp),%sp
        move.l  %d2,out_d2
        move.l  %a2,out_a2
        move.l  %sp,out_sp
        .globl  done
done:   bra.s   done

        .globl  stock_writer
stock_writer:
        addq.l  #1,writer_calls
        lea     writer_mac,%a0
        bsr     mac_save
        move.l  (4,%sp),%d0
        move.l  %d0,writer_args
        move.l  (8,%sp),%d0
        move.l  %d0,writer_args+4
        move.l  (12,%sp),%d0
        move.l  %d0,writer_args+8
        move.l  rx+40,%d0
        move.l  %d0,writer_saw
        move.l  rx+44,%d0
        move.l  %d0,writer_saw+4
        rts

| the MAC unit to and from eight words at (%a0): MACSR, ACC0..3, ACCext01,
| ACCext23, MASK
mac_save:
        move.l  %macsr,%d0
        move.l  %d0,(%a0)
        clr.l   %d1
        move.l  %d1,%macsr
        move.l  %acc0,%d1
        move.l  %d1,(4,%a0)
        move.l  %acc1,%d1
        move.l  %d1,(8,%a0)
        move.l  %acc2,%d1
        move.l  %d1,(12,%a0)
        move.l  %acc3,%d1
        move.l  %d1,(16,%a0)
        move.l  %accext01,%d1
        move.l  %d1,(20,%a0)
        move.l  %accext23,%d1
        move.l  %d1,(24,%a0)
        move.l  %mask,%d1
        move.l  %d1,(28,%a0)
        move.l  %d0,%macsr
        rts
mac_load:
        clr.l   %d1
        move.l  %d1,%macsr
        move.l  (4,%a0),%d1
        move.l  %d1,%acc0
        move.l  (8,%a0),%d1
        move.l  %d1,%acc1
        move.l  (12,%a0),%d1
        move.l  %d1,%acc2
        move.l  (16,%a0),%d1
        move.l  %d1,%acc3
        move.l  (20,%a0),%d1
        move.l  %d1,%accext01
        move.l  (24,%a0),%d1
        move.l  %d1,%accext23
        move.l  (28,%a0),%d1
        move.l  %d1,%mask
        move.l  (%a0),%d1
        move.l  %d1,%macsr
        rts

| a handler that notes the MAC unit it starts with and leaves another
        .globl  dirty
dirty:
        addq.l  #1,dirty_calls
        lea     dirty_mac,%a0
        bsr     mac_save
        move.l  #0x40,%d0
        move.l  %d0,%macsr
        move.l  #0x1234,%d0
        move.l  %d0,%mask
        move.l  #0x7fff1234,%d0
        mac.l   %d0,%d0,%acc0
        mac.l   %d0,%d0,%acc1
        mac.l   %d0,%d0,%acc2
        mac.l   %d0,%d0,%acc3
        rts

        .data
        .balign 4
        .globl  in_mac, writer_mac, dirty_mac, writer_args, writer_saw, writer_calls, dirty_calls
        .globl  out_d2, out_a2, out_sp, rx
        .globl  ev_ob_send, ev_trig_vel, ev_param_block, ev_analog_frame
in_mac:         .long 0, 0, 0, 0, 0, 0, 0, 0
writer_mac:     .long 0, 0, 0, 0, 0, 0, 0, 0
dirty_mac:      .long 0, 0, 0, 0, 0, 0, 0, 0
writer_args:    .long 0, 0, 0
writer_saw:     .long 0, 0
writer_calls:   .long 0
dirty_calls:    .long 0
out_d2:         .long 0
out_a2:         .long 0
out_sp:         .long 0
ev_ob_send:     .long 0, 0, 0, 0        | the event's table, filled by the test
ev_trig_vel:    .long 0
ev_param_block: .long 0
ev_analog_frame: .long 0
rx:             .space 32*48            | the receive buffer: 32 frames of 12 words
