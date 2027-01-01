/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* a4-digiosc: a digital oscillator a sound, in place of the noise (README.md;
 * analog-four-mk2/digiosc.h for the mods that add them).
 *
 * The sound keeps the oscillator's engine id (dosc_choice, 5 bits of the
 * sound's own, so it goes wherever the sound goes) and five values every
 * oscillator shares (dosc_x1..5, in the sound's extension record: a sound
 * runs one oscillator at a time, and lock codes are few). Core reads both
 * for the voice's own sound and trig, so p-locks and sound locks need
 * nothing here. The three main values are stock's S&H, COL and FAD, only
 * named otherwise (knob faces). */
#include <stdint.h>
#include "analog-four-mk2/digiosc.h"
#include "analog-four-mk2/lock.h"
#include "analog-four-mk2/moments.h"
#include "analog-four-mk2/store.h"

#define TRACKS 4
#define KIT_SOUND(kit, t) ((unsigned char *)(kit) + 0x1c + 0x152 * (t))
#define PAGE_NOISE 7
#define ID_SNH 74                       /* COL 75, FAD 76 */
#define ID_LEV 77
#define ID_AMP_PAN 97
#define PICK_TURN 3                     /* counts a place on knob D and on a short list */
#define SHORT_LIST 32

CORE_KNOBS;
#define ID_PICK CORE_KNOB(0)
#define ID_X CORE_KNOB(1)

STORE_FIELD(dosc_choice);
STORE_FIELD(dosc_x1);
STORE_FIELD(dosc_x2);
STORE_FIELD(dosc_x3);
STORE_FIELD(dosc_x4);
STORE_FIELD(dosc_x5);
static const unsigned x_field[DOSC_XS] = {STORE(dosc_x1), STORE(dosc_x2), STORE(dosc_x3), STORE(dosc_x4),
                                          STORE(dosc_x5)};

extern const struct dosc_osc *const dosc_oscs[];
extern const dosc_watch_fn dosc_watch[];

/* ---- the lists' and MIDI's side of the fields. Not const: the names follow
 * the current track's oscillator, and the choice ends at the highest id. ---- */
#define X_LP(n) {STORE(dosc_x##n), CORE_KNOB(n), 0, 127, "X" #n, "Osc Extra " #n, CORE_LOCK_CATEGORY("DOSC")}
struct core_lock_param dosc_lp[1 + DOSC_XS] = {
    {STORE(dosc_choice), ID_PICK, 0, A4V_IDS - 1, 0, "Digital Osc", CORE_LOCK_CATEGORY("DOSC")},
    X_LP(1), X_LP(2), X_LP(3), X_LP(4), X_LP(5)};
static const char *const x_label[DOSC_XS] = {"X1", "X2", "X3", "X4", "X5"};
static const char *const x_name[DOSC_XS] = {"Osc Extra 1", "Osc Extra 2", "Osc Extra 3", "Osc Extra 4",
                                            "Osc Extra 5"};
_Static_assert(sizeof(struct core_lock_param) == 24, "mod.json's core_lock_params relocations");

struct core_knob_look dosc_pick_look = {ID_PICK, ID_PICK, ID_AMP_PAN, 0, 0, (A4V_IDS - 1) << 8};
const struct core_knob_look dosc_x_look = {ID_X, CORE_KNOB(DOSC_XS), ID_LEV, 0, 0, 127 << 8};

/* ================================ oscillators ============================= */

static const struct dosc_osc *osc_of(uint32_t id)
{
    const struct dosc_osc *const *o;
    if (id)
        for (o = dosc_oscs; *o; o++)
            if ((*o)->engine->id == id)
                return *o;
    return 0;
}

static uint32_t choice(void *sound)
{
    return sound ? core_store_get(STORE(dosc_choice), sound, 0) : 0;
}

const struct dosc_osc *dosc_of_sound(void *sound)
{
    return osc_of(choice(sound));
}

/* 0..127 (8.8) spread over the knob's range (8.8) */
static int32_t spread(const struct dosc_knob *k, int32_t raw)
{
    return k->min * 256 + raw * (k->max - k->min) / 127;
}

