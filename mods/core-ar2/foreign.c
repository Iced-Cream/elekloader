/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.NN: another build's project on a boot without the +Drive's mods
 * (store.c, proj_finish; core_store_foreign). Until they load,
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

/* ---- the machines a load took away, on any boot without their mod ----
 * A project of this build's own layout runs without the guard, and stock's
 * load gives a track on a hidden machine nobody fills DISABLE. The live
 * sound's own number is noted here as it loads, and every save of that sound
 * puts it back in place of the DISABLE: the working project a restart keeps,
 * SAVE KIT, SAVE PROJECT. A machine set since (DISABLE too) drops the note.
 * By live sound: the 128 edited kits', the 128 saved ones', the pool's. */
#ifndef LIVE_KITS                               /* tests/core_ar2_foreign_host.c: its own */
#define LIVE_KITS ((unsigned char *)0x407c89cb + 0xa8cf18)
#define LIVE_POOL ((unsigned char *)0x407c89cb + 0xb4b27c)
#endif
#define LIVE_KITS_SAVED 0x4f180
#define LIVE_KIT_SIZE 2531
#define LIVE_KIT_SOUNDS 42
#define LIVE_SOUND_SIZE 152
#define LIVE_MACHINE 104
#define KIT_NOTES (2 * 128 * 12)

static unsigned char lost[KIT_NOTES + 128];

/* the note of a live sound, 0 for any other address */
static unsigned char *note_of(const unsigned char *live)
{
    unsigned long o = live - LIVE_KITS;
    unsigned saved = 0;
    if (live >= LIVE_KITS && o >= LIVE_KITS_SAVED) {
        o -= LIVE_KITS_SAVED;
        saved = 128 * 12;
    }
    if (live >= LIVE_KITS && o < 128 * LIVE_KIT_SIZE) {
        unsigned k = o / LIVE_KIT_SIZE, at = o % LIVE_KIT_SIZE;
        if (at < LIVE_KIT_SOUNDS || (at - LIVE_KIT_SOUNDS) % LIVE_SOUND_SIZE || (at - LIVE_KIT_SOUNDS) / LIVE_SOUND_SIZE >= 12)
            return 0;
        return lost + saved + 12 * k + (at - LIVE_KIT_SOUNDS) / LIVE_SOUND_SIZE;
    }
    o = live - LIVE_POOL;
    if (live >= LIVE_POOL && o < 128 * LIVE_SOUND_SIZE && o % LIVE_SOUND_SIZE == 0)
        return lost + KIT_NOTES + o / LIVE_SOUND_SIZE;
    return 0;
}

/* a live sound was loaded from a stored one with machine m */
void core_lost_loaded(const unsigned char *live, unsigned m)
{
    unsigned char *n = note_of(live);
    if (n)
        *n = hidden(m) && live[LIVE_MACHINE] == DISABLE ? m : 0;
}

/* a live kit was, whose load sets the DISABLEs once its sounds are in */
void core_lost_kit_loaded(const unsigned char *live, const unsigned char *src)
{
    int t;
    for (t = 0; t < 12; t++)
        core_lost_loaded(live + LIVE_KIT_SOUNDS + LIVE_SOUND_SIZE * t, src[KIT_SOUNDS + SOUND_STORED * t + SOUND_MACHINE]);
}

/* a live sound's machine is being set, or the sound starts anew */
void core_lost_forget(const unsigned char *live)
{
    unsigned char *n = live ? note_of(live) : 0;
    if (n)
        *n = 0;
}

void core_lost_reset(void)
{
    unsigned i;
    for (i = 0; i < sizeof lost; i++)
        lost[i] = 0;
}

/* a live sound was saved into to */
void core_lost_saved(unsigned char *to, const unsigned char *live)
{
    unsigned char *n = note_of(live);
    if (!n || !*n)
        return;
    if (live[LIVE_MACHINE] != DISABLE)
        *n = 0;                                 /* another machine came (a paste, a sound load) */
    else if (to[SOUND_MACHINE] == DISABLE)
        to[SOUND_MACHINE] = *n;
}

/* RELOAD KIT, before stock copies kit k's saved sounds over the edited ones */
void core_lost_reload(int k)
{
    int t;
    for (t = 0; (unsigned)k < 128 && t < 12; t++)
        lost[12 * k + t] = lost[12 * (128 + k) + t];
}

/* SAVE KIT of edited kit from into kit to: before stock's routine (done 0)
 * the saved kit takes the notes, and the edited one, which stock may set from
 * it; after it (done 1) an edited sound that is still its own takes its back */
void core_lost_save_kit(int from, int to, int done)
{
    static unsigned char was[12];
    const unsigned char *a, *b;
    int t, j;
    if ((unsigned)from >= 128 || (unsigned)to >= 128)
        return;
    for (t = 0; t < 12; t++) {
        if (!done) {
            was[t] = lost[12 * to + t];
            lost[12 * to + t] = lost[12 * (128 + to) + t] = lost[12 * from + t];
            continue;
        }
        a = LIVE_KITS + LIVE_KIT_SIZE * from + LIVE_KIT_SOUNDS + LIVE_SOUND_SIZE * t;
        b = LIVE_KITS + LIVE_KIT_SIZE * to + LIVE_KIT_SOUNDS + LIVE_SOUND_SIZE * t;
        for (j = 0; j < LIVE_SOUND_SIZE && a[j] == b[j]; j++)
            ;
        if (j < LIVE_SOUND_SIZE)
            lost[12 * to + t] = was[t];
    }
}
