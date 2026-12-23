| SPDX-License-Identifier: GPL-2.0-or-later
| Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
| Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
| core-ar2 0.38: a sound's reference to its sample (core_sound_no_samples,
| smplref.c). Stock keeps with a sound which sample SMP's slot holds:
| 0x400bd33e(sound object, force) writes it from the slot, each time an edit
| goes to the stored sound and before a sound is saved; 0x400bd68c(sound
| object, load) finds the sample's slot when a sound or a kit is loaded,
| writes it over SMP's word, and with load brings a missing sample in. For a
| sound that a mod says plays no sample, both empty the reference and leave
| the word alone; the second answers 1, as stock does for an empty one.
        .text
        .globl  core_sample_ref_make_site, core_sample_ref_find_site

| 0x400bd33e: `lea -32(%sp),%sp; movem.l %d2-%d3/%a2-%a3,(%sp)`
        .align  2
core_sample_ref_make_site:
        move.l  4(%sp),-(%sp)
        jsr     core_sample_ref_off
        addq.l  #4,%sp
        tst.l   %d0
        beq.s   1f
        rts
1:      lea     -32(%sp),%sp
        movem.l %d2-%d3/%a2-%a3,(%sp)
        jmp     0x400bd346

| 0x400bd68c: `lea -72(%sp),%sp; movem.l %d2-%d6/%a2-%a6,(%sp)`
        .align  2
core_sample_ref_find_site:
        move.l  4(%sp),-(%sp)
        jsr     core_sample_ref_off
        addq.l  #4,%sp
        tst.l   %d0
        beq.s   1f
        rts                               | %d0 is 1
1:      lea     -72(%sp),%sp
        movem.l %d2-%d6/%a2-%a6,(%sp)
        jmp     0x400bd694
