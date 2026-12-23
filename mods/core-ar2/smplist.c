/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.38: whether SMP's knob is a plain one now (pages.h, core_knob_no_lists; smplist.s). */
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
