/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.11: the sequencer's events and getters (README, "The
 * sequencer (0.11)"). Every address is OS 1.74's.
 *
 * The sequencer clock (0x4009b0b4) is an exception handler, one call a tick
 * (96 a quarter note, also while stopped). On a tick where a track reaches
 * its next step's boundary, its loop over the 13 tracks calls trig_fire
 * (0x4009aa28) for the track's next step: trig_fire fills the trig record
 * (0x42ac1704; its first word is 0 for no trig, a failed condition or
 * probability, a trigless step) and the clock copies it to the trig queue,
 * which the audio interrupt plays when it is due. Core's two sites (seq.s):
 *
 *   - 0x4009b68a, after the copy: the track stepped, and trigs if the
 *     record's first word isn't 0;
 *   - 0x4009c00a, the clock's exit: ev_transport when the play state
 *     changed, ev_seq_step(steps, trigs) when any track stepped this tick,
 *     then ev_seq_tick. All three run in the clock's interrupt.
 *
 * trig_fire's entry isn't hooked: the UI task calls it too (0x4009c02a).
 *
 * The first step after PLAY: its trig record was made before PLAY, so the
 * clock doesn't call trig_fire for it and core's trig-locks site
 * (0x4009a954) doesn't see it on the first loop. At the tick the play state
 * becomes 1, core seeds it: each track with a trig waiting in the trig
 * queue (stock made it, its condition evaluated) takes step 1's mod locks
 * in the playing pattern (core_lock_value), and ev_seq_step(0x1fff |
 * CORE_SEQ_FIRST, trigs) comes first, trigs being those tracks.
 */

#include <stdint.h>

/* as analog-rytm-mk2/seq.h has them */
struct core_trig_step {
    int8_t pattern, step, speed, known;
};
struct core_euclid {
    uint8_t on, pl1, pl2, op;
    int8_t ro1, ro2, tro;
    uint8_t length, speed;
};

#define PLAY_STATE (*(volatile int *)0x405c8c90)       /* 1 playing, 0 stopped */
#define PATTERN_NOW (*(volatile signed char *)0x405c8d04)
/* the queue of patterns to come (a chain's): entries of 20 bytes, each
 * with its pattern's number as a 16-bit word at +0; the entry playing and
 * the next one's index (-1: none queued) */