static int32_t whole(const struct dosc_knob *k, int32_t raw)
{
    return (spread(k, raw) + 128) >> 8;
}

int32_t dosc_sound_value(void *sound, int k)
{
    const struct dosc_osc *o = dosc_of_sound(sound);
    if (!o || (unsigned)k >= DOSC_XS || !o->x[k].face.label)
        return 0;
    return whole(&o->x[k], (int32_t)core_store_get(x_field[k], sound, 0) << 8);
}

/* =============================== the audio side ============================ */

static const struct dosc_osc *playing[A4V_VOICES];
static uint8_t playing_id[A4V_VOICES];
static int handle[1 + DOSC_XS];

uint32_t dosc_pick(int voice, int track, uint16_t *words)
{
    int v, k;
    (void)track;
    (void)words;
    if (!dosc_oscs[0])
        return 0;
    if (!handle[0]) {
        for (k = 0; k < DOSC_XS; k++)
            handle[1 + k] = core_param_handle(x_field[k]);
        handle[0] = core_param_handle(STORE(dosc_choice));
    }
    core_param_values_voice(voice, handle, 1, 0, &v);
    v = v == CORE_PARAM_NONE ? 0 : (v + 128) >> 8;
    if (v != playing_id[voice]) {
        playing[voice] = osc_of((uint32_t)v);
        playing_id[voice] = v;
    }
    return playing[voice] ? (uint32_t)v : 0;
}

void dosc_values(const struct a4v_play *p, int32_t x[DOSC_XS])
{
    const struct dosc_osc *o = playing[p->voice];
    int k, n = 0, h[DOSC_XS], v[DOSC_XS];
    for (k = 0; k < DOSC_XS; k++) {
        x[k] = 0;
        if (o && o->x[k].face.label)
            h[n++] = handle[1 + k];
    }
    if (!n)
        return;
    core_param_values_voice(p->voice, h, n, 0, v);
    for (k = n = 0; k < DOSC_XS; k++)
        if (o->x[k].face.label) {
            if (v[n] != CORE_PARAM_NONE)
                x[k] = spread(&o->x[k], v[n]);
            n++;
        }
}

#define BLOCK (*(const volatile uint32_t *)0x41865518u)     /* stock's block count */

int dosc_read(const struct a4v_play *p, int32_t x[DOSC_XS])
{
    static uint32_t last;               /* the block of the last read */
    static uint8_t waiting;             /* a bit per voice whose new note has no values yet */
    uint32_t now = BLOCK, bit = 1u << p->voice;
    if (p->flags & A4V_LEFT) {
        waiting &= ~bit;
        return DOSC_KEPT;
    }
    if (p->flags & (A4V_START | A4V_TRIGLESS | A4V_TAKEN))
        waiting |= bit;
    if (now == last)
        return waiting & bit ? DOSC_LATE : DOSC_KEPT;
    /* a voice in turn gives way to a note, one of a later voice in this block too */
    if (!(waiting & bit) && (p->quiet || waiting | p->fresh || (now + p->voice) & 3))
        return DOSC_KEPT;
    last = now;
    waiting &= ~bit;
    dosc_values(p, x);
    return DOSC_READ;
}

/* ================================= the page =============================== */

static const struct core_knob_face noise_face = DOSC_PICK("NOIS", "Digital Osc: Noise");
static const struct core_knob_face gone_face = DOSC_PICK("---", "Digital Osc: Missing");

/* a stock knob the oscillator does not have, or 0..2; an extra, 0..4 */
static const struct dosc_knob *knob(const struct dosc_osc *o, int32_t id)
{
    const struct dosc_knob *k;
    if (!o)
        return 0;
    k = id >= ID_X ? &o->x[id - ID_X] : &o->main[id - ID_SNH];
    return k->face.label ? k : 0;
}

