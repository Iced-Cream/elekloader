/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* a4-voices: engines at the Analog Four MKII's noise source (README.md;
 * analog-four-mk2/voices.h for the mods that add them).
 *
 * All of it runs in the audio interrupt, in this order within one block:
 *   a4v_end, a4v_start   the notes (core's voice events). Only the request is
 *                        current here; stock writes the voice's own note and
 *                        velocity after them
 *   a4v_params           the voices' words are final: the pickers say who owns
 *                        each voice, for the rest of the block
 *   a4v_fade             an owned voice's noise fade is held open, and shut
 *                        where the engine only reports
 *   a4v_mix              the engines render over the three noise sources
 *                        stock's mix crossfades by COL (its weights sum to 1,
 *                        so equal sources pass unchanged) */
#include <stdint.h>
#include <analog-four-mk2/ui.h>
#include <analog-four-mk2/voices.h>

#define TRACKS 4

/* ---- stock OS 1.56 ---- */
#define DTIM0 (*(volatile uint32_t *)0xFC07000Cu)
struct request {                        /* a track's note request */
    int32_t pending, count, granted, type, f10, flags;  /* +4 the notes asked for, +0x14 flags */
    int32_t note[4];                    /* +0x18 */
    uint16_t velocity[4];               /* 8.8 */
    int32_t f30[5];
    uint32_t trig;                      /* +0x44: bit 0 a note, bit 2 a trigless trig */
    int32_t layer;
};
_Static_assert(__builtin_offsetof(struct request, note) == 0x18 &&
               __builtin_offsetof(struct request, trig) == 0x44 && sizeof(struct request) == 0x4c, "request");
#define REQUEST(t) ((const volatile struct request *)(0x428799a0u + 0x4c * (t)))
#define REQ_ONE_VELOCITY 0x100000       /* a sequencer trig: every voice takes the first velocity */
#define TRIG_TRIGLESS 4
#define VOICE_NOTE(v) (*(const volatile int32_t *)(0x80003d1cu + 8 * (v)))     /* 16.16 */
#define VOICE_VELOCITY(v) (*(const volatile uint16_t *)(0x4287c4e8u + 2 * (v)))
#define OSC_NCO(v, o) (*(const volatile uint32_t *)(0x80006a2cu + 8 * (v) + 4 * (o)))
#define BLOCK (*(const volatile uint32_t *)0x41865518u)
#define AMP_LEVEL(v) (*(const volatile int32_t *)(0x80006f28u + 4 * (6 * (BLOCK & 7) + (v))))
#define VOICE_WORDS 0x80005af0u         /* ev_voice_params' words */
#define FADE_OPEN 0x3fffffff

extern const struct a4v_engine *const a4v_engines[];
extern const a4v_picker_fn a4v_pickers[];

volatile struct a4v_meters a4v_meter = { A4V_MARKER, { { 0, 0, 0 } } };
volatile uint8_t a4v_owner[A4V_VOICES];

static struct {
    const struct a4v_engine *e;         /* the owner the voice was last called for, or 0 */
    const struct a4v_engine *next;      /* this block's owner */
    uint32_t id;                        /* and its id */
    uint8_t track, next_track;
    uint8_t flags;                      /* A4V_START, TRIGLESS and ENDED since the last call */
    uint8_t gate;                       /* a note is held on the voice */
    uint8_t ending;                     /* its end came, not taken in yet */
    uint8_t from;                       /* and the track it came from */
} run[A4V_VOICES];

/* The notes held on a track, oldest first. A request's notes all go in at its
 * first voice, tagged with that voice, and each further voice takes its own: a
 * note stock gives no voice (a chord on a mono track, UNISON) stays as long
 * as the first one's. */
static struct held {
    uint8_t n;
    uint8_t lead;                       /* the first voice of the last request */
    uint8_t starts;                     /* voices the request has had */
    uint32_t block;                     /* the block it came in */
    struct { uint8_t note, velocity, voice, place; } e[A4V_NOTES];  /* place: 1.. in the last request, else 0 */
} held[TRACKS];

static void drop(struct held *h, unsigned i)
{
    for (h->n--; i < h->n; i++)
        h->e[i] = h->e[i + 1];
}

/* Core gives a voice its end before every start, a trigless trig's too, where
 * the note goes on. So an end waits for what follows it in the block. */
void a4v_end(unsigned v)
{
    if (v < A4V_VOICES)
        run[v].ending = run[v].gate;
}

