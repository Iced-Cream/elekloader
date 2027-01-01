/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* a4-digiosc 0.1 (mods/digiosc-a4mk2): digital oscillators in place of the
 * Analog Four MKII's noise, beside both analog oscillators.
 *
 * A sound picks one on knob D of the NOISE page (NOIS is stock's noise). The
 * page then shows the oscillator's knobs:
 *
 *     A B C   S&H, COL, FAD    stock's own values, 0..127, under its names
 *     D       the choice
 *     E       LEV              stock's: the level
 *     F..J    up to 5 values   a4-digiosc's, on ranges of the oscillator's
 *
 * An oscillator is an a4-voices engine (voices.h) and a struct dosc_osc in
 * the table dosc_oscs. In mod.json:
 *
 *     "pool_ids": {"a4v_engine_ids": 1},
 *     "contribute": [
 *       {"to": "a4v_engines", "order": 50, "data": "00000000",
 *        "relocs": [[0, "abs32", "sym:my_engine", 0]]},
 *       {"to": "dosc_oscs", "order": 50, "data": "00000000",
 *        "relocs": [[0, "abs32", "sym:my_osc", 0]]}],
 *     "requires": ["core", "a4-voices", "a4-digiosc"]
 *
 * and in C:
 *
 *     extern const char __pool_a4v_engine_ids[];
 *     const struct a4v_engine my_engine =
 *         {(uint32_t)__pool_a4v_engine_ids, A4V_ABI, 0, "MINE", my_render};
 *     const struct dosc_osc my_osc = {
 *         &my_engine, DOSC_PICK("MINE", "My Oscillator"),
 *         {DOSC_MAIN("SHP", "My Shape", 0), DOSC_MAIN("FLD", "My Fold", 0), DOSC_NONE},
 *         {DOSC_X("OCT", "My Octave", 0, -2, 2, 0, 0), DOSC_X("MOD", "My Mode", 0, 0, 3, 0, mode_text)}};
 *
 * No picker: a4-digiosc has one (order 60), so a mod that replaces the whole
 * voice goes before it. The choice is a sound field, so it follows sound
 * locks, and it can be p-locked. A report-only oscillator (A4V_REPORT) is
 * silent and has the page as any other. */
#ifndef ELEKLOADER_A4_DIGIOSC_H
#define ELEKLOADER_A4_DIGIOSC_H

#include <stdint.h>
#include "analog-four-mk2/pages.h"
#include "analog-four-mk2/voices.h"

#define DOSC_XS 5               /* the extra values, knobs F..J */

/* the main values' words for A4V_WORD(p, ...), 8.8, 0..0x7fff, locks and modulations in */
#define DOSC_WORD_SNH 102       /* knob A */
#define DOSC_WORD_COL 23        /* knob B */
#define DOSC_WORD_FAD 101       /* knob C */

/* one knob. text, when not 0, gives the text of a value, up to 7 characters,
 * in static storage; else it shows as a number. UI task. */
struct dosc_knob {
    struct core_knob_face face;
    int16_t min, max;
    const char *(*text)(int32_t value);
};

/* label: up to 4 characters, name: up to 32 (pages.h) */
#define DOSC_NONE {{0}, 0, 0, 0}                /* no such knob: its place is empty */
#define DOSC_PICK(label, name) {label, name, 0, 0, 0, 0, 0}
#define DOSC_MAIN(label, name, text) {{label, name, 0, 0, 0, 0, 0}, 0, 127, text}
/* An extra value: whole steps min..max (max - min at most 127), def a new
 * choice's. look is the stock id whose knob it looks like, 0 for a dial. It
 * is kept, p-locked, modulated and sent as 0..127, spread over min..max, so
 * an LFO or a CC spans a list of 4 as it spans a dial. */
#define DOSC_RAW(v, min, max) ((((v) - (min)) * 127 + ((max) - (min)) / 2) / ((max) - (min)))
#define DOSC_X(label, name, look, min, max, def, text) \
    {{label, name, look, 0, 0, 127 << 8, DOSC_RAW(def, min, max) << 8}, min, max, text}

struct dosc_osc {
    const struct a4v_engine *engine;
    struct core_knob_face pick;                 /* knob D's label and name while it is chosen */
    struct dosc_knob main[3];                   /* S&H, COL, FAD */
    struct dosc_knob x[DOSC_XS];
};

/* From render (not on A4V_LEFT): the voice's extra values, 8.8 on the
 * oscillator's own ranges, the sound's or its trig's locks with Param Slide
 * and every modulation in; 0 for a knob it does not have. They are not
 * smoothed: a turn or a CC steps. A whole step comes back within half a
 * step, so round a list's: (x[k] + 128) >> 8. Each call reads them again. */
void dosc_values(const struct a4v_play *p, int32_t x[DOSC_XS]);

/* The same for an engine that keeps the last values (a report-only one, which
 * sends what changed), at a cost that does not grow with the voices: one
 * voice a block reads, whatever engines ask. Call it on every call, A4V_LEFT
 * too. It answers
 *
 *     DOSC_READ   x has the voice's values of this block
 *     DOSC_KEPT   x is as it was: another voice's turn
 *     DOSC_LATE   x is as it was, and a note, a trigless trig or a taken
 *                 voice still waits for its own: they come in 1 to 3 blocks
 *                 (2 ms at most), when others started in the same block
 *
 * A note alone gets its values at once. With no note waiting, the voices take
 * turns, each every 4 blocks (2.7 ms); one that is quiet (p->quiet) does not
 * read, so a turn of a knob then comes with its next note. Late or not, a
 * trig's locks are in: they hold until the voice's next trig.
 *
 *     static int32_t x[A4V_VOICES][DOSC_XS];
 *     int got = dosc_read(p, x[p->voice]);
 */
#define DOSC_LATE (-1)
#define DOSC_KEPT 0
#define DOSC_READ 1
int dosc_read(const struct a4v_play *p, int32_t x[DOSC_XS]);

/* UI task. sound: a live sound item (core_current_sound_item(), moments.h).
 * The oscillator it picks, 0 for stock's noise or one this build lacks; and
 * its extra value k as stored, in whole steps, 0 for a knob it does not have. */
const struct dosc_osc *dosc_of_sound(void *sound);
int32_t dosc_sound_value(void *sound, int k);

/* The table dosc_watch: void f(int32_t track, uint32_t from, uint32_t to), in
 * the UI task at the tick after the current kit's sound on synth track 0..3
 * picks another oscillator, however it came (the knob, a kit or project
 * load, a paste, MIDI). from and to are engine ids, 0 for stock's noise.
 * P-locks and sound locks are the engine's to see (A4V_TAKEN, A4V_LEFT). */
typedef void (*dosc_watch_fn)(int32_t track, uint32_t from, uint32_t to);

#endif
