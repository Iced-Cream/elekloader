/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: the track's own voice (poly-seq design.md, section 7).
 *
 * Glide: a trig's new note is in the track's pitch word when
 * ev_voice_start runs. A gliding trig puts the pitch it comes from back,
 * and ev_pitch_block moves the word a step at a time until it is the
 * note's. core calls that only while a track glides. Each new pitch makes
 * the track's machine work its oscillators out again, which costs more than
 * the step itself, so a track steps every block (about 0.67 ms) only while
 * the pitch moves fast; else every 2nd or 4th, as long as a step stays
 * within STEP_MAX (25 cents). Tracks that skip blocks take turns. A block's order
 * is stock taking its trigs (the note into the word), ev_pitch_block, then
 * ev_voice_start. The word has bit 0 set while a glide writes it, so a clear
 * one is a new note of stock's, from the sequencer, a pad or MIDI in.
 *
 * A legato note further than JUMP_MIN away glides too, over JUMP blocks at
 * the least (8 ms), whatever GLIDE says: the tone runs on, and a jump that
 * wide in one block can be heard as a click.
 *
 * Legato: the trig's SYN, SMP, ENV and amp flags are cleared as its voice
 * is given out, if the same track holds the voice and its amp envelope is
 * up; stock plays such a trig with the voice running on. The note before
 * would end by its LEN (HLD AUTO) first: from the step's queueing, one step
 * ahead, its length counter is kept a few ticks up until the trig is taken. */
#include "midi.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/voice.h"
#include "analog-rytm-mk2/machines.h"

STORE_FIELD(midi_glide);

#define SECTIONS (CORE_TRIG_SYN | CORE_TRIG_SMP | CORE_TRIG_ENV | CORE_TRIG_AMP)
#define LEN_LEFT ((volatile int32_t *)0x8000fc24)       /* track t's length counter; 0 INF or over */
#define TICK_LEN 112500                                 /* a tick in it */
#define OURS 1                                  /* in a gliding track's pitch word; stock's notes are whole semitones */
#define RETRIG_FLAGS(t) (*(volatile uint32_t *)(0x42ac6b5cu + 0x38u * (unsigned)(t)))
struct amp_env { volatile int32_t state, count; };
#ifndef AMP                                             /* the host test has its own */
#define AMP(v) ((struct amp_env *)(0x41329b54u + 0x20u * (unsigned)(v)))
#define AMP_DEC(t) (*(const volatile uint8_t *)(0x8000f7eeu + 0x54u * (unsigned)(t)))   /* 127 INF */
#endif

static volatile uint16_t gset[TRACKS];                  /* the playing sound's midi_glide */
#define BIT(t) (0x8000u >> (t))
static struct {                                         /* a cache line, which every voice start reads */
    uint8_t holder[8];                                  /* voice v's last track + 1 */
    uint16_t known;                                     /* BIT(t): glide[t].to holds a note */
} voices __attribute__((aligned(16)));
struct glides {                                         /* glide.s reads it at these offsets */
    uint16_t due[4];                                    /* 0: BIT(t): track t steps in blocks 0..3 of four */
    uint16_t all, gliss;                                /* 8: the gliding tracks; 10: those by semitones */
    uint32_t block;                                     /* 12: counts by 2 */
    struct {
        int32_t at, step, to, left;                     /* 16: left: steps to go, 0 none (and no BIT(t) in all);
                                                         * to: the track's last note, gliding or not */
    } t[TRACKS];                                        /* a cache line each, and one for all of the above */
} midi_glides __attribute__((aligned(16), visibility("hidden")));
#define turn midi_glides
#define glide midi_glides.t
#define STEP_MAX 16384                                  /* 25 cents: the most a step of 2 or 4 blocks moves */
#define JUMP_MIN (5 << 16)
#define JUMP 12
static volatile uint8_t hold[TRACKS];                   /* a legato step waits for its trig */
static uint32_t hold_due[TRACKS];
static uint8_t holds;                                   /* a hold may be set (clock interrupt only) */

unsigned glide_get(void *snd)
{
    return core_store_get(STORE(midi_glide), snd, 0);
}

void glide_put(void *snd, unsigned v)
{
    core_store_set(STORE(midi_glide), snd, 0, v);
}