static const struct core_page *page_info(int32_t page)
{
    static struct core_page p = {PAGE_NOISE, "NOISE (P 2/2)", {ID_SNH, ID_SNH + 1, ID_SNH + 2, 0, ID_LEV}};
    const struct dosc_osc *o;
    int32_t k;
    (void)page;
    if (!dosc_oscs[0])
        return 0;
    o = dosc_of_sound(core_current_sound_item());
    p.ids[3] = ID_PICK;
    for (k = 0; k < 3; k++)
        p.ids[k] = !o || o->main[k].face.label ? ID_SNH + k : 0;
    for (k = 0; k < DOSC_XS; k++)
        p.ids[5 + k] = o && o->x[k].face.label ? ID_X + k : 0;
    return &p;
}

const struct core_page_fn dosc_page_fn = {PAGE_NOISE, page_info};

static const struct core_knob_face *face(int32_t id, void *sound)
{
    const struct dosc_osc *o;
    const struct dosc_knob *k;
    if (!sound)
        return 0;
    o = dosc_of_sound(sound);
    if (id == ID_PICK)
        return o ? &o->pick : choice(sound) ? &gone_face : &noise_face;
    k = knob(o, id);
    return k ? &k->face : 0;
}

const struct core_knob_faces dosc_main_faces = {ID_SNH, ID_SNH + 2, face};
const struct core_knob_faces dosc_own_faces = {ID_PICK, CORE_KNOB(DOSC_XS), face};

/* ---- the choice's change ----
 * A newly picked oscillator gets its own defaults: the last one's values
 * mean nothing to it. While knob D is only passing by, each oscillator it
 * leaves is remembered, so turning back brings its values back. */
static struct {
    void *sound;
    uint32_t id, seen;                  /* the last pick here; bit id: x[id] is kept */
    uint8_t x[A4V_IDS][DOSC_XS];
} kept;

static void pick(void *s, uint32_t to)
{
    uint32_t from = choice(s);
    const struct dosc_osc *was = osc_of(from), *o = osc_of(to);
    int k;
    if (kept.sound != s || kept.id != from)
        kept.seen = 0;
    if (was) {
        for (k = 0; k < DOSC_XS; k++)
            kept.x[from][k] = core_store_get(x_field[k], s, 0);
        kept.seen |= 1u << from;
    }
    core_store_set(STORE(dosc_choice), s, 0, to);
    if (o)
        for (k = 0; k < DOSC_XS; k++)
            if (o->x[k].face.label)
                core_store_set(x_field[k], s, 0,
                               kept.seen >> to & 1 ? kept.x[to][k] : (unsigned)o->x[k].face.def >> 8);
    kept.sound = s;
    kept.id = to;
}

/* one step per PICK_TURN counts one way */
static int32_t slow(int32_t id, int32_t dir)
{
    static int32_t last, count;
    if (id != last || (count ^ dir) < 0)
        count = 0;
    last = id;
    count += dir;
    if (count < PICK_TURN && count > -PICK_TURN)
        return 0;
    count = 0;
    return dir;
}

static int own_get(int32_t id, int32_t *value)
{
    void *s = core_current_sound_item();
    if (!s)
        return 0;
    *value = (int32_t)(id == ID_PICK ? choice(s) : core_store_get(x_field[id - ID_X], s, 0)) << 8;
    return 1;
}

static int own_delta(void *view, int32_t id, int32_t delta, int32_t func)
{
    void *s = core_current_sound_item();
    int32_t dir = delta < 0 ? -1 : 1, at, n, v;
    const struct dosc_knob *k;
    (void)view;
    (void)func;
    if (!s || !delta)
        return s != 0;
    if (id == ID_PICK) {                /* NOIS, then the table's order; from a missing one, NOIS */
        uint32_t now = choice(s);
        if (!(dir = slow(id, dir)))
            return 1;
        for (n = 0; dosc_oscs[n]; n++)
            ;
        for (at = n; at > 0 && dosc_oscs[at - 1]->engine->id != now; at--)
            ;
        v = !at && now ? 0 : at + dir;
        if (v >= 0 && v <= n)
            pick(s, v ? dosc_oscs[v - 1]->engine->id : 0);
        return 1;
    }
    if (!(k = knob(dosc_of_sound(s), id)))
        return 1;
    if (k->max - k->min < SHORT_LIST)
        n = slow(id, dir);
    else
        n = delta > 0 ? (delta + 255) >> 8 : -((255 - delta) >> 8);
    if (!n)
        return 1;
    v = whole(k, (int32_t)core_store_get(x_field[id - ID_X], s, 0) << 8) + n;
    v = v < k->min ? k->min : v > k->max ? k->max : v;
    core_store_set(x_field[id - ID_X], s, 0, (unsigned)DOSC_RAW(v, k->min, k->max));
    return 1;
}