#define QUEUE_PATTERN(i) (*(volatile unsigned short *)(0x412f3e91u + 20u * (unsigned)(i)))
#define QUEUE_NEXT (*(volatile int *)0x412f5a03)
#define QUEUE_ENTRIES 64
#define TEMPO (*(volatile unsigned *)0x40287ffc)        /* BPM x 120 */
#define TRACK_STEP ((volatile signed char *)0x405c8cea)  /* + track: the step starting now */
#define TRACK_SPEED ((volatile signed char *)0x405c8d25) /* + track: 0..6, as the clock plays it */
#define TRIG_RECORD (*(volatile unsigned *)0x42ac1704)
#define PATTERNS 0x407dd8e3u                    /* live pattern p's object; the clock indexes them so */
#define PATTERN_SIZE 0x14f00u
#define LOCKS 0x2e91u                           /* the object's lock store, after its 13 track records */
#define TRACK_LOCKS 5674u
#define STEP_LOCKS 88u
#define QUEUED ((volatile unsigned char *)0x800067a4) /* + track: the trig queue's slots in use */
#define TRACK_REC 0x395u                        /* a track's record in the pattern object */
#define TR_LENGTH 0x2c5u                        /* the track's length (per-track scale mode) */
#define TR_EUCLID 0x2cau                        /* 1: euclidean mode */
#define TR_EUCLID_MAP 0x2d1u                    /* + step: the euclidean map, -1 no trig */
#define PAT_LENGTH 0x14eb3u                     /* the pattern's length, a word */
#define PAT_SCALE 0x14eb9u                      /* scale mode: 1 per track */
#define TRIG_ON 0x0001u                         /* the step's trig word: a trig (note or lock) */
#define TRIG_SOUND 0x0380u                      /* its synth, sample and envelope triggers: a
                                                   trigless trig has none (0x3841 against a
                                                   note trig's 0x0381, seen in the emulator) */
#define TRACKS 13
#define ALL ((1u << TRACKS) - 1)
#define SEQ_FIRST 0x80000000u                  /* in steps: the first step after PLAY */

void core_rows_trig(int track, unsigned step);
void core_midi_irq_drain(void);

typedef void (*ev_seq_step_t)(uint32_t steps, uint32_t trigs);
typedef void (*ev_seq_tick_t)(void);
typedef void (*ev_transport_t)(int32_t state);
extern const ev_seq_step_t ev_seq_step[];
extern const ev_seq_tick_t ev_seq_tick[];
extern const ev_transport_t ev_transport[];
typedef void (*ev_play_t)(void);
extern const ev_play_t ev_play[];

static uint32_t steps, trigs;                   /* this tick's, from the fired site */
static int state;                               /* the play state the last tick saw */
static int seeded;                              /* the first step after PLAY was seeded */
static uint32_t seed_trigs;

#ifdef CORE_SEQ_MEASURE
/* a measuring build only (-DCORE_SEQ_MEASURE): DMA timer 0 ticks core's
 * parts took on the ticks with a step, the subscribers included */
#define DTCN0 (*(volatile unsigned *)0xfc07000c)
struct { char magic[4]; uint32_t n, sum, max, fired, idle_n, idle_sum; } core_seq_cost = {{'S', 'Q', 'C', 'T'}};
#define T0() unsigned t0 = DTCN0
#define FIRED_DONE() (core_seq_cost.fired += DTCN0 - t0)
#else
#define T0() do {} while (0)
#define FIRED_DONE() do {} while (0)
#endif

/* the first step after PLAY: its mod locks and its trigs. The clock's
 * PLAY tick also makes step 2's trigs, and the trig-locks site sets their
 * locks at once, so the seed runs before the first of them: at the first
 * of the trig-locks site (rows.c), the fired site and the exit on that
 * tick, while the trig queue holds only step 1's trigs. */
void core_seq_edge(void)
{
    int p, t;
    unsigned obj;
    uint32_t m = 0;
    if (seeded || state == 1 || PLAY_STATE != 1)
        return;
    seeded = 1;
    p = PATTERN_NOW;
    if ((unsigned)p < 128) {
        obj = PATTERNS + PATTERN_SIZE * (unsigned)p;
        for (t = 0; t < TRACKS; t++)
            if (QUEUED[t]) {
                m |= 1u << t;
                core_rows_trig(t, obj + LOCKS + TRACK_LOCKS * t);
            }
    }
    seed_trigs = m;
}

/* (0.34) the trig queue's steps (core_trig_step): the step each
 * queued trig plays, by track and queue slot, noted when the clock queues
 * it, and the one the audio interrupt took last */
#define SLOTS 4
#define PATTERN_FLAGGED (*(volatile signed char *)0x405c8d06) /* the clock's pattern for a flagged track */
#define CLOCK_STEP (-0xa7)                      /* from the clock's %a3: the step it makes */
#define CLOCK_FLAG (-0xd)                       /* from the clock's %a3: > 0 the flagged pattern */
#define PLAY_STEP ((volatile unsigned char *)0x42ac13a0)    /* + track: PLAY's first step, as made */
#define PLAY_PATTERN ((volatile signed char *)0x42ac13c7)   /* + track: its pattern */
#define TR_SPEED 0x2c7u                         /* the track's speed (per-track scale mode) */
#define TR_REMAP_N 0x354u                       /* > 0: steps go through the remap below */
#define TR_REMAP 0x355u
#define PAT_SPEED 0x14ebau
/* a packed word each, read and written whole (the audio interrupt and the
 * clock's): bit 31 known, 23..16 pattern, 15..8 step, 7..0 speed */
#define KNOWN 0x80000000u
#define PLAYED 0x40000000u                      /* a mod's note (core_track_play) with no step */
#define PACK(p, s, v) (KNOWN | (uint32_t)(p) << 16 | (uint32_t)(s) << 8 | (uint32_t)(v))
static volatile uint32_t queued[TRACKS][SLOTS], taken[TRACKS];
static int8_t made[TRACKS];                     /* the slot of this ev_seq_step's trig, -1 none */

/* the step trig_fire (0x4009aa28) plays for step, as it reads it: through
 * the track's remap, then, in per-track scale mode, wrapped at the track's
 * length */
static int landing(unsigned obj, int track, int step)
{
    volatile unsigned char *o = (volatile unsigned char *)obj;
    volatile unsigned char *r = o + TRACK_REC * (unsigned)track;
    int n = (signed char)r[TR_REMAP_N], len;
    if (n > 0) {
        step = (signed char)r[TR_REMAP + (unsigned)(step % n)];
        len = (signed char)r[TR_LENGTH];
        if (o[PAT_SCALE] == 1 && len > 1)
            step %= len;
    }
    return step;
}

static int speed_in(unsigned obj, int track)
{
    volatile unsigned char *o = (volatile unsigned char *)obj;
    return o[PAT_SCALE] == 1 ? o[TRACK_REC * (unsigned)track + TR_SPEED] : o[PAT_SPEED];
}


/* 0x4009b68a (seq.s): the clock made track's next step's trig record and
 * queued it in slot */
void core_seq_fired(int track, int slot, const volatile unsigned char *clock)
{
    T0();
    if ((unsigned)track >= TRACKS)
        return;
    core_seq_edge();
    steps |= 1u << track;
    made[track] = -1;
    if (TRIG_RECORD) {
        trigs |= 1u << track;
        if ((unsigned)slot < SLOTS) {
            made[track] = (int8_t)slot;
            int p = clock[CLOCK_FLAG] > 0 ? PATTERN_FLAGGED : PATTERN_NOW;
            unsigned obj = PATTERNS + PATTERN_SIZE * (unsigned)p;
            queued[track][slot] = (unsigned)p < 128 ?
                PACK(p, landing(obj, track, clock[CLOCK_STEP]) & 63, speed_in(obj, track) & 7) : 0;
        }
    }
    FIRED_DONE();
}

/* PLAY's first step of track, which stock made before PLAY, packed */
static uint32_t play_step(int track)
{
    int p = PLAY_PATTERN[track];
    unsigned obj = PATTERNS + PATTERN_SIZE * (unsigned)p;
    return (unsigned)p < 128 ? PACK(p, landing(obj, track, PLAY_STEP[track]) & 63, speed_in(obj, track) & 7) : 0;
}

/* 0x40120028 (seq.s, the audio interrupt): track's trig in queue slot is
 * taken to play. A slot the clock didn't fill is PLAY's first step, which
 * stock made before PLAY (0x4009a27e keeps its step and pattern), or, past
 * slot 0, a pad's or a trig key's play, which has no step */
void core_seq_take(int track, int slot)
{
    uint32_t q;
    if ((unsigned)track >= TRACKS || (unsigned)slot >= SLOTS)
        return;
    q = queued[track][slot];
    queued[track][slot] = 0;
    if (!q && slot == 0)
        q = play_step(track);
    taken[track] = q;
}

int core_trig_step(int track, struct core_trig_step *out)
{
    uint32_t t;
    if ((unsigned)track >= TRACKS || !out)
        return 0;
    t = taken[track];
    if (!(t & KNOWN))
        t = 0;
    out->pattern = (int8_t)(t >> 16 & 0x7f);
    out->step = (int8_t)(t >> 8 & 63);
    out->speed = (int8_t)(t & 7);
    out->known = t ? 1 : 0;
    return out->known;
}

/* ---- (0.43) the trig queue for mods, in the clock's events ----
 *
 * Track t's queue is four 56-byte records at 0x42ac5fb0 + 224 t, a busy bit
 * each in 0x800067a4[t] and, for slots 0..2, the time each is due at
 * 0x8000fd50 + 12 t. Slot 3 is the Overbridge host's. The clock makes a
 * step's record one step ahead in the lowest free slot of 0..2, found with
 * no check, so one must always stay free. The audio interrupt, which can
 * break into the clock anywhere, skips a record while its type is 0; it
 * takes one by clearing the type, then the busy bit.
 *
 * Time: 0x405c8b20 is the end of the 1/24 of a quarter now running, 900,000
 * units long, and 0x405c8b28 what is left of it after this call of the
 * clock: with the internal clock the calls come four to it, with an external
 * one (0x4009e4b8 answers 1) once, and what is left is then 0. */
struct core_trig_rec {                          /* as analog-rytm-mk2/seq.h has them */
    uint32_t type;
    uint16_t vel, lock_vel;
    int32_t note, slide;
    uint32_t slope, flags;
    int32_t sound;
    int8_t kit, pad[3];
    uint32_t length;
    int32_t retrig[3];
    uint32_t x30;
    const void *locks;
};
struct core_trig_queued {
    volatile struct core_trig_rec *rec;
    uint32_t due;
    int8_t pattern, step, speed, slot;
};
struct core_play {
    int16_t note;
    uint8_t vel, pad;
    uint32_t length, due, flags;
    int32_t sound;
    const void *locks;
};
#define RECORD(t, s) ((volatile struct core_trig_rec *)(0x42ac5fb0u + 0xe0u * (unsigned)(t) + 0x38u * (unsigned)(s)))
#define DUE(t, s) (*(volatile uint32_t *)(0x8000fd50u + 4u * (3u * (unsigned)(t) + (unsigned)(s))))
#define TICK_END (*(volatile uint32_t *)0x405c8b20)
#define TICK_LEFT (*(volatile uint32_t *)0x405c8b28)
#define NO_LOCKS ((const void *)0x405c8b30)     /* stock's empty lock list */
#define KIT_PLAYED (*(volatile int8_t *)0x800067bb)
#define PLAY_FLAGS 0x30001u                     /* a note, as stock's host notes */
#define PLAY_SECTIONS 0x380u                    /* SYN, SMP and ENV: the caller's, or all */
#define PLAY_KEEP 0xff040388u                   /* the caller's: those, accent, CORE_TRIG_MIDI, the mods' own bits */

uint32_t core_seq_time(void)
{
    return TICK_END - TICK_LEFT;
}

int core_trig_queued(int track, struct core_trig_queued *out)
{
    int s = (unsigned)track < TRACKS ? made[track] : -1;
    uint32_t q;
    if (s < 0 || !out)
        return 0;
    out->rec = RECORD(track, s);
    if (!out->rec->type)
        return 0;                               /* taken already */
    q = queued[track][s];
    if (!q)
        q = play_step(track);
    out->due = DUE(track, s);
    out->pattern = (int8_t)(q >> 16 & 0x7f);
    out->step = (int8_t)(q >> 8 & 63);
    out->speed = (int8_t)(q & 7);
    out->slot = (int8_t)s;
    return q ? 1 : 0;
}

/* ---- (0.45) PLAY's first step, before it is queued ----
 *
 * Stock makes the first step's trigs while stopped (0x4009c02a, records at
 * 0x42ac13f8 as the queue's). PLAY copies them into slot 0 with interrupts
 * masked, due one audio block on: most often before the clock's first call
 * has ended, so too soon for ev_seq_step to change them. ev_play comes
 * before the copy (seq.s). A mod changes core's copies of the records, and
 * core_play_put writes those into the queue in the same masked stretch, so
 * stock's own stay as it made them for the next PLAY. */
#define PLAY_RECORD(t) ((const volatile uint32_t *)(0x42ac13f8u + 0x38u * (unsigned)(t)))
#define COUNT_IN (*(volatile uint16_t *)0x405c8d86)     /* pulses of a count-in: PLAY queued nothing yet */
static struct core_trig_rec play_rec[TRACKS];
static uint32_t play_due[TRACKS];
static volatile uint16_t play_held, play_put;           /* bit t: play_rec is made; it is in the queue */
static uint8_t play_open;                               /* in ev_play */

void core_play_events(void)
{
    const ev_play_t *f;
    play_put = play_held = 0;
    play_open = 1;
    for (f = ev_play; *f; f++)
        (*f)();
    play_open = 0;
}

/* interrupts masked */
void core_play_put(void)
{
    unsigned t, m = COUNT_IN ? 0 : play_held;
    for (t = 0; t < TRACKS; t++)
        if (m >> t & 1u) {
            volatile struct core_trig_rec *r = RECORD(t, 0);
            r->note = play_rec[t].note;
            r->flags = play_rec[t].flags;
            r->length = play_rec[t].length;
            play_due[t] = DUE(t, 0);
        }
    play_put = (uint16_t)m;
}

int core_play_trig(int track, struct core_trig_queued *out)
{
    uint32_t q;
    int i;
    if ((unsigned)track >= TRACKS || !out)
        return 0;
    if (play_open) {
        if (!PLAY_RECORD(track)[0])
            return 0;
        if (!(play_held >> track & 1u))
            for (i = 0; i < 14; i++)
                ((uint32_t *)&play_rec[track])[i] = PLAY_RECORD(track)[i];
        play_held |= (uint16_t)(1u << track);
    } else if (!(play_put >> track & 1u))
        return 0;
    q = play_step(track);
    out->rec = &play_rec[track];
    out->due = play_open ? 0 : play_due[track];
    out->pattern = (int8_t)(q >> 16 & 0x7f);
    out->step = (int8_t)(q >> 8 & 63);
    out->speed = (int8_t)(q & 7);
    out->slot = 0;
    return q ? 1 : 0;
}

int core_track_play(int track, const struct core_play *p)
{
    volatile struct core_trig_rec *r;
    int s, n = 0, slot = -1;
    uint32_t q;
    if ((unsigned)track >= TRACKS - 1 || !p || PLAY_STATE != 1)
        return 0;
    for (s = 0; s < 3; s++)
        if (!(QUEUED[track] >> s & 1) && !RECORD(track, s)->type) {
            slot = s;
            n++;
        }
    if (n < 2)
        return 0;                               /* the clock's next step needs one */
    r = RECORD(track, slot);
    DUE(track, slot) = p->due;
    r->vel = r->lock_vel = (uint16_t)(p->vel << 8);
    r->note = p->note;
    r->slide = 1;
    r->slope = 0x80000000u;
    r->flags = PLAY_FLAGS | (p->flags & PLAY_KEEP) | (p->flags & PLAY_SECTIONS ? 0 : PLAY_SECTIONS);
    r->sound = p->sound;
    r->kit = KIT_PLAYED;
    r->length = p->length;
    r->retrig[0] = r->retrig[1] = r->retrig[2] = 0;
    r->x30 = 0;
    r->locks = p->locks ? p->locks : NO_LOCKS;
    q = taken[track];
    queued[track][slot] = q ? q : PLAYED;       /* the step sounding, whose locks it plays with */
    /* the busy bit in one instruction, then the type: the audio interrupt
     * clears its own bits of the byte, and must find this one set when it
     * sees the type */
    __asm__ volatile("bset.b %0,(%1)" : : "d"(slot), "a"(&QUEUED[track]) : "cc", "memory");
    r->type = 1;
    return 1;
}

/* 0x4009c00a (seq.s): the clock's exit */
void core_seq_exit(void)
{
    const ev_seq_step_t *s;
    const ev_seq_tick_t *k;
    const ev_transport_t *x;
    int now, first;
    uint32_t st, tr;
    T0();
    core_seq_edge();
    now = PLAY_STATE;
    st = steps;
    tr = trigs;
    steps = trigs = 0;
    first = seeded && state != 1;
    if (now != 1)
        seeded = 0;
    if (now != state) {
        if (now != 1) {                         /* stopped: stock empties the trig queue */
            int t, k;
            for (t = 0; t < TRACKS; t++)
                for (k = 0; k < SLOTS; k++)
                    queued[t][k] = 0;
        }
        state = now;
        for (x = ev_transport; *x; x++)
            (*x)(now);
    }
    if (first) {
        int8_t step2[TRACKS];                   /* the same tick made step 2's trigs */
        int t;
        for (t = 0; t < TRACKS; t++) {
            step2[t] = made[t];
            /* (0.45) not where the first step was taken already and step 2 has its slot */
            made[t] = (seed_trigs >> t & 1) && !((st >> t & 1) && step2[t] == 0) ? 0 : -1;
        }
        for (s = ev_seq_step; *s; s++)
            (*s)(ALL | SEQ_FIRST, seed_trigs);
        for (t = 0; t < TRACKS; t++)
            made[t] = step2[t];
    }
    if (st)
        for (s = ev_seq_step; *s; s++)
            (*s)(st, tr);
    core_midi_irq_drain();                     /* what waited in core's MIDI ring */
    for (k = ev_seq_tick; *k; k++)
        (*k)();
#ifdef CORE_SEQ_MEASURE
    {
        unsigned d = DTCN0 - t0;
        if (st) {
            d += core_seq_cost.fired;
            core_seq_cost.n++;
            core_seq_cost.sum += d;
            if (d > core_seq_cost.max)
                core_seq_cost.max = d;
        } else {
            core_seq_cost.idle_n++;
            core_seq_cost.idle_sum += d;
        }
        core_seq_cost.fired = 0;
    }
#endif
}

/* ---- getters, from any task or interrupt ---- */

int core_transport(void)
{
    return PLAY_STATE;
}

int core_pattern_now(void)
{
    int p = PATTERN_NOW;
    return (unsigned)p < 128 ? p : -1;
}

int core_pattern_next(void)
{
    int i = QUEUE_NEXT, p;
    if (i < 0)
        return core_pattern_now();
    if (i >= QUEUE_ENTRIES)
        return -1;
    p = QUEUE_PATTERN(i);
    return (unsigned)p < 128 ? p : -1;
}

unsigned core_tempo(void)
{
    return TEMPO;
}

int core_track_speed(int track)
{
    return (unsigned)track < TRACKS ? TRACK_SPEED[track] : -1;
}

int core_track_step(int track)
{
    return (unsigned)track < TRACKS ? TRACK_STEP[track] : -1;
}

/* the length track's step wraps at in pattern p's live object, as
 * trig_fire reads it: the track's in per-track scale mode, else the
 * pattern's. The objects sit at odd addresses: bytes only. */
static int length_in(unsigned obj, int track)
{
    volatile unsigned char *o = (volatile unsigned char *)obj;
    if (o[PAT_SCALE] == 1)
        return o[TRACK_REC * (unsigned)track + TR_LENGTH];
    return o[PAT_LENGTH] << 8 | o[PAT_LENGTH + 1];
}

int core_track_length(int track)
{
    int p = PATTERN_NOW;
    if ((unsigned)track >= TRACKS || (unsigned)p >= 128)
        return -1;
    return length_in(PATTERNS + PATTERN_SIZE * (unsigned)p, track);
}

/* step's trig in live pattern p: CORE_STEP_NOTE for a trig that triggers
 * the sound (synth, sample or envelope), CORE_STEP_LOCK for a trigless
 * lock trig (a trig with none of them), 0 none; in euclidean mode a note
 * trig where the map holds one (the map has no lock trigs) */
int core_step_trig(int pattern, int track, int step)
{
    volatile unsigned char *r;
    unsigned w;
    if ((unsigned)pattern >= 128 || (unsigned)track >= TRACKS || (unsigned)step >= 64)
        return -1;
    r = (volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)pattern +
                                   TRACK_REC * (unsigned)track);
    if (r[TR_EUCLID] == 1)
        return (signed char)r[TR_EUCLID_MAP + (unsigned)step] >= 0 ? 1 : 0;
    w = (unsigned)r[2 * step] << 8 | r[2 * step + 1];
    if (!(w & TRIG_ON))
        return 0;
    return w & TRIG_SOUND ? 1 : 2;
}

