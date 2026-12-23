/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: the track's own voice (poly-seq design.md, section 7).
 *
 * Glide: a trig's new note is in the track's pitch word when
 * ev_voice_start runs. A gliding trig puts the pitch it comes from back,
 * and ev_pitch_block moves the word a step a block (about 0.67 ms) until it
 * is the note's. core calls that only while a track glides. A block's order
 * is stock taking its trigs (the note into the word), ev_pitch_block, then
 * ev_voice_start. The word has bit 0 set while a glide writes it, so a clear
 * one is a new note of stock's, from the sequencer, a pad or MIDI in.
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
#define AMP(v) ((struct amp_env *)(0x41329b54u + 0x20u * (unsigned)(v)))
#define AMP_DEC(t) (*(const volatile uint8_t *)(0x8000f7eeu + 0x54u * (unsigned)(t)))   /* 127 INF */

static volatile uint16_t gset[TRACKS];                  /* the playing sound's midi_glide */
static uint8_t holder[8];                               /* voice v's last track + 1 */
static int32_t last_pitch[TRACKS];
static uint8_t known[TRACKS];
static uint32_t gliding;                                /* a bit a track with left: only those are read a block */
static struct {
    int32_t at, step, to, left;                         /* left: blocks to go, 0 none */
    int32_t gliss;
} glide[TRACKS];
static volatile uint8_t hold[TRACKS];                   /* a legato step waits for its trig */
static uint32_t hold_due[TRACKS];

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

/* ev_pitch_block (audio interrupt), while a track glides */
int32_t midi_pitch_block(void)
{
    uint32_t m = gliding;
    int t;
    for (t = 0; m; t++, m >>= 1) {
        if (!(m & 1u))
            continue;
        if (!(CORE_PITCH[t] & OURS)) {                  /* a trig was taken: the word is its note, for midi_voice_start */
            if (TRIG_STATE[t] != 1) {                   /* which never came: it got no voice */
                last_pitch[t] = CORE_PITCH[t];
                glide[t].left = 0;
                gliding &= ~(1u << t);
            }
            continue;
        }
        if (--glide[t].left) {
            int32_t p = glide[t].at += glide[t].step;
            CORE_PITCH[t] = (glide[t].gliss ? (p + 0x8000) & ~0xffff : p) | OURS;
        } else {
            CORE_PITCH[t] = glide[t].at = glide[t].to;
            gliding &= ~(1u << t);
        }
    }
    return gliding != 0;
}

/* ev_voice_start (audio interrupt): track t's trig takes voice v */
void midi_voice_start(unsigned v, unsigned t)
{
    uint32_t fl = core_trig_flags[t], g = gset[t];
    int before = (int)holder[v] - 1, legato = 0;
    int32_t to, from;
    holder[v] = (uint8_t)(t + 1);
    if (before >= 0 && before != (int)t && glide[before].left) {    /* its partner took the voice */
        glide[before].left = 0;
        gliding &= ~(1u << before);
        if (CORE_PITCH[before] & OURS)
            CORE_PITCH[before] = glide[before].to;
    }
    if (arp_on >> t & 1u)
        arp_voice((int)t, fl);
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
        if (fl & CORE_TRIG_RETRIG)                      /* its repeats start as repeats do */
            RETRIG_FLAGS(t) &= ~MARK_LEGATO;
    }
    to = CORE_PITCH[t];
    if (glide[t].left ? to & OURS : !(fl & CORE_TRIG_NOTE) && to == last_pitch[t])
        return;                                         /* no note of its own: the pitch goes on. A pad's or a MIDI note has no CORE_TRIG_NOTE */
    from = glide[t].left ? glide[t].at : last_pitch[t];
    last_pitch[t] = to;
    if (G_TIME(g) && known[t] && from != to && (!G_MODE(g) || legato || (fl & MARK_GLIDE))) {
        uint32_t n = G_TIME(g);
        n = n * n * 3 / 16 + 1;                         /* blocks: 127 about 2 s */
        glide[t].at = from;
        glide[t].to = to;
        glide[t].step = (to - from) / (int32_t)n;
        glide[t].gliss = G_TYPE(g);
        glide[t].left = (int32_t)n;
        gliding |= 1u << t;
        CORE_PITCH[t] = (G_TYPE(g) ? (from + 0x8000) & ~0xffff : from) | OURS;
        midi_stats.glides++;
        core_pitch_open();
    } else {
        glide[t].left = 0;
        gliding &= ~(1u << t);
    }
    known[t] = 1;
}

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
}

/* ev_seq_tick */
void own_tick(uint32_t next)
{
    int t;
    for (t = 0; t < TRACKS; t++) {
        unsigned short sr;
        int32_t keep;
        if (!hold[t])
            continue;
        if (!LATER(hold_due[t], seq_now)) {             /* taken, or about to be: the last top-up covers it */
            hold[t] = 0;
            continue;
        }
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