static int copy_text(char *b, const char *t)
{
    int n;
    for (n = 0; n < 7 && t[n]; n++)
        b[n] = t[n];
    b[n] = 0;
    return CORE_TEXT_DONE;
}

/* t->value can be a held trig's lock */
static int own_text(struct core_text *t)
{
    const struct dosc_osc *o;
    const struct dosc_knob *k;
    int32_t v;
    int n = 0;
    if (t->id == ID_PICK) {
        v = t->value >> 8;
        o = osc_of((uint32_t)v);
        return copy_text(t->buf, !v ? "NOIS" : o ? o->pick.label : "---");
    }
    if (!(k = knob(dosc_of_sound(core_current_sound_item()), t->id)))
        return CORE_TEXT_PASS;
    v = whole(k, t->value);
    if (k->text)
        return copy_text(t->buf, k->text(v));
    if (v < 0) {
        t->buf[n++] = '-';
        v = -v;
    }
    if (v >= 100)
        t->buf[n++] = '0' + v / 100;
    if (v >= 10)
        t->buf[n++] = '0' + v / 10 % 10;
    t->buf[n++] = '0' + v % 10;
    t->buf[n] = 0;
    return CORE_TEXT_DONE;
}

static int main_text(struct core_text *t)
{
    const struct dosc_knob *k = knob(dosc_of_sound(core_current_sound_item()), t->id);
    return k && k->text ? copy_text(t->buf, k->text(t->value >> 8)) : CORE_TEXT_PASS;
}

const struct core_param dosc_main_params = {ID_SNH, ID_SNH + 2, 0, 0, main_text};
const struct core_param dosc_own_params = {ID_PICK, CORE_KNOB(DOSC_XS), own_get, own_delta, own_text};

/* ================================ the UI tick ============================== */

static uint8_t told[TRACKS];            /* each track's oscillator as dosc_watch knows it */

void dosc_tick(void *ctrl)
{
    static uint8_t top;
    unsigned char *kit = core_current_kit_item();
    const struct dosc_osc *o;
    const dosc_watch_fn *w;
    uint32_t t, id;
    int k;
    (void)ctrl;
    if (!dosc_oscs[0] || !kit)
        return;
    if (!top) {                         /* the highest id: knob D's dial and its locks end there */
        for (k = 0; dosc_oscs[k]; k++)
            if (dosc_oscs[k]->engine->id > top)
                top = dosc_oscs[k]->engine->id;
        dosc_pick_look.max = top << 8;
    }
    /* the audio side takes the range once, with the first block: after that */
    if (handle[0])
        dosc_lp[0].max = top;
    for (t = 0; t < TRACKS; t++) {
        id = choice(KIT_SOUND(kit, t));
        if (id == told[t])
            continue;
        if (!osc_of(id))
            id = 0;
        if (id != told[t])
            for (w = dosc_watch; *w; w++)
                (*w)((int32_t)t, told[t], id);
        told[t] = id;
    }
    o = dosc_of_sound(core_current_sound_item());
    for (k = 0; k < DOSC_XS; k++) {
        const struct core_knob_face *f = o && o->x[k].face.label ? &o->x[k].face : 0;
        dosc_lp[1 + k].short_name = f ? f->label : x_label[k];
        dosc_lp[1 + k].name = f ? f->name : x_name[k];
    }
}

void dosc_project(int how, unsigned dropped)
{
    (void)how;
    (void)dropped;
    kept.sound = 0;
}

void dosc_kit(int32_t kit, int32_t how)
{
    (void)kit;
    (void)how;
    kept.sound = 0;
}
