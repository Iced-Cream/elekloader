/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.11: the sequencer's events and getters (docs/ADAPTING.md, "The
 * sequencer (core-ar2 0.11, Analog Rytm MKII)"). Events are subscribed in
 * mod.json, {"event": "ev_seq_step", "fn": "my_step"}; calls are core's
 * exports. The events run in the sequencer clock's interrupt: keep them
 * short, never wait, and send MIDI only with core_midi_try_send (sent at
 * once when the sender has room, else queued).
 */
#ifndef ELEKLOADER_AR2_SEQ_H
#define ELEKLOADER_AR2_SEQ_H

#include <stdint.h>

/* ev_seq_step: void f(uint32_t steps, uint32_t trigs), at the end of a clock
 * tick where any track reached a step boundary. Bit t of steps: track t
 * (0..12, 12 the FX track) made its next step's trig, one step ahead of the
 * sound (the step after core_track_step(t)); bit t of trigs: that step
 * plays a trig, a trigless lock trig too (core_step_trig tells them
 * apart). A step without a trig, a failed condition (FILL, PRE, a ratio)
 * and a failed probability are no trig. Microtiming and retrigs don't add
 * calls: they ride in the trig. Each track keeps its own speed, so the
 * masks hold only the tracks at a boundary this tick.
 * The first step after PLAY comes as its own call first, at the tick the
 * play state becomes 1: steps 0x1fff | CORE_SEQ_FIRST, trigs the tracks
 * whose step-1 trig stock had made before PLAY (its condition evaluated).
 * Their mod locks are set then too (core_lock_value). The same tick's
 * ordinary call, for step 2, follows it. */
#define CORE_SEQ_FIRST 0x80000000u

/* ev_seq_tick: void f(void), each clock tick (96 a quarter note), playing or
 * stopped, after ev_seq_step. (With an external MIDI clock it comes 24 a
 * quarter: core_seq_time below, core 0.43.) */

/* ev_transport: void f(int32_t state), at the first tick the play state
 * differs from the last tick's: core_transport()'s new value. */

/* the play state: 1 playing, 0 stopped */
int core_transport(void);
/* the pattern playing (0..127), and the one it changes to next: a pattern
 * selected while playing, or a chain's next; the one playing when none is
 * queued. -1 for none */
int core_pattern_now(void);
int core_pattern_next(void);
/* the tempo, BPM x 120 */
unsigned core_tempo(void);
/* track t's speed as the clock plays it, 0..6: 0 2x, 1 3/2x, 2 1x, 3 3/4x,
 * 4 1/2x, 5 1/4x, 6 1/8x (a 1x step is 24 ticks, a 1/2x one 48); a change
 * takes effect at the track's next step. And the step starting now (0..63).
 * -1 for a track out of range */
int core_track_speed(int track);
int core_track_step(int track);
/* the length track t's steps wrap at as the clock plays the pattern now
 * playing: the track's own in per-track scale mode, else the pattern's.
 * -1 for a track out of range or no pattern playing */
int core_track_length(int track);
/* step (0..63) of track t in live pattern p (0..127), as stored:
 * CORE_STEP_NOTE a trig that triggers the sound, CORE_STEP_LOCK a trigless
 * lock trig, 0 none, -1 out of range. A track in euclidean mode answers
 * from its map (note trigs only). Before conditions and probability, unlike
 * ev_seq_step's trigs. ev_seq_step's steps are one ahead of the sound, so
 * at a pattern change a step it reports may be in core_pattern_next(), not
 * core_pattern_now(): pass the one the step belongs to. While the change
 * copies the new pattern in, a read may see either pattern's step. Any
 * context. */
#define CORE_STEP_NOTE 1
#define CORE_STEP_LOCK 2
int core_step_trig(int pattern, int track, int step);

/* ---- (0.34) the step a trig plays ----
 * core_trig_step: the step of the trig track's voice took last, from the
 * audio interrupt's trig queue intake (0x40120028), which runs before the
 * block's voices: so a machine's engine with a trig this block reads its
 * own. pattern is the pattern the step is in (0..127), step the step the
 * trig plays (0..63, after stock's remap and per-track wrap, the landing
 * step in euclidean mode, not the data step), speed the track's speed
 * there (0..6, as core_track_speed). 1 known; 0 not: a pad's or a trig
 * key's play, or nothing taken yet. Any context; one word, read whole.
 * Microtiming moves a trig, not its step: a trig delayed past the next
 * step boundary still reads its own step, as each queue slot keeps its own. */
