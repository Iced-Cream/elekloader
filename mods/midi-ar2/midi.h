/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: what its files share. midi.c the step data, the sender and its
 * notes; own.c the track's own voice (pitch range, glide, legato); arp.c the
 * arp; ui.c the menu rows. Times are the trig queue's (seq.h,
 * core_seq_time): 225,000 a 1/96, and wrap, so compare with LATER. */
#ifndef MIDI_AR2_H
#define MIDI_AR2_H
#include <stdint.h>
#include "analog-rytm-mk2/seq.h"

#define TRACKS 12
#define NOTES 8                                 /* a chord */
#define ARP_NOTES (NOTES + 3)                   /* with NO2..NO4 */
#define NONE 0xffffffffu                        /* a length: INF */
#define TICK CORE_SEQ_TICK
#define LATER(a, b) ((int32_t)((a) - (b)) > 0)

#define FL_LEGATO 1u
#define FL_GLIDE 2u
#define FL_RESTART 4u
#define FL_PITCH 8u

/* marks in a trig's flags (seq.h) */
#define MARK_LEGATO CORE_TRIG_MOD(0)
#define MARK_GLIDE CORE_TRIG_MOD(1)
#define MARK_ARP CORE_TRIG_MOD(2)               /* an arp's note after its step's first */

/* stock, OS 1.74 (Ghidra: trig fire 0x4009aa28, note queue 0x40120054) */
#define PATTERNS 0x407dd8e3u                    /* pattern p's object: + 0x14f00 * p */
#define PATTERN_SIZE 0x14f00u
#define LEN_TABLE ((const volatile uint32_t *)0x401f88d0)  /* index -> length; 1 step = 2,700,000 */
#define LEN_INF 127
#define TRIG_STATE ((const volatile int32_t *)0x8000e508)  /* track t's: 1 from a trig's taking to its voice event */

struct arp_set {
    uint8_t mode, spd, rng, leg, len;           /* rng 1..8; len a LEN index */
    int8_t no[3];                               /* 0 none */
    uint8_t steps;                              /* 1..16 */
    int8_t off[16];
};
enum { ARP_OFF, ARP_THR, ARP_UP, ARP_DWN, ARP_CYC, ARP_SHF, ARP_RND, ARP_PLY, ARP_CYD, ARP_MODES };

/* midi.c */
void *pattern_item(int p);
unsigned short irq_mask(void);
void irq_restore(unsigned short sr);
uint32_t len_time(int index, int tps);          /* a LEN index in queue time */
void midi_pend(int t, uint32_t due, uint32_t len, const uint8_t *notes, int n, int vel, unsigned fl);
int fold_note(int midi);                        /* a MIDI note in the range the voice takes */
extern volatile uint32_t seq_now;               /* the queue time of the clock's last call */
extern volatile uint16_t sendmidi;

/* own.c */
void own_step(int t, struct core_trig_queued *q, unsigned fl, int root);
void own_hold(int t, uint32_t due);             /* a legato trig is due: the note before waits for it */
void own_tick(uint32_t next);
void own_stop(void);
void glide_refresh(int t);
unsigned glide_get(void *snd);
void glide_put(void *snd, unsigned v);
#define G_TIME(v) ((v) & 127u)
#define G_TYPE(v) ((v) >> 7 & 1u)               /* 1 GLISS */
#define G_MODE(v) ((v) >> 8 & 1u)               /* 1 legato only */

/* arp.c */
struct arp_out {                                /* the note an arp gave stock last, as played over MIDI */
    volatile uint8_t set;
    uint8_t folded, n, fl;
    uint8_t notes[NOTES];
    uint32_t len;
};
extern struct arp_out arp_out[TRACKS];
const struct arp_set *arp_for(int p, int t);    /* any context; 0 off or not known yet */
void arp_step(int t, const struct arp_set *a, const uint8_t *notes, int n, unsigned fl, int vel,
              uint32_t due, uint32_t len, const struct core_trig_queued *q);
void arp_play(int t, const struct arp_set *a, const uint8_t *notes, int n, unsigned fl, int vel,
              uint32_t len, const struct core_trig_queued *q);  /* ev_play */
void arp_go(void);                              /* the first step's runs start (clock) */
void arp_tick(uint32_t next);
void arp_stop(void);
void arp_refresh(void);                         /* ev_tick */
void arp_voice(int t);                          /* a step's trig of t was taken (audio) */
void arp_read(int p, int t, struct arp_set *a);
void arp_write(int p, int t, const struct arp_set *a);
extern volatile uint16_t arp_on;                /* bit t: a run or a step's start waits */
extern volatile uint16_t arp_first;             /* bit t: PLAY's first step has a run, not started yet */

struct midi_stats {                             /* readback for checks (emulator memory read) */
    uint32_t magic;                             /* "MID2" */
    uint32_t chords, notes_on, notes_off, dropped, refused, mm_trigs, seq_midi, busy;
    uint32_t last_on[4];                        /* the last chord's first 4 note-ons: ch << 16 | note << 8 | vel */
    uint16_t active, sendmidi, chordy, mm;
    uint32_t legatos, not_up, glides, holds, arp_notes, arp_full, arp_late, folded, jumps;
};
extern volatile struct midi_stats midi_stats;
#endif
