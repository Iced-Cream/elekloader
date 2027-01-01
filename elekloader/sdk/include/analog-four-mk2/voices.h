/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* a4-voices 0.1 (mods/voices-a4mk2): digital voices on the Analog Four MKII.
 *
 * An engine renders 32 samples a block for a synth voice (0..3) into that
 * voice's noise source, so its sound goes through stock's noise level, then
 * the voice's own filters and amp. A report-only engine renders nothing: it
 * is told what the voice plays, for a mod whose sound is made elsewhere.
 *
 * An engine is a record in the table a4v_engines, with an id from the pool
 * a4v_engine_ids:
 *
 *     "pool_ids": {"a4v_engine_ids": 1},
 *     "contribute": [
 *       {"to": "a4v_engines", "order": 50, "data": "00000000",
 *        "relocs": [[0, "abs32", "sym:my_engine", 0]]}],
 *     "requires": ["core", "a4-voices"]
 *
 *     extern const char __pool_a4v_engine_ids[];
 *     const struct a4v_engine my_engine =
 *         {(uint32_t)__pool_a4v_engine_ids, A4V_ABI, 0, "MINE", my_render};
 *
 * The lockfile keeps the ids, so a project may hold one.
 *
 * Which engine a voice runs is up to the pickers (the table a4v_pickers):
 * each block, for each synth voice, they are asked in contribution order and
 * the first id that is not 0 owns the voice. A voice nobody picks keeps
 * stock's noise. So one engine at most runs on a voice, and a mod that
 * replaces the whole voice goes before one that adds to it: order 30 for a
 * voice in place of the oscillators, 60 for one in place of the noise.
 *
 * Everything here runs in the audio interrupt: no firmware calls. */
#ifndef ELEKLOADER_A4_VOICES_H
#define ELEKLOADER_A4_VOICES_H

#include <stdint.h>

#define A4V_ABI 1
#define A4V_VOICES 4
#define A4V_FRAMES 32
#define A4V_NOTES 4             /* the most notes a track's list holds */
#define A4V_IDS 32              /* ids are 1..A4V_IDS-1; 0 is none */

/* a4v_play.flags */
#define A4V_START 1             /* a note started on the voice in this block */
#define A4V_TRIGLESS 2          /* a trigless trig reached it: new locks, the note (if any) goes on */
#define A4V_RETRIG 4            /* stock restarts OSC1's cycle in this block */
#define A4V_ENDED 8             /* the voice's note ended since the last call (its release starts,
                                   or, with A4V_START, another note took the voice) */
#define A4V_GATE 16             /* a note is held on the voice */
#define A4V_LEAD 32             /* the voice speaks for its track: the one among the track's voices
                                   whose call a track-wide engine should act on */
#define A4V_TAKEN 64            /* the first call since the engine got the voice */
#define A4V_LEFT 128            /* the last call: the voice went to another engine, to none, or to
                                   another track (track is the old one). Nothing is rendered, and
                                   only voice, track, flags and the track's list mean anything */

struct a4v_play {
    uint8_t voice, track;       /* 0..3 */
    uint8_t flags;
    uint8_t note;               /* the voice's MIDI note */
    uint8_t velocity;           /* 0..127 */
    uint8_t count;              /* the track's held notes, in notes[]: a chord's too on a track
                                   where stock plays only its first note */
    uint8_t notes[A4V_NOTES];
    uint8_t velocities[A4V_NOTES];
    uint8_t fresh;              /* a bit per voice whose report-only engine is called with A4V_START,
                                   A4V_TRIGLESS or A4V_TAKEN in this block, the later voices' too */
    uint8_t quiet;              /* 1: no note is held on the voice and its amp is shut */
    uint32_t step1, step2;      /* OSC1's and OSC2's pitch as a 32-bit phase step at 48 kHz: tune,
                                   bend, slide, vibrato and the modulations are in */
    const uint16_t *words;      /* the voice's parameter words, 8.8, locks and modulations in:
                                   A4V_WORD(p, param) */
};
/* a parameter's word, as VOICE_WORD (ui.h) numbers them */
#define A4V_WORD(p, param) ((p)->words[4 * (param)])

/* a4v_engine.flags */
#define A4V_REPORT 1            /* report-only: called every block, sounding or not, with out 0 */
#define A4V_ALWAYS 2            /* rendered with the amp closed too (else a voice that cannot be
                                   heard is not called) */

struct a4v_engine {
    uint32_t id;                /* __pool_a4v_engine_ids */
    uint16_t abi;               /* A4V_ABI */
    uint16_t flags;
    const char *name;
    /* out: 32 samples to write, full scale +-0x7fffffff, as the noise's own. The EMAC is free to use (MACSR 0x20 at
     * each call). out is 0 on a report-only engine and on A4V_LEFT. */
    void (*render)(const struct a4v_play *p, int32_t *out);
};

/* A picker: the id of the engine voice runs in this block, or 0. words are the voices' parameter
 * words after locks and modulations (VOICE_WORD(words, param, voice)); the picker whose id wins may
 * write its own voice's, for instance the noise level. The voice's values of a mod's own parameters
 * come from core (core_param_values_voice, core_lock_value_voice, lock.h). */
typedef uint32_t (*a4v_picker_fn)(int voice, int track, uint16_t *words);

/* What each engine cost, by id, in DTIM0 ticks (88000 a block of 32 samples). Entry 0 counts the
 * blocks in which an engine owned a voice and was not called. For a memory dump: marker first. */
#define A4V_MARKER 0xa4f0c0de
struct a4v_meters {
    uint32_t marker;
    struct { uint32_t calls, ticks, max; } m[A4V_IDS];
};
extern volatile struct a4v_meters a4v_meter;

/* the engine that owns the voice in this block (0: none), for a mod's display */
extern volatile uint8_t a4v_owner[A4V_VOICES];

#endif