static void end(unsigned v)
{
    struct held *h;
    unsigned i;
    if (!run[v].ending)
        return;
    run[v].ending = 0;
    run[v].gate = 0;
    run[v].flags |= A4V_ENDED;
    h = &held[run[v].from];
    for (i = h->n; i-- > 0;)
        if (h->e[i].voice == v)
            drop(h, i);
}

void a4v_start(unsigned v, unsigned t)
{
    const volatile struct request *r;
    struct held *h;
    unsigned i, n;
    if (v >= A4V_VOICES || t >= TRACKS)
        return;
    r = REQUEST(t);
    if (r->trig & TRIG_TRIGLESS) {              /* on every voice the track has, sounding or not */
        run[v].ending = 0;
        run[v].flags |= A4V_TRIGLESS;
        return;
    }
    end(v);
    h = &held[t];
    run[v].gate = 1;
    run[v].from = t;
    run[v].flags |= A4V_START;
    if (h->starts && h->block == BLOCK) {       /* the request's next voice: its note */
        h->starts++;
        for (i = 0; i < h->n; i++)
            if (h->e[i].place == h->starts)
                h->e[i].voice = v;
        return;
    }
    h->block = BLOCK;
    h->starts = 1;
    h->lead = v;
    for (i = 0; i < h->n; i++)
        h->e[i].place = 0;
    n = r->count < 1 ? 1 : r->count > A4V_NOTES ? A4V_NOTES : r->count;
    for (i = 0; i < n; i++) {
        if (h->n == A4V_NOTES)
            drop(h, 0);
        h->e[h->n].note = r->note[i];
        h->e[h->n].velocity = r->velocity[r->flags & REQ_ONE_VELOCITY ? 0 : i] >> 8;
        h->e[h->n].voice = v;
        h->e[h->n++].place = i + 1;
    }
}

static const struct a4v_engine *engine_of(uint32_t id)
{
    const struct a4v_engine *const *e;
    if (id && id < A4V_IDS)
        for (e = a4v_engines; *e; e++)
            if ((*e)->id == id)
                return (*e)->abi == A4V_ABI && (*e)->render ? *e : 0;
    return 0;
}

void a4v_params(uint16_t *words, const int32_t *voice_track)
{
    const a4v_picker_fn *p;
    unsigned v;
    for (v = 0; v < A4V_VOICES; v++) {
        uint32_t t = voice_track[v], id = 0;
        end(v);
        if (t < TRACKS)
            for (p = a4v_pickers; *p && !id; p++)
                id = (*p)(v, t, words);
        if (id != run[v].id || !run[v].next)
            run[v].next = engine_of(id);
        run[v].id = id;
        run[v].next_track = t;
        a4v_owner[v] = run[v].next ? id : 0;
    }
}

void a4v_fade(int32_t *env, const int32_t *voice_track)
{
    unsigned v;
    (void)voice_track;
    for (v = 0; v < A4V_VOICES; v++)
        if (run[v].next)                /* shut: stock's gain runs to 0 within the block */
            env[v] = run[v].next->flags & A4V_REPORT ? 0 : FADE_OPEN;
        else if (run[v].e)              /* given back in the middle of a note: stock fades on from open */
            env[v] = FADE_OPEN;
}

static void clear(int32_t *out)
{
    unsigned n;
    for (n = A4V_FRAMES; n; n--) {
        out[CORE_NOISE_VSTRIDE] = 0;            /* +0x230 bytes */
        out[2 * CORE_NOISE_VSTRIDE] = 0;
        *out++ = 0;
    }
}

/* nothing of the voice can be heard: the level its amp got in this block,
 * before core_dry_mute, which closes only the dry path */
static inline int silent(unsigned v)
{
    return !run[v].gate && AMP_LEVEL(v) == 0;
}

static uint8_t fresh;                   /* a4v_play's, this block's */

static void call(unsigned v, const struct a4v_engine *e, unsigned t, unsigned flags, int32_t *out)
{
    const struct held *h = &held[t];
    struct a4v_play p;
    uint32_t osc = OSC_NCO(v, 0), t0, dt;
    unsigned i;
    p.voice = v;
    p.track = t;
    p.flags = flags | (osc >> 31 ? A4V_RETRIG : 0);
    p.note = VOICE_NOTE(v) >> 16;
    p.velocity = VOICE_VELOCITY(v) >> 8;
    p.count = h->n;
    p.fresh = fresh;
    p.quiet = silent(v);
    for (i = 0; i < A4V_NOTES; i++) {
        p.notes[i] = i < h->n ? h->e[i].note : 0;
        p.velocities[i] = i < h->n ? h->e[i].velocity : 0;
    }
    p.step1 = (osc & 0x3fffff) << 9;            /* 24.576 MHz to 48 kHz */
    p.step2 = (OSC_NCO(v, 1) & 0x3fffff) << 9;
    p.words = (const uint16_t *)VOICE_WORDS + v;
    __asm__ volatile ("move.l #0x20,%%macsr\n\tmove.l #0,%%acc0\n\tmove.l #0,%%acc1\n\t"
                      "move.l #0,%%acc2\n\tmove.l #0,%%acc3" ::);
    t0 = DTIM0;
    e->render(&p, out);
    dt = DTIM0 - t0;
    a4v_meter.m[e->id].calls++;
    a4v_meter.m[e->id].ticks += dt;
    if (dt > a4v_meter.m[e->id].max)
        a4v_meter.m[e->id].max = dt;
}