/* (0.34) step's delay in pattern p's track, as trig_fire
 * (0x4009aa28) works it out for the trig it makes there: the micro timing
 * (the data step's, the hit's in euclidean mode, scaled down by the larger
 * of the pattern's and the track's quantize bytes) and, when the step's
 * trig word has 0x0010, the pattern's swing. Its units: 600 a clock tick,
 * the track's ticks a step from the table at 0x401db6f8 (a byte at + 4 x
 * speed + 3). Returned in 1/65536 of a step. */
#define TICKS ((volatile signed char *)0x401db6fbu)  /* + 4 x speed: clock ticks a step */
#define TR_MICRO 0x140u
#define TR_QUANT 0x2c6u
#define PAT_SWING 0x14eb8u
#define PAT_QUANT 0x14ebbu
#define TRIG_SWING 0x0010u

int core_step_delay(int pattern, int track, int step)
{
    volatile unsigned char *o, *r;
    int f, k, q, micro, d;
    unsigned w, i11;
    if ((unsigned)pattern >= 128 || (unsigned)track >= TRACKS || (unsigned)step >= 64)
        return 0;
    o = (volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)pattern);
    r = o + TRACK_REC * (unsigned)track;
    f = TICKS[4 * (speed_in((unsigned)o, track) & 7)];
    if (f <= 0)
        return 0;
    k = step;
    if (r[TR_EUCLID] == 1 && (k = (signed char)r[TR_EUCLID_MAP + (unsigned)step]) < 0)
        return 0;
    w = (unsigned)r[2 * step] << 8 | r[2 * step + 1];
    q = (signed char)o[PAT_QUANT];
    if ((signed char)r[TR_QUANT] > q)
        q = (signed char)r[TR_QUANT];
    i11 = (unsigned)(short)((unsigned)((0x7f - q) * 0x10205) >> 16) * 0x200u;
    micro = (signed char)r[TR_MICRO + (unsigned)k];
    d = (short)((i11 * (unsigned)(f * 25) * (unsigned)micro) >> 16);
    if (w & TRIG_SWING)
        d += (signed char)o[PAT_SWING] * f * 12;
    return d * 4096 / f * 16 / 600;
}

