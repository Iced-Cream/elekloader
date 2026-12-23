| SPDX-License-Identifier: GPL-2.0-or-later
| Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
| Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
| core-ar2 0.38: SMP's knob without the sample list (core_knob_no_lists,
| smplist.c). The SAMPLE view has a turn and a key handler of its own, which
| open and follow the list for SMP's id (41) and then call every parameter
| page's, 0x40039f3c and 0x4003a544. While a mod answers for 41, both hand
| the event straight to those, so SMP's record turns and pushes as a knob of
| any other page does. Taken at the entries, not in the vtable (0x401e3420):
| a second base's thunk (0x400d2b28) branches to the turn handler too.
| The arguments, view and event, are where the page's handlers want them.
        .text
        .globl  core_smpl_turn_site, core_smpl_key_site

| 0x400d2a38: `link.w %fp,#-32; movem.l %d2-%d4/%a2-%a4,(%sp)`
        .align  2
core_smpl_turn_site:
        jsr     core_smpl_plain
        tst.l   %d0
        beq.s   1f
        jmp     0x40039f3c
1:      link.w  %fp,#-32
        movem.l %d2-%d4/%a2-%a4,(%sp)
        jmp     0x400d2a40

| 0x400d2b30: `link.w %fp,#-48; movem.l %d2-%d6/%a2-%a3,(%sp)`
        .align  2
core_smpl_key_site:
        jsr     core_smpl_plain
        tst.l   %d0
        beq.s   1f
        jmp     0x4003a544
1:      link.w  %fp,#-48
        movem.l %d2-%d6/%a2-%a3,(%sp)
        jmp     0x400d2b38
