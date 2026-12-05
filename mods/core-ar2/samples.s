| SPDX-License-Identifier: GPL-2.0-or-later
| core-ar2 (unreleased): the sites of the sample services (samples.c;
| elekloader/sdk/include/analog-rytm-mk2/samples.h). Every address is OS
| 1.74's. A function's site is its first whole instructions, which its
| _stock body re-emits before jumping back in.
        .text
        .globl  core_span_site, core_sample_clear_site, core_sample_clear_stock
        .globl  core_sound_rows_site
        .align  2

| 0x4011bf44(STA, END, frames) -> %d0 the start frame, %d1 the end frame,
| in the audio interrupt, 8 times a block. Both callers (0x4011c2a4,
| 0x4011c84c) point %a2 at the track's sound block, track t's at
| 0x8000f776 + 0x54 (t + 1). With a span set for t, its frames; else
| stock's. Only %d0 and %d1 change, as in stock's (it keeps the MAC's
| accumulators to itself; core leaves them alone).
        .equ    BLOCK0, 0x8000f776 + 0x54       | track 0's %a2
core_span_site:
        move.l  %a2,%d0
        subi.l  #BLOCK0,%d0
        cmpi.l  #12 * 0x54,%d0
        bcc.s   9f                              | not a track's block (unsigned)
        divu.w  #0x54,%d0                       | the track; the remainder above
        move.l  %d0,%d1
        swap    %d1
        tst.w   %d1
        bne.s   9f
        mvz.w   %d0,%d0
        move.l  %a0,-(%sp)
        lea     core_span_sel,%a0
        mvz.b   (%a0,%d0.l),%d1                 | 0 none, 1 or 2 its buffer
        beq.s   8f
        lsl.l   #4,%d0                          | 16 bytes a track
        lsl.l   #3,%d1                          | 8 a buffer
        add.l   %d1,%d0
        lea     core_span_v - 8,%a0
        adda.l  %d0,%a0
        move.l  (%a0)+,%d0
        move.l  (%a0),%d1
        movea.l (%sp)+,%a0
        rts
8:      movea.l (%sp)+,%a0
9:      move.l  %d3,-(%sp)                      | stock's first two instructions
        move.l  #0x44444444,%d3
        jmp     0x4011bf4c

| 0x400b730c(proj, slot): stock's slot clear, through samples.c
core_sample_clear_site:
        move.l  8(%sp),-(%sp)
        move.l  8(%sp),-(%sp)
        jsr     core_sample_clear
        addq.l  #8,%sp
        rts
core_sample_clear_stock:
        link.w  %fp,#-8
        move.l  %a2,-(%sp)
        jmp     0x400b7312

| 0x400ef184, in the sound setup menu's constructor 0x400eef2e: stock's
| jsr (%a5) adds row 1 (0x400727f2(view, row)), then lea 0x20(%sp),%sp.
| Core adds the row, then the mods' rows (core_sound_rows_add), and does
| the lea for stock.
core_sound_rows_site:
        move.l  8(%sp),-(%sp)                   | the row
        move.l  8(%sp),-(%sp)                   | the view
        jsr     (%a5)
        addq.l  #8,%sp
        move.l  4(%sp),-(%sp)                   | the view
        move.l  %a5,-(%sp)                      | the add routine
        jsr     core_sound_rows_add
        addq.l  #8,%sp
        movea.l (%sp)+,%a0
        lea     0x20(%sp),%sp
        jmp     (%a0)
