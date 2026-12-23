/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.38: a sound that plays no sample keeps no reference to one (pages.h, core_sound_no_samples; smplref.s). */
#include <stdint.h>

#define SAMPLE_REF 0x7c                 /* a live sound's reference: 16 bytes */

typedef int (*core_sound_no_sample_t)(const void *sound);           /* pages.h */
extern const core_sound_no_sample_t core_sound_no_samples[];        /* zero-terminated */

/* obj, stock's sound object: 1 when a mod says that its sound plays no sample, its reference then empty (stock's own
 * empty value, 0x4027c548). The object's vtable +40 answers the live sound in %d0, where gcc would read a returned
 * pointer from %a0. */
int32_t core_sample_ref_off(void *obj)
{
    const core_sound_no_sample_t *f;
    uint8_t *snd = 0;
    int k;
    if (!core_sound_no_samples[0])
        return 0;
    snd = (uint8_t *)(*(uintptr_t (**)(void *))(*(char **)obj + 40))(obj);
    if (!snd)
        return 0;
    for (f = core_sound_no_samples; *f; f++)
        if ((*f)(snd) == 1) {
            for (k = 0; k < 16; k++)
                snd[SAMPLE_REF + k] = k < 4 ? 0xff : 0;
            return 1;
        }
    return 0;
}
