/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midimachine-ar2 0.2: the MIDI machine (poly-seq design.md, section 5).
 *
 * Slot 46 (RS TEST's records, all eight; core gives a record a mod knob uses
 * CC 16 + k and NRPN 1:k), voice mask 0xff and home -1, so every track's
 * machine list offers it, just before DISABLE (core 0.38 keeps DISABLE
 * last). Its
 * engine is stock's DISABLE: the voice never starts for it (the veto), so
 * the engine only runs for a voice the track owned before the veto.
 *
 * At ev_tick: the tracks whose audio side plays the machine (0x8000ea00 +
 * track, as smpl-machines reads it) get CORE_VETO_MACHINE and their bit in
 * midi-ar2's midi_mm; the sound's mm_out goes to midi_route.
 *
 * CCs (0.2): SRC A..H are 8 CC values and SMPL A..H the CC number each
 * SRC knob sends (0..127, defaults 16..23, as a Digitone's destination
 * select). At ev_seq_tick, one MIDI-machine track a tick, each knob's value
 * (core_track_words, after the p-locks) and its CC number (the SMPL knob,
 * p-locks included) are compared with what was
 * last sent: a new value sends at once, a new number once it has held for
 * SETTLE audio blocks (about 0.2 s) (a select turned across numbers sends on the last only).
 * At most CC_PER_TICK go out a tick, so a scene change of 8 values takes 4
 * ticks. The numbers are the SMPL machine's knobs, stored with the sound:
 * A, B, D..H the track's SMPL words (core_track_words 17..24, after the
 * p-locks, unsmoothed), C smpl-knob-c's field (its p-lock, else the sound's
 * value as ev_tick read it), so turning C never moves SMP's sample slot. Not smpl_engine_word:
 * it can give stock's smoothed words (in the emulator, right after the
 * machine was chosen, the numbers ramped through 20..57). No per-block work.
 */
#include <stdint.h>
#include "analog-rytm-mk2/machines.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/seq.h"
#include "analog-rytm-mk2/voice.h"
#include "analog-rytm-mk2/lock.h"
#include "analog-rytm-mk2/load.h"

STORE_FIELD(mm_out);
SMPL_MACHINES;
extern const struct smpl_knob_c smpl_knob_c;   /* smpl-knob-c's: knob C's field */

#define SLOT 46
#define TRACKS 12
#define KNOBS 8
#define CC_PER_TICK 2
#define PLAYING ((const volatile int8_t *)0x8000ea00)   /* the SRC machine the audio side plays, by track */

extern volatile uint16_t midi_mm;
extern volatile uint8_t midi_route[TRACKS];
extern int midi_send_msg(int track, int len, const unsigned char *msg);
extern int midi_channel(int t);

struct mm_stats {
    uint32_t magic;                             /* "MMC1" */
    uint32_t ccs, ticks;
    uint16_t mask, veto;
    uint8_t last_cc[3];                         /* the last CC sent: status, number, value */
};
volatile struct mm_stats mm_stats;

/* every knob a plain 0..127 dial (BD HARD's DEC, 103): RS TEST's F and G
 * records are switches */
static const struct core_machine_look mm_looks[8] = {
    {103, 0}, {103, 0}, {103, 0}, {103, 0}, {103, 0}, {103, 0}, {103, 0}, {103, 0},
};

const struct core_machine mm_machine = {
    SLOT, CORE_ENGINE_DISABLE, -1, 0xff, CORE_MACHINE_LOOKS, "MIDI", "MIDI",
    {
        {"CC H", "C-H", 0, 127, 0, 0},          /* LEV's record: on H in a TEST slot */
        {"CC A", "C-A", 0, 127, 0, 0},
        {"CC B", "C-B", 0, 127, 0, 0},
        {"CC C", "C-C", 0, 127, 0, 0},
        {"CC D", "C-D", 0, 127, 0, 0},
        {"CC E", "C-E", 0, 127, 0, 0},
        {"CC F", "C-F", 0, 127, 0, 0},
        {"CC G", "C-G", 0, 127, 0, 0},
    },
    mm_looks,
};

/* SMPL A..H: the CC number SRC A..H sends, 0..127, defaults 16..23, each a
 * plain dial (BR's, 42) that turns as BR does (TUN, FIN and LEV's records
 * draw and turn otherwise) */
#define K(l, n, d) {l, n, 42, 0, 127 << 8, (d) << 8, 0}
static const uint16_t mm_turn[8] = {42, 42, 42, 42, 42, 42, 42, 42};
const struct smpl_machine mm_smpl = {
    SMPL_MACHINE(0), "MIDI CC NUMBERS", "MIDI", 0xff, SMPL_REQUIRED, SMPL_OWN_C, SLOT, 0,
    {K("#A", "CC A NUMBER", 16), K("#B", "CC B NUMBER", 17), K("#C", "CC C NUMBER", 18),
     K("#D", "CC D NUMBER", 19), K("#E", "CC E NUMBER", 20), K("#F", "CC F NUMBER", 21),
     K("#G", "CC G NUMBER", 22), K("#H", "CC H NUMBER", 23)},
    0, 0, mm_turn, 0xff, 0,                   /* unsmoothed: the value as locked, no ramp of CCs */
};

