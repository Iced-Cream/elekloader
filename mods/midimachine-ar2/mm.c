/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midimachine-ar2 (phase 1): the MIDI machine (poly-seq design.md, section 5).
 *
 * Slot 46 (RS TEST's records, all eight; core gives a record a mod knob uses
 * CC 16 + k and NRPN 1:k), voice mask 0xff and home -1, so every track's
 * machine list offers it, last, with the shared machines. Its
 * engine is stock's DISABLE: the voice never starts for it (the veto), so
 * the engine only runs for a voice the track owned before the veto.
 *
 * At ev_tick: the tracks whose audio side plays the machine (0x8000ea00 +
 * track, as smpl-machines reads it) get CORE_VETO_MACHINE and their bit in
 * midi-ar2's midi_mm; the sound's mm_out goes to midi_route.
 *
 * CCs: at ev_seq_tick, one MIDI-machine track a tick, its 16 knob values
 * (SRC: core_track_words, after the p-locks; SMPL: smpl_engine_word) are
 * compared with what was last sent; at most CC_PER_TICK go out a tick, so a
 * scene change of 16 values takes 8 ticks. A knob's CC number is its mm_cc
 * element, kept XOR its default (SRC A..H 16..23, SMPL A..H 24..31; a
 * stored value equal to the default is 0 = off). No per-block work.
 */
#include <stdint.h>
#include "analog-rytm-mk2/machines.h"
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/seq.h"
#include "analog-rytm-mk2/voice.h"

STORE_FIELD(mm_cc);
STORE_FIELD(mm_out);
SMPL_MACHINES;

#define SLOT 46
#define TRACKS 12
#define KNOBS 16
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

#define K(l, n) {l, n, 0, 0, 127 << 8, 0, 0}
const struct smpl_machine mm_smpl = {
    SMPL_MACHINE(0), "MIDI CC 9-16", "MIDI", 0xff, SMPL_REQUIRED, SMPL_OWN_C, SLOT, 0,
    {K("CC9", "CC 9"), K("CC10", "CC 10"), K("CC11", "CC 11"), K("CC12", "CC 12"),
     K("CC13", "CC 13"), K("CC14", "CC 14"), K("CC15", "CC 15"), K("CC16", "CC 16")},
    0, 0, 0, 0xff, 0,                         /* unsmoothed: the value as locked, no ramp of CCs */
};

static uint16_t mask;
static uint8_t last[TRACKS][KNOBS];             /* 0x80 | value sent; 0: not sent yet */
static uint8_t ccn[TRACKS][KNOBS];              /* the CC numbers, 0 off (from the sound at ev_tick) */
static int rr;

/* knob k: SRC A..G are sound indices 10..16, H is 9 (LEV); SMPL A..H 17..24 */
static int value_of(int t, int k)
{
    if (k < 8) {
        const volatile uint16_t *w = core_track_words(t);
        if (!w)
            return -1;
        return w[k == 7 ? 9 : 10 + k] >> 8 & 127;
    }
    return (int)(uint16_t)smpl_engine_word(t, k - 8) >> 8 & 127;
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
                last[t][k] = 0;
        }
        if (m & bit) {
            void *snd = core_track_sound(t);
            unsigned o = snd ? core_store_get(STORE(mm_out), snd, 0) : 0;
            midi_route[t] = (uint8_t)o;
            for (k = 0; k < KNOBS; k++) {
                unsigned v = snd ? core_store_get_at(STORE(mm_cc), snd, 0, (unsigned)k) : 0;
                ccn[t][k] = (uint8_t)((v ^ (16u + (unsigned)k)) & 127u);
            }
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
    if (ch < 0)
        return;
    for (k = 0; k < KNOBS && sent < CC_PER_TICK; k++) {
        int v = value_of(t, k);
        if (v < 0 || !ccn[t][k] || last[t][k] == (0x80 | v))
            continue;
        msg[0] = (unsigned char)(0xb0 | ch);
        msg[1] = ccn[t][k];
        msg[2] = (unsigned char)v;
        if (!midi_send_msg(t, 3, msg))
            break;                              /* not now: again next time */
        last[t][k] = (uint8_t)(0x80 | v);
        mm_stats.ccs++;
        mm_stats.last_cc[0] = msg[0];
        mm_stats.last_cc[1] = msg[1];
        mm_stats.last_cc[2] = msg[2];
        sent++;
    }
}