/* (0.34) a key for core_step_delay's answer: the bytes it reads for
 * the step (the speed's 3 bits, the micro timing byte, the larger quantize
 * byte, and the swing byte where the trig word swings), packed so that two
 * equal keys give equal delays. No divide: a mod that kept a delay checks it
 * still holds by comparing keys. 0xffffffff where core_step_delay is 0 for
 * a euclidean step with no hit or out of range. */
unsigned core_step_delay_key(int pattern, int track, int step)
{
    volatile unsigned char *o, *r;
    int k, q;
    unsigned w, key;
    if ((unsigned)pattern >= 128 || (unsigned)track >= TRACKS || (unsigned)step >= 64)
        return 0xffffffffu;
    o = (volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)pattern);
    r = o + TRACK_REC * (unsigned)track;
    k = step;
    if (r[TR_EUCLID] == 1 && (k = (signed char)r[TR_EUCLID_MAP + (unsigned)step]) < 0)
        return 0xffffffffu;
    w = (unsigned)r[2 * step] << 8 | r[2 * step + 1];
    q = (signed char)o[PAT_QUANT];
    if ((signed char)r[TR_QUANT] > q)
        q = (signed char)r[TR_QUANT];
    key = (unsigned)(speed_in((unsigned)o, track) & 7) << 24 | (unsigned)(q & 0xff) << 16 |
          (unsigned)r[TR_MICRO + (unsigned)k] << 8;
    if (w & TRIG_SWING)
        key |= 1u << 27 | o[PAT_SWING];
    return key;
}