struct core_trig_step {
    int8_t pattern, step, speed, known;
};
int core_trig_step(int track, struct core_trig_step *out);

/* step's delay in pattern's track, as stock times the trig it makes there:
 * micro timing (the hit's data step's in euclidean mode, after stock's
 * quantize) plus swing where the step's trig word swings, in 1/65536 of a
 * step (signed). 0 out of range or for a euclidean step with no hit. Any
 * context. */
int core_step_delay(int pattern, int track, int step);

/* a key for core_step_delay(pattern, track, step), from the bytes it reads,
 * without its divides: equal keys give equal delays, so a delay kept with
 * its key still holds while the key is unchanged. 0xffffffff where the
 * delay is 0 for a euclidean step with no hit or out of range. Any context. */
unsigned core_step_delay_key(int pattern, int track, int step);

/* the euclidean sequencer's settings of pattern's track: on (1 euclidean
 * mode), the pulses PL1 and PL2, op 0..3 OR, XOR, AND, SUB (gen 1 and not
 * gen 2), the rotations RO1, RO2 and TRO as shown (-63..+63), the length
 * the generators run over (the track's in per-track scale mode, else the
 * pattern's) and the track's speed (0..6). Stock clamps the rotations to
 * +-(length - 1) and the pulses to 0..length when it generates. Answers on;
 * 0 too for out of range. Any context. */
struct core_euclid {
    uint8_t on, pl1, pl2, op;
    int8_t ro1, ro2, tro;
    uint8_t length, speed;
};
int core_euclid(int pattern, int track, struct core_euclid *e);
/* (0.34) whether pattern's track has EUC on, reading that byte only:
 * for an audio-side test before core_euclid's whole read */
int core_euclid_on(int pattern, int track);

/* FREEZE TRACK (FUNC + EUC off on the TRIG page) bakes the euclidean
 * sequence into trigs: each sounding hit step gets a copy of the step whose
 * data it played (trig, note, flags with that step's swing bit, micro
 * timing, condition, every lock), every other step is cleared. A handler in
 * ev_euclid_bake gets f(track, 0) just before the bake, while
 * core_euclid_data_step still answers for the euclidean map, and f(track, 1)
 * just after it (a mod may then rewrite the track, with core_track_edit).
 * UI task. (0.34; mods/core-ar2/eucbake.c) */
typedef void (*ev_euclid_bake_t)(int track, int after);

/* the step whose data the current pattern's track plays on step (a hit's,
 * in euclidean mode; stock's map), -1 none (no hit there, or out of
 * range). UI task. */
int core_euclid_data_step(int track, int step);

/* (core 0.37) ev_trig_vel: int32_t f(int32_t track, int32_t vel), the
 * velocity a sequencer trig plays, each handler given the one before's; in
 * the clock's interrupt. ev_param_block: void f(uint32_t pre), before
 * (pre 1) and after (pre 0) stock's per-block LFO pass over the tracks'
 * parameter words, in the audio interrupt. ev_analog_frame:
 * void f(uint32_t *frame), the analog voices' control frame (0x800063c0)
 * once a block, before stock sends it, in the audio interrupt; std1's
 * ev_voice_start and ev_voice_end say which track owns each voice.
 * core_track_words(t): track t's (0..12, 12 the FX track) 42 parameter
 * words as its trigs left them, after the p-locks and before the LFO (read
 * them in ev_param_block's pre 1), 0 for another t. */
const volatile uint16_t *core_track_words(int32_t t);

/* (core 0.43) ev_pitch_block: int32_t f(void), in the audio interrupt once a
 * block, after ev_param_block's pre 0 and before the voices read their
 * pitch, but only while a mod asks for it: with nobody asking it costs a
 * byte test a block. core_pitch_open() opens the gate (any context, one
 * store): put what the handler works on in place first. The handler answers
 * 1 while it needs the next block too; when every mod's answers 0, core
 * shuts the gate. For work that comes and goes, such as a glide. Track t's
 * pitch word (t 0..11) is CORE_PITCH[t], semitones in 16.16 with 60 at the
 * centre: stock writes it when a trig with a note is taken, and its machine
 * and sample layer read it every block. That write comes before this event
 * in the block, ev_voice_start after it: leave a track alone while its
 * trig state (0x8000e508 + 4t) is 1, or its new note is lost. */
#define CORE_PITCH ((volatile int32_t *)0x80006388)
void core_pitch_open(void);

