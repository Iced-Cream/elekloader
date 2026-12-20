| SPDX-License-Identifier: GPL-2.0-or-later
| midi-ar2: the SETTINGS row's label (stepx-check's label.s: std::string at
| a0 through STRING_CTOR, d0 returns a0).
        .text
        .globl  midi_test_label
        .align  2
midi_test_label:
        link    %a6, #-4
        move.l  %d2, -(%sp)
        pea     -1(%a6)
        pea     midi_test_name
        move.l  %a0, %d2
        move.l  %a0, -(%sp)
        jsr     STRING_CTOR
        lea     12(%sp), %sp
        move.l  %d2, %d0
        move.l  -8(%a6), %d2
        unlk    %a6
        rts

midi_test_name:
        .asciz  "MIDI CHORD TEST"
