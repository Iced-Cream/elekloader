/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2's glide (mods/midi-ar2/own.c) on the computer, a block at a time in the audio interrupt's order:
 * stock takes a trig (its note into the pitch word, the track's state 1), core's pitch event, the voice
 * event. The fixed addresses own.c uses are arrays here. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../mods/midi-ar2/midi.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/voice.h"
#undef CORE_PITCH
#undef core_trig_flags
#undef TRIG_STATE
#define CORE_PITCH host_pitch
#define core_trig_flags host_flags
#define TRIG_STATE host_state
static volatile int32_t host_pitch[13], host_state[13];
static volatile uint32_t host_flags[13];
#define AMP(v) (&host_amp[v])
#define AMP_DEC(t) ((void)(t), 0)
static struct { volatile int32_t state, count; } host_amp[8];
#include "../mods/midi-ar2/own.c"

char midi_glide[1];
volatile struct midi_stats midi_stats;
volatile uint32_t seq_now;
volatile uint16_t arp_on, arp_first;
unsigned short irq_mask(void) { return 0; }
void irq_restore(unsigned short sr) { (void)sr; }
void arp_voice(int t, uint32_t flags) { (void)t; (void)flags; }
int fold_note(int n) { return n; }
unsigned core_store_get(unsigned f, void *i, int x) { (void)f; (void)i; (void)x; return 0; }
void core_store_set(unsigned f, void *i, int x, unsigned v) { (void)f; (void)i; (void)x; (void)v; }
void *core_track_sound(int t) { (void)t; return 0; }

static int bad;
/* glide.s's loop */
static int32_t midi_pitch_block(void)
{
    unsigned t, due;
    turn.block += 2;
    due = turn.due[turn.block >> 1 & 3];
    for (t = 0; t < TRACKS; t++)
        if (due & BIT(t))
            midi_glide_step(t);
    return turn.all;
}
static void ok(int c, const char *what) { printf("%s  %s\n", c ? "ok" : "BAD", what); bad |= !c; }
#define N(n) ((int32_t)(n) << 16)
static int open_;
void core_pitch_open(void) { open_ = 1; }
static void block(void)
{
    if (open_)
        open_ = midi_pitch_block();
    if (host_state[2] == 1) {
        midi_voice_start(2, 2);
        host_state[2] = 0;
    }
}
static void blocks(int n) { while (n--) block(); }
static void take(int note, uint32_t fl)
{
    host_pitch[2] = N(note);
    core_trig_flags[2] = fl;
    host_state[2] = 1;
    block();
}
static void trig(int note, uint32_t fl) { take(note, fl | CORE_TRIG_NOTE); }
static void live(int note) { take(note, CORE_TRIG_SYN | CORE_TRIG_AMP | 1); }  /* a pad's or a MIDI note */
static int at(int32_t p) { return host_pitch[2] == (p | 1); }                  /* a glide's own value: bit 0 set */
static void sound(unsigned time, unsigned gliss, unsigned legato) { gset[2] = (uint16_t)(time | gliss << 7 | legato << 8); }

int main(void)
{
    int32_t was;
    int i;
    sound(40, 0, 0);
    trig(60, 0);
    ok(host_pitch[2] == N(60), "the first note starts at its pitch");
    trig(72, 0);
    ok(at(N(60)), "a glide starts where the note before was");
    blocks(150);
    was = host_pitch[2];
    ok(was > N(65) && was < N(67), "half way after half its time");
    blocks(400);
    ok(host_pitch[2] == N(72) && !open_, "it ends on the note, and the event shuts");
    trig(60, 0);
    blocks(150);
    was = host_pitch[2];
    trig(67, 0);
    ok(host_pitch[2] == was, "a note during a glide starts where the glide is");
    blocks(400);
    ok(host_pitch[2] == N(67), "and ends on its own pitch");
    trig(60, 0);
    blocks(150);
    sound(0, 0, 0);
    trig(72, 0);
    ok(host_pitch[2] == N(72), "a note with no glide during a glide plays at once");
    blocks(400);
    ok(host_pitch[2] == N(72), "and stays");
    sound(40, 0, 1);
    trig(60, 0);
    trig(72, MARK_GLIDE);
    blocks(150);
    trig(60, 0);
    ok(host_pitch[2] == N(60), "MODE LEGATO: a plain step during a glide plays at once");
    blocks(400);
    ok(host_pitch[2] == N(60), "and stays");
    sound(40, 1, 0);
    trig(72, 0);
    for (i = 0; i < 400 && !at(N(66)); i++)
        block();
    trig(66, 0);
    blocks(400);
    ok(host_pitch[2] == N(66), "GLISS: a note that equals the glide's pitch just then is kept");
    sound(40, 0, 0);
    trig(60, 0);
    blocks(400);
    live(72);
    ok(at(N(60)), "a live note glides from the note before");
    blocks(150);
    was = host_pitch[2];
    live(67);
    ok(at(was), "a live note during a glide starts where the glide is");
    blocks(400);
    ok(host_pitch[2] == N(67), "and ends on its own pitch");
    trig(60, 0);
    blocks(150);
    was = host_pitch[2];
    core_trig_flags[2] = CORE_TRIG_SYN | 1;
    host_state[2] = 1;
    open_ = midi_pitch_block();
    midi_voice_start(2, 2);
    host_state[2] = 0;
    blocks(4);                                          /* a glide steps in at least one of four blocks */
    ok(host_pitch[2] < was && host_pitch[2] > N(60), "a trig with no note of its own lets the glide go on");
    blocks(400);
    ok(host_pitch[2] == N(60), "to its end");
    trig(72, 0);
    blocks(150);
    host_pitch[2] = N(65);                              /* taken, but it gets no voice */
    host_state[2] = 1;
    open_ = midi_pitch_block();
    host_state[2] = 0;
    blocks(400);
    ok(host_pitch[2] == N(65) && !open_, "a note that gets no voice ends the glide and keeps its pitch");
    sound(0, 0, 0);
    trig(79, 0);
    host_amp[2].state = 2;
    trig(60, MARK_LEGATO);
    ok(at(N(79)) && midi_stats.jumps == 1, "a wide legato jump with no glide starts at the note before");
    for (i = 0, was = N(79); i < JUMP; i++) {
        block();
        if (was - host_pitch[2] > N(2) || host_pitch[2] > was)
            break;
        was = host_pitch[2];
    }
    ok(i == JUMP && host_pitch[2] == N(60), "gets there in JUMP blocks, by steps under 2 semitones");
    block();
    ok(!open_, "and the event shuts");
    trig(65, MARK_LEGATO);
    ok(host_pitch[2] == N(65) && !open_, "a fourth jumps at once");
    trig(84, 0);
    ok(host_pitch[2] == N(84) && !open_, "so does a wide jump that is no legato");
    sound(40, 0, 0);
    trig(60, MARK_LEGATO);
    blocks(150);
    ok(host_pitch[2] > N(71) && host_pitch[2] < N(73), "a longer glide keeps its own time");
    blocks(400);
    sound(3, 0, 0);
    trig(80, MARK_LEGATO);
    blocks(6);
    ok(host_pitch[2] > N(68) && host_pitch[2] < N(72), "a shorter one takes JUMP blocks");
    host_amp[2].state = 4;
    sound(0, 0, 0);
    blocks(20);
    trig(50, MARK_LEGATO);
    ok(host_pitch[2] == N(50) && midi_stats.jumps == 2, "with the envelope over the note starts at its pitch");
    return bad;
}
