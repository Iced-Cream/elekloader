| SPDX-License-Identifier: GPL-2.0-or-later
| store-check: the SETTINGS rows' label callbacks. The firmware's MenuItem
| calls each as a std::function returning a std::string: the string to build
| is at a0 (the return slot), and d0 returns a0. The firmware's own labels
| are this routine with their own text:
| std::string(a0, text, allocator) through STRING_CTOR (mod.json defsym).
| From 1.4 three rows share one tail, as scope-check-a4mk2's do.
        .text
        .globl  sc_label
        .globl  sc_label2
        .globl  sc_label3
        .align  2
sc_label:
        pea     sc_name
        bra.s   sc_label_any
| (1.4) COLD CLEAR's label
sc_label2:
        pea     sc_name2
        bra.s   sc_label_any
| (1.4) COLD FILL's label
sc_label3:
        pea     sc_name3
sc_label_any:
        move.l  (%sp)+, %d1
        link    %a6, #-4
        move.l  %d2, -(%sp)
        pea     -1(%a6)                 | the allocator, a byte on the frame
        move.l  %d1, -(%sp)
        move.l  %a0, %d2
        move.l  %a0, -(%sp)
        jsr     STRING_CTOR
        lea     12(%sp), %sp
        move.l  %d2, %d0
        move.l  -8(%a6), %d2
        unlk    %a6
        rts

sc_name:
        .asciz  "STORE CHECK"
sc_name2:
        .asciz  "COLD CLEAR"
sc_name3:
        .asciz  "COLD FILL"