/* (core 0.43) The trig queue, from ev_seq_step and ev_seq_tick only (they
 * run in the clock's interrupt; nothing here may be called from elsewhere).
 *
 * core_seq_time: the queue time the next ev_seq_tick comes at. A 1x step is
 * 6 x CORE_SEQ_PULSE long; the time wraps, so compare by difference. With
 * the internal clock two ticks are CORE_SEQ_TICK apart; with an external
 * one ev_seq_tick comes only once a pulse, CORE_SEQ_PULSE apart: count time
 * with this, not by calls.
 *
 * core_trig_queued: the trig the clock just queued for track, in
 * ev_seq_step's call that has the track in trigs; 0 when it has none or the
 * audio interrupt took it already (PLAY's first step may be). rec may be
 * changed until it is due: note (60 the centre; set CORE_TRIG_NOTE in flags
 * with it), length and flags are what a mod has reason to. pattern, step and
 * speed are core_trig_step's.
 *
 * core_track_play: queues a note on track (0..11) at p->due, a queue time no
 * more than a tick ahead. It plays as a sequencer trig does: mutes, pads and
 * the veto hold, and it ends after p->length. 1 queued; 0 not: stopped, or
 * fewer than two of the track's three places free (the sequencer takes one
 * for its next step without looking), so try again at the next tick or let
 * it go. The note belongs to the step the track took last (core_trig_step).
 * p->locks is a lock list in stock's layout, kept in place until the note
 * has been taken; 0 for none, which drops the step's p-locks. */
/* (core 0.45) ev_play: void f(void), as PLAY starts, before its first step's
 * trigs are queued; a task, or whatever called for PLAY, and no hurry. The
 * only sure place to change those trigs: they are due one audio block after
 * PLAY, often before ev_seq_step's CORE_SEQ_FIRST call.
 * core_play_trig(track, &q), in ev_play: the track's first trig, 0 for none.
 * Its rec's note, length and flags may be changed, as core_trig_queued's;
 * due is not known yet and 0. In the CORE_SEQ_FIRST call it answers for the
 * tracks asked for in ev_play, with due, whether the trig was taken or not
 * (or muted); rec is then only to read. With a count-in ev_play comes too,
 * and nothing it changes plays: the first step then comes as any other. */
#define CORE_SEQ_PULSE 900000u          /* 1/24 of a quarter */
#define CORE_SEQ_TICK 225000u           /* 1/96 */
#define CORE_LEN_STEP 2700000u          /* a trig's length: a 1/16; 0 is INF. Half the queue time's rate */

/* a trig's flags: stock's, and eight for mods, which stock never tests and
 * which come out in core_trig_flags when the trig is taken (0x01000000 and
 * 0x02000000 are midi-ar2's) */
#define CORE_TRIG_SYN 0x80u
#define CORE_TRIG_SMP 0x100u
#define CORE_TRIG_ENV 0x200u
#define CORE_TRIG_AMP 0x20000u          /* the amp envelope starts */
#define CORE_TRIG_RETRIG 0x2u
#define CORE_TRIG_ACCENT 0x8u
#define CORE_TRIG_NOTE 0x10000u         /* note is valid; a pad's or a MIDI note comes out without it */
#define CORE_TRIG_MIDI 0x40000u         /* send it, as TRK SEND MIDI does */
#define CORE_TRIG_MOD(n) (0x01000000u << (n))   /* n 0..7 */

struct core_trig_rec {
    uint32_t type;                      /* 0 empty or taken */
    uint16_t vel, lock_vel;             /* << 8 */
    int32_t note, slide;
    uint32_t slope, flags;
    int32_t sound;                      /* a pool sound 0..127, or -1 the kit's */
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
    int16_t note;                       /* 60 the centre */
    uint8_t vel, pad;                   /* 0..127 */
    uint32_t length;                    /* CORE_LEN_STEP a 1/16, 0 INF */
    uint32_t due;                       /* queue time */
    uint32_t flags;                     /* CORE_TRIG_SYN, _SMP, _ENV (none: all three), _ACCENT, _MIDI, _MOD(n) */
    int32_t sound;                      /* a pool sound, or -1 */
    const void *locks;
};
uint32_t core_seq_time(void);
int core_play_trig(int track, struct core_trig_queued *out);
int core_trig_queued(int track, struct core_trig_queued *out);
int core_track_play(int track, const struct core_play *p);

/* audio blocks: core_block in analog-rytm-mk2/load.h */

#endif
