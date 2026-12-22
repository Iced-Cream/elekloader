/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.38: another build's project on a boot without the +Drive's mods
 * (store.c, proj_finish; core_store_guard_auto's bit 1). Until they load,
 * nothing here can read what a build without core storage kept in a project
 * (Sidecar 0.5.3), and stock turns the hidden machines it can't run into
 * DISABLE as a kit loads. Such a project runs with the guard on, its mod
 * lock rows stay, and a save keeps those machines. OS 1.74's offsets. */

#define KITS_AT 0x19d3fb
#define WORKING_KIT 0x19c9c5
#define KIT_STORED 2610
#define KIT_SPARE (0x7c6 + 0x50)
#define KIT_SOUNDS 46
#define SOUND_STORED 162
#define SOUND_ID 0x73
#define SOUND_MACHINE 0x7c
#define DISABLE 27                              /* what a kit load gives a track its voice can't run */

static int hidden(unsigned m)
{
    return m >= 34 && m <= 52;
}

/* a stored kit's 12 sounds carry no layout ID, and it has a hidden machine or
 * bytes in stock's spare ones */
static int foreign_kit(const unsigned char *k)
{
    const unsigned char *s = k + KIT_SOUNDS;
    int t, j, id = 0, seen = 0;
    for (t = 0; t < 12; t++, s += SOUND_STORED) {
        for (j = 0; j < 4; j++)
            id |= s[SOUND_ID + j];
        seen |= hidden(s[SOUND_MACHINE]);
    }
    for (j = 0; j < 8; j++)
        seen |= k[KIT_SPARE + j];
    return !id && seen;
}

/* 1 when a project image holds a kit another build's mod kept data in */
int core_foreign_image(const unsigned char *img)
{
    int i;
    for (i = 0; i < 128; i++)
        if (foreign_kit(img + KITS_AT + KIT_STORED * i))
            return 1;
    return foreign_kit(img + WORKING_KIT);
}

/* stored sound to, just saved over one with machine was: the DISABLE a kit
 * load gave the live sound doesn't replace a hidden machine */
void core_foreign_sound(unsigned char *to, unsigned was)
{
    if (hidden(was) && to[SOUND_MACHINE] == DISABLE)
        to[SOUND_MACHINE] = was;
}

static void kit_machines(unsigned char *to, const unsigned char *from, int all)
{
    int t;
    to += KIT_SOUNDS;
    from += KIT_SOUNDS;
    for (t = 0; t < 12; t++, to += SOUND_STORED, from += SOUND_STORED)
        if (all)
            to[SOUND_MACHINE] = from[SOUND_MACHINE];
        else
            core_foreign_sound(to, from[SOUND_MACHINE]);
}

/* the same for the 128 kits and the working kit of a whole image; with all,
 * every machine as from has it (to is to be from's stored copy) */
void core_foreign_kits(unsigned char *to, const unsigned char *from, int all)
{
    int i;
    for (i = 0; i < 128; i++)
        kit_machines(to + KITS_AT + KIT_STORED * i, from + KITS_AT + KIT_STORED * i, all);
    kit_machines(to + WORKING_KIT, from + WORKING_KIT, all);
}
