| SPDX-License-Identifier: GPL-2.0-or-later
| midi-ar2: the menu rows' labels (ui.c). Stock's label functor invoker:
| a std::string made at %a0, %d0 returns %a0. One entry a row, since nothing
| in the call names it.
        .text
        .align  2
        .macro  label name, text
        .globl  \name
\name:
        lea     9f, %a1
        bra.w   make
9:      .asciz  "\text"
        .align  2
        .endm

make:
        link    %a6, #-4
        move.l  %d2, -(%sp)
        pea     -1(%a6)
        move.l  %a1, -(%sp)
        move.l  %a0, %d2
        move.l  %a0, -(%sp)
        jsr     STRING_CTOR
        lea     12(%sp), %sp
        move.l  %d2, %d0
        move.l  -8(%a6), %d2
        unlk    %a6
        rts

        label   midi_label_0, "GLIDE"
        label   midi_label_1, "TIME"
        label   midi_label_2, "TYPE"
        label   midi_label_3, "MODE"
        label   midi_label_4, "ARP"
        label   midi_label_5, "LENGTH"
        label   midi_label_6, "SPEED"
        label   midi_label_7, "RANGE"
        label   midi_label_8, "LEGATO"
        label   midi_label_9, "NOTE LENGTH"
        label   midi_label_10, "NOTE 2"
        label   midi_label_11, "NOTE 3"
        label   midi_label_12, "NOTE 4"
        label   midi_label_13, "ARP SETUP"
        label   midi_label_14, "MIDI CHORD TEST"
        label   midi_label_15, "MIDI STEP TEST"

        label   midi_step_label_0, "STEP 1"
        label   midi_step_label_1, "STEP 2"
        label   midi_step_label_2, "STEP 3"
        label   midi_step_label_3, "STEP 4"
        label   midi_step_label_4, "STEP 5"
        label   midi_step_label_5, "STEP 6"
        label   midi_step_label_6, "STEP 7"
        label   midi_step_label_7, "STEP 8"
        label   midi_step_label_8, "STEP 9"
        label   midi_step_label_9, "STEP 10"
        label   midi_step_label_10, "STEP 11"
        label   midi_step_label_11, "STEP 12"
        label   midi_step_label_12, "STEP 13"
        label   midi_step_label_13, "STEP 14"
        label   midi_step_label_14, "STEP 15"
        label   midi_step_label_15, "STEP 16"