/* the voice that speaks for its track: the last request's first voice, or,
 * once another track took that one, the track's lowest */
static int leads(unsigned v)
{
    unsigned t = run[v].next_track, i = held[t].lead;
    if (run[i].next_track == t)
        return i == v;
    for (i = 0; run[i].next_track != t; i++)
        ;
    return i == v;
}

static void voice(unsigned v, int32_t *out)
{
    const struct a4v_engine *e = run[v].next, *was = run[v].e;
    unsigned t = run[v].next_track, flags = run[v].flags;
    if (was && (was != e || run[v].track != t)) {
        call(v, was, run[v].track, (flags & A4V_ENDED) | A4V_LEFT, 0);
        flags &= ~A4V_ENDED;
        was = 0;
    }
    run[v].flags = e ? flags : 0;
    run[v].e = was;
    if (!e)
        return;
    if (!(e->flags & (A4V_REPORT | A4V_ALWAYS)) && silent(v)) {
        a4v_meter.m[0].calls++;
        run[v].flags &= ~A4V_TRIGLESS;          /* that trig was this block's: not the next start's */
        clear(out);
        return;
    }
    if (!was)
        flags |= A4V_TAKEN;
    if (run[v].gate)
        flags |= A4V_GATE;
    if (leads(v))
        flags |= A4V_LEAD;
    run[v].flags = 0;
    run[v].e = e;
    run[v].track = t;
    call(v, e, t, flags, e->flags & A4V_REPORT ? 0 : out);
    if (!(e->flags & A4V_REPORT)) {
        unsigned n;
        for (n = A4V_FRAMES; n; n--) {
            int32_t s = *out;
            out[CORE_NOISE_VSTRIDE] = s;
            out[2 * CORE_NOISE_VSTRIDE] = s;
            out++;
        }
    }
}

void a4v_mix(int32_t *bufs, const int32_t *voice_track)
{
    uint32_t macsr, acc0, acc1, acc2, acc3, ext01, ext23;
    unsigned v, any = 0;
    (void)voice_track;
    fresh = 0;
    for (v = 0; v < A4V_VOICES; v++) {
        const struct a4v_engine *e = run[v].next;
        any |= e || run[v].e;
        if (e && e->flags & A4V_REPORT &&
            (run[v].flags & (A4V_START | A4V_TRIGLESS) || run[v].e != e || run[v].track != run[v].next_track))
            fresh |= 1 << v;
    }
    if (!any) {
        for (v = 0; v < A4V_VOICES; v++)
            run[v].flags = 0;
        return;
    }
    /* stock's EMAC state, moved with MACSR 0 both ways (the unit's own context save) */
    __asm__ volatile ("move.l %%macsr,%0\n\tmove.l #0,%%macsr\n\tmove.l %%acc0,%1\n\tmove.l %%acc1,%2\n\t"
                      "move.l %%acc2,%3\n\tmove.l %%acc3,%4\n\tmove.l %%accext01,%5\n\tmove.l %%accext23,%6"
                      : "=d"(macsr), "=d"(acc0), "=d"(acc1), "=d"(acc2), "=d"(acc3), "=d"(ext01), "=d"(ext23));
    for (v = 0; v < A4V_VOICES; v++)
        voice(v, bufs + CORE_NOISE_VSTRIDE / 4 * v);
    __asm__ volatile ("move.l #0,%%macsr\n\tmove.l %1,%%acc0\n\tmove.l %2,%%acc1\n\tmove.l %3,%%acc2\n\t"
                      "move.l %4,%%acc3\n\tmove.l %5,%%accext01\n\tmove.l %6,%%accext23\n\tmove.l %0,%%macsr"
                      :: "d"(macsr), "d"(acc0), "d"(acc1), "d"(acc2), "d"(acc3), "d"(ext01), "d"(ext23));
}