/* (0.34) the euclidean sequencer's settings of pattern p's track
 * (euclid-trace: the track record's +0x2ca..+0x2d0), and the length its
 * generators run over (the track's length in per-track scale mode, else the
 * pattern's, as 0x400c0524). 1 when euclidean mode is on, 0 off or out of
 * range (*e is filled either way when in range) */
#define TR_EU_PL1 0x2cbu
#define TR_EU_PL2 0x2ccu
#define TR_EU_RO1 0x2cdu
#define TR_EU_RO2 0x2ceu
#define TR_EU_TRO 0x2cfu
#define TR_EU_OP 0x2d0u

int core_euclid_on(int pattern, int track)
{
    if ((unsigned)pattern >= 128 || (unsigned)track >= TRACKS)
        return 0;
    return ((volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)pattern))
               [TRACK_REC * (unsigned)track + TR_EUCLID] == 1;
}

int core_euclid(int pattern, int track, struct core_euclid *e)
{
    volatile unsigned char *r;
    unsigned obj;
    if ((unsigned)pattern >= 128 || (unsigned)track >= TRACKS || !e)
        return 0;
    obj = PATTERNS + PATTERN_SIZE * (unsigned)pattern;
    r = (volatile unsigned char *)obj + TRACK_REC * (unsigned)track;
    e->on = r[TR_EUCLID] == 1;
    e->pl1 = r[TR_EU_PL1];
    e->pl2 = r[TR_EU_PL2];
    e->ro1 = (int8_t)(r[TR_EU_RO1] - 63);
    e->ro2 = (int8_t)(r[TR_EU_RO2] - 63);
    e->tro = (int8_t)(r[TR_EU_TRO] - 63);
    e->op = r[TR_EU_OP];
    e->length = (uint8_t)length_in(obj, track);
    e->speed = (uint8_t)(speed_in(obj, track) & 7);
    return e->on;
}
