/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.38: whether SMP's knob is a plain one now (pages.h, core_knob_no_lists; smplist.s), and the sample list
 * closed for a mod (core_sample_list_close). */
#include <stdint.h>

#define REC_SMP 41                      /* the only stock id asked for: the one the SAMPLE view knows */

typedef int (*core_knob_no_list_t)(int32_t id);     /* pages.h */
extern const core_knob_no_list_t core_knob_no_lists[];     /* zero-terminated */

int32_t core_smpl_plain(void)
{
    const core_knob_no_list_t *f;
    for (f = core_knob_no_lists; *f; f++)
        if ((*f)(REC_SMP) == 1)
            return 1;
    return 0;
}

/* The list a turn of SMP opens (SampleListView) keeps the slot it was opened
 * on, its track, and a function that sets SMP, which it has not when it
 * edits a held step's lock. Stock closes it as NO does when the selected
 * track changes (0x400e444a), but not when the track's machine or sound
 * does. */
#ifndef LIST_CLOSE                      /* the host test's own */
#define LIST_CLOSE ((void (*)(void *, int32_t))0x400e43c0)      /* (list, 0) as NO: SMP set back, "Confirm?" taken down */
#define VIEW_POP ((void (*)(void *))0x40078624)                 /* off the screen at the next pass, no more */
#define POPUP ((void *(*)(void))0x401816f4)
#define POPUP_DOWN ((void (*)(void *))0x40036040)
#endif
#define VT_SAMPLE_LIST 0x401e7384u
#define VIEW_CLOSED 0x30                /* a byte: popped already */
#define LIST_TRACK 0xd8

extern void *core_view_of(uint32_t vt);

int core_sample_list_close(int32_t track, int32_t put_back)
{
    uint8_t *list = core_view_of(VT_SAMPLE_LIST);
    if (!list || list[VIEW_CLOSED] || *(int32_t *)(list + LIST_TRACK) != track)
        return 0;
    if (put_back) {
        LIST_CLOSE(list, 0);
    } else {
        VIEW_POP(list);
        POPUP_DOWN(POPUP());
    }
    return 1;
}