/* UI task */
void glide_refresh(int t)
{
    void *s = core_track_sound(t);
    gset[t] = s ? (uint16_t)glide_get(s) : 0;
}

void midi_kit(int32_t kit, int32_t how)
{
    int t;
    (void)kit;
    (void)how;
    for (t = 0; t < TRACKS; t++)
        glide_refresh(t);
}

/* (audio interrupt) track t's glide is over */
static void glide_end(unsigned t)
{
    unsigned keep = ~BIT(t);
    turn.gliss &= (uint16_t)keep;
    glide[t].left = 0;
    turn.all &= (uint16_t)keep;
    turn.due[0] &= (uint16_t)keep;
    turn.due[1] &= (uint16_t)keep;
    turn.due[2] &= (uint16_t)keep;
    turn.due[3] &= (uint16_t)keep;
}

/* one step of track t. glide.s does the plain ones itself and comes here for
 * a new note, a GLISS and the last step, whose left it has counted down to 0 */
__attribute__((visibility("hidden")))
void midi_glide_step(unsigned t)
{
    if (!(CORE_PITCH[t] & OURS)) {                      /* a trig was taken: the word is its note, for midi_voice_start */
        if (TRIG_STATE[t] != 1) {                       /* which never came: it got no voice */
            glide[t].to = CORE_PITCH[t];
            glide_end(t);
        }
    } else if (glide[t].left && --glide[t].left) {
        int32_t p = glide[t].at += glide[t].step;
        CORE_PITCH[t] = (turn.gliss & BIT(t) ? (p + 0x8000) & ~0xffff : p) | OURS;
    } else {
        CORE_PITCH[t] = glide[t].at = glide[t].to;
        glide_end(t);
    }
}

/* (audio interrupt) track t, on voice v, starts to glide to glide[t].to over n blocks */
static __attribute__((noinline)) void glide_start(unsigned v, unsigned t, int32_t from, uint32_t n, unsigned gliss)
{
    int32_t to = glide[t].to;
    uint32_t way = (uint32_t)(to < from ? from - to : to - from);
    unsigned every = way * 4 <= STEP_MAX * n ? 4 : way * 2 <= STEP_MAX * n ? 2 : 1, b;
    if (turn.all & BIT(t))
        glide_end(t);
    n = (n + every - 1) / every;
    glide[t].at = from;
    glide[t].step = (to - from) / (int32_t)n;
    glide[t].left = (int32_t)n;
    if (gliss)
        turn.gliss |= (uint16_t)BIT(t);
    for (b = v & (every - 1); b < 4; b += every)
        turn.due[b] |= (uint16_t)BIT(t);
    turn.all |= (uint16_t)BIT(t);
    CORE_PITCH[t] = (gliss ? (from + 0x8000) & ~0xffff : from) | OURS;
    midi_stats.glides++;
    core_pitch_open();
}

/* (audio interrupt) track t's partner took its voice in mid glide */
static __attribute__((noinline)) void glide_cut(unsigned t)
{
    glide_end(t);
    if (CORE_PITCH[t] & OURS)
        CORE_PITCH[t] = glide[t].to;
}

/* ev_voice_start (audio interrupt): track t's trig takes voice v.
 *
 * All the tracks that trig in a block come here in that block, the longest
 * there is, and none of this is in the caches then: every 16 bytes of code
 * run or data read cost about 43 cycles the first time, more than the work.
 * So it is laid out for a legato arp's wide jump, the case that comes on
 * many tracks at once, and the rest is out of line. */
