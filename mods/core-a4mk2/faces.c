/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-a4mk2 0.18: knob faces and parameter guards (README, "Knob faces
 * (0.18)"; analog-four-mk2/pages.h has the tables), core-ar2's
 * core_knob_faces and core_param_guards. OS 1.56.
 *
 * Which sound. Stock's range and UI record lookups get only the id, and a
 * face follows the sound. The Rytm's core asks for the current track's. The
 * A4 also sets other tracks' sounds: a knob turned with a track key held
 * (all four tracks, 0x40025d46), a CC or NRPN on another track's channel. Each set's
 * live sound is *(set + 0x14)'s vtable +0x28, which stock's setters write to
 * whatever their track argument says. So the synth set's methods that ask a
 * range note their sound for the call (faces.c's wrappers in its vtable at
 * 0x401a164c), and a lookup without one takes the current track's.
 *
 * Vtable +0x08 and +0x10 (reset all, one: 0x4009e8d8, 0x4009e938), +0x1c
 * (RANDOMIZE, 0x400a11b0), +0x20 (step, 0x4009f4dc), +0x34 (turn, 0x4009e98c)
 * and, through ui.c's ev_param_set entries, +0x30 and +0x38 (the setters,
 * 0x400a0046, 0x400a0cec). The four-track turn asks range(id) itself: the
 * address it loads, the operand at 0x40025dea, is looks.s's core_multi_range.
 *
 * The UI and the MIDI task set parameters, so a note belongs to the task that
 * made it: notes are on the wrappers' stacks, in one list, each with its task
 * (stock's running task, 0x4287c5a4). A nested call's note comes first. */
#include <stdint.h>
#include "analog-four-mk2/pages.h"
#include "analog-four-mk2/moments.h"

#define STOCK_IDS 0x127
#define OWN_FIRST 0x200
#define RECORDS 0x40186af4u             /* the parameter records, 0x38 bytes an id */
#define REC(id) (RECORDS + 0x38u * (uint32_t)(id))
#define REC_KIND(id) (*(const int32_t *)REC(id))    /* 1 synth, 7 FX, 8 CV */
#define REC_LONG(id) (*(const char *const *)(REC(id) + 0x28))
#define REC_SHORT(id) (*(const char *const *)(REC(id) + 0x30))
#define REC_CATEGORY(id) (*(const char *const *)(REC(id) + 0x34))
#define KIND_SYNTH 1
void core_param_range(int32_t *out, int32_t id);        /* looks.c */

#define TASK (*(void *volatile *)0x4287c5a4)
#define KIT_SOUNDS 0x1c                 /* a live kit's 4 sounds */
#define SOUND_SIZE 0x152

extern const struct core_knob_faces *const core_knob_faces[];   /* zero-terminated */
extern const core_param_guard_t core_param_guards[];            /* zero-terminated */

struct note {
    struct note *next;
    void *task, *sound;
    int32_t plain;
};

static struct note *notes;

static unsigned short irq_mask(void)
{
    unsigned short sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory");
    return sr;
}

static void irq_restore(unsigned short sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

static void note_in(struct note *n, void *sound, int32_t plain)
{
    unsigned short sr = irq_mask();
    n->task = TASK;
    n->sound = sound;
    n->plain = plain;
    n->next = notes;
    notes = n;
    irq_restore(sr);
}

static void note_out(struct note *n)
{
    unsigned short sr = irq_mask();
    struct note **p;
    for (p = &notes; *p; p = &(*p)->next)
        if (*p == n) {
            *p = n->next;
            break;
        }
    irq_restore(sr);
}

/* this task's newest note into *out: 1, or 0 for none */
static int noted(struct note *out)
{
    unsigned short sr = irq_mask();
    const struct note *n;
    void *task = TASK;
    for (n = notes; n && n->task != task; n = n->next)
        ;
    if (n)
        *out = *n;
    irq_restore(sr);
    return n != 0;
}

/* store.c: stock initializes a sound (its defaults are range's third long):
 * this task's ranges are the records' own until core_range_plain_end */
_Static_assert(sizeof(struct note) == 16, "store.c's unsigned note[4]");

void core_range_plain_begin(void *note)
{
    note_in(note, 0, 1);
}

void core_range_plain_end(void *note)
{
    note_out(note);
}

int core_range_plain(void)
{
    struct note n;
    return notes && noted(&n) && n.plain;
}

/* ================================ faces =================================== */

static int synth_id(int32_t id)
{
    return id >= OWN_FIRST || REC_KIND(id) == KIND_SYNTH;
}

/* id's face for sound, 0 for stock's; sound 0: the sound this task is
 * setting, else the current track's. An FX or CV id's sound is always 0. */
const struct core_knob_face *core_knob_face(int32_t id, void *sound)
{
    const struct core_knob_faces *const *e = core_knob_faces;
    const struct core_knob_face *f;
    struct note n;
    if (!*e || id <= 0 || (id >= STOCK_IDS && id < OWN_FIRST))
        return 0;
    if (!synth_id(id))
        sound = 0;
    else if (!sound) {
        if (notes && noted(&n) && n.sound)
            sound = n.sound;
        else
            sound = core_current_sound_item();
    }
    for (; *e; e++)
        if (id >= (*e)->first && id <= (*e)->last && (*e)->face && (f = (*e)->face(id, sound)) != 0)
            return f;
    return 0;
}

/* a set's live sound; 0 for an FX or CV set or one without a sound. Stock
 * returns it in %d0, so it is typed as a number. */
static void *set_sound(void *set)
{
    uint32_t model;
    if (((const int32_t *)set)[1] != KIND_SYNTH || !(model = ((const uint32_t *)set)[5]))
        return 0;
    return (void *)(*(uint32_t (**)(uint32_t))(*(const uint32_t *)model + 0x28))(model);
}

/* a knob's label and name for the set's sound (dests.c), 0 for stock's */
const char *core_face_label(void *set, int32_t id, int32_t long_name)
{
    const struct core_knob_face *f;
    if (!core_knob_faces[0])
        return 0;
    f = core_knob_face(id, set_sound(set));
    return f ? (long_name ? f->name : f->label) : 0;
}

/* ---- destinations (dests.c, dests.s) ----
 * A stock id's label, name and category in a destination's texts under its
 * face, asked with core_face_dst set. A face with the record's own label is
 * the same parameter and keeps stock's names. */
int32_t core_face_dst;

/* the last list's set's sound: the list's items are drawn from their ids
 * alone, and a macro's target can be another track's */
static void *list_sound;

void core_face_list(void *set)
{
    list_sound = set_sound(set);
}

static const struct core_knob_face *dst_face(int32_t id, void *sound)
{
    const struct core_knob_face *f;
    const char *a, *b;
    if (id <= 0 || id >= STOCK_IDS || !core_knob_faces[0])
        return 0;
    core_face_dst = 1;
    f = core_knob_face(id, sound);
    core_face_dst = 0;
    if (f && (a = f->label) != 0 && (b = REC_SHORT(id)) != 0) {
        while (*a && *a == *b)
            a++, b++;
        if (*a == *b)
            return 0;
    }
    return f;
}

/* a synth track's (0..3) sound in the current kit; 0: another track */
static void *track_sound(int32_t track)
{
    uint8_t *kit = core_current_kit_item();
    return kit && (uint32_t)track < 4 ? kit + KIT_SOUNDS + SOUND_SIZE * track : 0;
}

const char *core_face_dst_short(int32_t id, int32_t track)
{
    const struct core_knob_face *f = dst_face(id, track_sound(track));
    return f ? f->label : 0;
}

int core_face_dst_names(int32_t id, const char **name, const char **category)
{
    const struct core_knob_face *f = dst_face(id, list_sound);
    if (!f || !f->name)
        return 0;
    *name = f->name;
    *category = REC_CATEGORY(id);
    return 1;
}

const char *core_face_dst_category(int32_t id)
{
    return REC_CATEGORY(id);
}

/* ================================ guards ================================== */

/* a set of id on the synth set's sound, before stock's setter (ui.c): 1 when
 * a guard refuses it, with the value the parameter holds in *stored. The
 * track is the sound's place in the current kit, as stock's own argument can
 * be -1 (a reset, an undo); a sound outside the kit has none to ask about. */
int core_guarded(void *set, int32_t id, int32_t *stored)
{
    const core_param_guard_t *g = core_param_guards;
    uint8_t *kit, *s;
    uint32_t at;
    if (!*g || !(s = set_sound(set)) || !(kit = core_current_kit_item()))
        return 0;
    at = (uint32_t)(s - kit) - KIT_SOUNDS;
    if (at >= SOUND_SIZE * 4 || at % SOUND_SIZE)
        return 0;
    for (; *g; g++)
        if ((*g)((int32_t)(at / SOUND_SIZE), id, stored) == 1)
            return 1;
    return 0;
}

/* ====================== the synth set's noted methods ===================== */

#define NOTED(set, call) do {                   \
        struct note n;                          \
        uint32_t r;                             \
        if (!core_knob_faces[0])                \
            return (call);                      \
        note_in(&n, set_sound(set), 0);         \
        r = (call);                             \
        note_out(&n);                           \
        return r;                               \
    } while (0)

typedef uint32_t (*m1_t)(void *);
typedef uint32_t (*m2_t)(void *, int32_t);
typedef uint32_t (*m4_t)(void *, int32_t, int32_t, int32_t);
typedef uint32_t (*m5_t)(void *, int32_t, int32_t, int32_t, int32_t);
typedef uint32_t (*m6_t)(void *, int32_t, int32_t, int32_t, int32_t, int32_t);

/* looks.s, for 0x40025d46: range(id) for set's sound, not the current track's */
void core_face_range(void *set, int32_t *out, int32_t id)
{
    struct note n;
    note_in(&n, set_sound(set), 0);
    core_param_range(out, id);
    note_out(&n);
}

/* +0x08: every parameter to its default */
uint32_t core_face_reset_all(void *set)
{
    NOTED(set, ((m1_t)0x4009e8d8)(set));
}

/* +0x10: id to its default */
uint32_t core_face_reset(void *set, int32_t id)
{
    NOTED(set, ((m2_t)0x4009e938)(set, id));
}

/* +0x1c: RANDOMIZE's one parameter */
uint32_t core_face_random(void *set, int32_t id)
{
    NOTED(set, ((m2_t)0x400a11b0)(set, id));
}

/* +0x20: value stepped by delta within the range (a trig held too) */
uint32_t core_face_step(void *set, int32_t id, int32_t value, int32_t delta)
{
    NOTED(set, ((m4_t)0x4009f4dc)(set, id, value, delta));
}

/* +0x34: a knob's turn */
uint32_t core_face_turn(void *set, int32_t id, int32_t delta, int32_t track, int32_t func, int32_t took)
{
    NOTED(set, ((m6_t)0x4009e98c)(set, id, delta, track, func, took));
}

/* +0x30, +0x38: the setters, from ui.c's wrappers */
uint32_t core_face_pset(void *set, int32_t id, int32_t value, int32_t track, int32_t rec, int32_t notify)
{
    NOTED(set, ((m6_t)0x400a0046)(set, id, value, track, rec, notify));
}

uint32_t core_face_pset2(void *set, int32_t id, int32_t value, int32_t track, int32_t rec)
{
    NOTED(set, ((m5_t)0x400a0cec)(set, id, value, track, rec));
}