static uint16_t mask;
static uint8_t last[TRACKS][KNOBS];             /* 0x80 | value sent; 0: not sent yet */
static uint8_t lastn[TRACKS][KNOBS];            /* the CC number it went on */
/* A new number waits SETTLE audio blocks (about 0.2 s; a block is about
 * 0.66 ms, core_block) unchanged before the value goes out on it, so a turn
 * of a select across numbers sends on the one it stops at, not on each it
 * passes (120..127 are the channel mode messages) */
#define SETTLE 300
static uint8_t seen[TRACKS][KNOBS];             /* 0x80 | the number last read; 0: none */
static uint32_t seen_at[TRACKS][KNOBS];         /* the block it was first read */
/* from the sound at ev_tick (UI task), so the clock's tick reads no store:
 * whether the sound runs this machine (PLAYING, the audio side's, trails
 * it: a list preview, a change away), and knob C's stored number */
static uint8_t snd_ok[TRACKS];
static uint8_t c_base[TRACKS];                  /* 0x80 | number; 0: none */
static int rr;

/* knob k's value: SRC A..G are sound indices 10..16, H is 9 (LEV) */
static int value_of(const volatile uint16_t *w, int k)
{
    return w[k == 7 ? 9 : 10 + k] >> 8 & 127;
}

/* knob k's CC number: SMPL knob k (sound index 17 + k; C smpl-knob-c's
 * field), or -1 */
static int number_of(int t, const volatile uint16_t *w, int k)
{
    if (k == 2) {
        unsigned f = smpl_knob_c.field;
        int v;
        if (!f)
            return -1;
        v = core_lock_value(t, f);
        if (v >= 0)
            return v & 127;
        return c_base[t] ? c_base[t] & 127 : -1;
    }
    return w[17 + k] >> 8 & 127;
}

void mm_tick(void *ctrl)
{
    uint16_t m = 0;
    int t, k;
    (void)ctrl;
    for (t = 0; t < TRACKS; t++)
        if (PLAYING[t] == SLOT)
            m |= (uint16_t)(1u << t);
    if (!(m | mask))                            /* no MIDI-machine track, none before */
        return;
    for (t = 0; t < TRACKS; t++) {
        unsigned bit = 1u << t;
        if ((m ^ mask) & bit) {
            if (m & bit)
                core_trig_veto_set((unsigned)t, CORE_VETO_MACHINE);
            else
                core_trig_veto_clear((unsigned)t, CORE_VETO_MACHINE);
            for (k = 0; k < KNOBS; k++)
                last[t][k] = seen[t][k] = 0;
        }
        if (m & bit) {
            void *snd = core_track_sound(t);
            unsigned o = snd ? core_store_get(STORE(mm_out), snd, 0) : 0;
            unsigned f = smpl_knob_c.field;
            midi_route[t] = (uint8_t)o;
            snd_ok[t] = snd && smpl_sound_machine(snd) == &mm_smpl;
            c_base[t] = snd && f ? (uint8_t)(0x80 | (core_store_get(f, snd, 0) & 127u)) : 0;
        }
    }
    mask = m;
    midi_mm = m;
    mm_stats.magic = 0x4d4d4331u;
    mm_stats.mask = m;
    mm_stats.veto = 0;
    for (t = 0; t < TRACKS; t++)
        if (core_trig_veto[t] & CORE_VETO_MACHINE)
            mm_stats.veto |= (uint16_t)(1u << t);
}

void mm_seq_tick(void)
{
    int t, k, sent = 0, ch;
    uint32_t now = core_block;
    const volatile uint16_t *w;
    unsigned char msg[3];
    if (!mask)
        return;
    mm_stats.ticks++;
    for (t = rr; t < rr + TRACKS; t++)
        if (mask >> (t % TRACKS) & 1u)
            break;
    t %= TRACKS;
    rr = t + 1;
    ch = midi_channel(t);
    w = core_track_words(t);
    if (ch < 0 || !w)
        return;
    /* while the sound already runs another machine, its SMPL words hold
     * that machine's defaults, not CC numbers */
    if (!snd_ok[t])
        return;
    for (k = 0; k < KNOBS && sent < CC_PER_TICK; k++) {
        int v = value_of(w, k), n = number_of(t, w, k);
        if (n < 0)
            continue;
        if (seen[t][k] != (0x80 | n)) {
            seen[t][k] = (uint8_t)(0x80 | n);
            seen_at[t][k] = now;
        }
        if (lastn[t][k] != n || !last[t][k]) {
            if (now - seen_at[t][k] < SETTLE)
                continue;                       /* a new number: not settled yet */
        } else if (last[t][k] == (0x80 | v))
            continue;
        msg[0] = (unsigned char)(0xb0 | ch);
        msg[1] = (unsigned char)n;
        msg[2] = (unsigned char)v;
        if (!midi_send_msg(t, 3, msg))
            break;                              /* not now: again next time */
        last[t][k] = (uint8_t)(0x80 | v);
        lastn[t][k] = (uint8_t)n;
        mm_stats.ccs++;
        mm_stats.last_cc[0] = msg[0];
        mm_stats.last_cc[1] = msg[1];
        mm_stats.last_cc[2] = msg[2];
        sent++;
    }
}