void midi_voice_start(unsigned v, unsigned t)
{
    uint32_t fl = core_trig_flags[t], g;
    unsigned bit = BIT(t), on;
    int before = (int)voices.holder[v] - 1, legato = 0;
    int32_t to, from;
    uint32_t n = 0, way;
    voices.holder[v] = (uint8_t)(t + 1);
    if (before != (int)t && before >= 0 && (turn.all & BIT(before)))
        glide_cut((unsigned)before);
    if (!(fl & MARK_ARP) && (arp_on | arp_first) >> t & 1u)
        arp_voice((int)t);                              /* a step's trig: its p-locks are the arp's too */
    if (fl & MARK_LEGATO) {
        int32_t s = AMP(v)->state;
        if (before == (int)t && ((uint32_t)s <= 2 || (s == 3 && AMP_DEC(t) == 127))) {
            legato = 1;
            core_trig_flags[t] = fl & ~SECTIONS;
            if (s == 2)
                AMP(v)->count = 0;                      /* HLD above 0 counts from here */
            midi_stats.legatos++;
        } else
            midi_stats.not_up++;
        if (__builtin_expect(fl & CORE_TRIG_RETRIG, 0)) /* its repeats start as repeats do */
            RETRIG_FLAGS(t) &= ~MARK_LEGATO;
    }
    to = CORE_PITCH[t];
    on = turn.all & bit;
    from = glide[t].to;
    if (__builtin_expect(on != 0, 0)) {
        if (to & OURS)
            return;                                     /* no note of its own: the pitch goes on */
        from = glide[t].at;
    } else if (!(fl & CORE_TRIG_NOTE) && to == from)
        return;                                         /* the same. A pad's or a MIDI note has no CORE_TRIG_NOTE */
    glide[t].to = to;
    if (__builtin_expect(!(voices.known & bit), 0)) {
        voices.known |= (uint16_t)bit;
    } else if (from != to) {
        g = gset[t];
        if (__builtin_expect(G_TIME(g) != 0, 0) && (!G_MODE(g) || legato || (fl & MARK_GLIDE)))
            n = G_TIME(g) * G_TIME(g) * 3 / 16 + 1;     /* blocks: 127 about 2 s */
        way = (uint32_t)(to < from ? from - to : to - from);
        if (legato && n < JUMP && way > JUMP_MIN) {
            midi_stats.jumps++;
            if (!n && !on) {                            /* glide_start, for JUMP blocks: a step in each */
                glide[t].at = from;
                glide[t].step = (to - from) / JUMP;
                glide[t].left = JUMP;
                turn.due[0] |= (uint16_t)bit;
                turn.due[1] |= (uint16_t)bit;
                turn.due[2] |= (uint16_t)bit;
                turn.due[3] |= (uint16_t)bit;
                turn.all |= (uint16_t)bit;
                CORE_PITCH[t] = from | OURS;
                midi_stats.glides++;
                core_pitch_open();
                return;
            }
            n = JUMP;
        }
        if (n) {
            glide_start(v, t, from, n, G_TIME(g) && G_TYPE(g));
            return;
        }
    }
    if (on)
        glide_end(t);
}

/* JUMP blocks for more than JUMP_MIN never move STEP_MAX or less in two */
_Static_assert(2 * (int64_t)JUMP_MIN > (int64_t)STEP_MAX * JUMP, "a jump steps in every block");

/* a sound track's step as it is queued (clock interrupt): its pitch and marks */
void own_step(int t, struct core_trig_queued *q, unsigned fl, int root)
{
    unsigned short sr = irq_mask();
    if (q->rec->type) {
        if (fl & FL_PITCH) {
            int n = fold_note(root);
            if (n != root)
                midi_stats.folded++;
            q->rec->note = n + 24;
            q->rec->flags |= CORE_TRIG_NOTE;
        }
        if (fl & FL_LEGATO)
            q->rec->flags |= MARK_LEGATO;
        if (fl & FL_GLIDE)
            q->rec->flags |= MARK_GLIDE;
    }
    irq_restore(sr);
}

void own_hold(int t, uint32_t due)
{
    hold_due[t] = due;
    hold[t] = 1;
    holds = 1;
}

/* ev_seq_tick */
void own_tick(uint32_t next)
{
    int t;
    if (!holds)
        return;
    holds = 0;
    for (t = 0; t < TRACKS; t++) {
        unsigned short sr;
        int32_t keep;
        if (!hold[t])
            continue;
        if (!LATER(hold_due[t], seq_now)) {             /* taken, or about to be: the last top-up covers it */
            hold[t] = 0;
            continue;
        }
        holds = 1;
        keep = (int32_t)((next - seq_now) / TICK + 2) * TICK_LEN;
        sr = irq_mask();
        if (hold[t] && LEN_LEFT[t] > 0 && LEN_LEFT[t] < keep) {
            LEN_LEFT[t] = keep;
            midi_stats.holds++;
        }
        irq_restore(sr);
    }
}

void own_stop(void)
{
    int t;
    for (t = 0; t < TRACKS; t++)
        hold[t] = 0;
}
