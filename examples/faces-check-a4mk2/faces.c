/* SPDX-License-Identifier: GPL-2.0-or-later */
/* faces-check: a test for core-a4mk2 0.18's knob faces, parameter guards and
 * SOUND SETUP value rows on the Analog Four MKII (OS 1.56). It adds a CHECK
 * MACH row to SOUND SETUP (FUNC + OSC1): OFF, ONE or TWO, kept in the sound
 * (a 2-bit field), so a kit, a copied track or a pool sound carries it. The
 * sound still plays stock's oscillators from the same words: only the knobs
 * of the OSC 1 and OSC 2 pages change.
 *
 *   knob     stock   ONE                         TWO (OSC 1 only)
 *   C  DET   0..127  DRV 10..20, default 12      COL 0..100, default 50
 *   D  TRK   0..1    MOD 0..3, "A".."D"          LEN 0..127, default 64
 *   E  LEV   0..127  stock's                     stock's
 *   F  WAV   0..7    DEC 0..127, default 64      stock's
 *   G  SUB   0..4    (empty)                     (empty)
 *   H  PW    0..127  PW 0..64, default 32        stock's
 *   J  PWM   0..127  stock's                     LCK, every set refused
 *
 * ONE's PW keeps the record's label, so destinations show stock's names for
 * it and ONE's for the others.
 *
 * fc_seen (magic FCHK) keeps, for the emulator, each synth track's choice and
 * its words of ids 42..49 as stored each UI tick, the refused sets and the
 * faces asked for a track other than the current one.
 */
#include "analog-four-mk2/moments.h"
#include "analog-four-mk2/pages.h"
#include "analog-four-mk2/store.h"
#include "analog-four-mk2/ui.h"

STORE_FIELD(fc_mach);

#define OSC1_DET 42
#define OSC1_PWM 49
#define OSC2_DET 55
#define OSC2_PWM 62
#define KNOBS 8                         /* DET TRK LEV WAV SUB PW SPD PWM */
#define V(n) ((n) << 8)
#define LOOK_DIAL 44                    /* OSC1 LEV */

enum { OFF, ONE, TWO, MACHS };

struct {
    uint32_t magic, ticks;
    uint8_t mach[4];
    uint16_t word[4][KNOBS];
    uint32_t refused, others;
} volatile fc_seen = {0x4643484b, 0, {0}, {{0}}, 0, 0};

static const struct core_knob_face one[KNOBS] = {
    {"DRV", "Check Drive", 0, 0, V(10), V(20), V(12)},
    {"MOD", "Check Mode", LOOK_DIAL, 0, V(0), V(3), V(0)},
    {0},
    {"DEC", "Check Decay", LOOK_DIAL, 0, V(0), V(127), V(64)},
    {0},
    {"PW", "Check Width", 0, 0, V(0), V(64), V(32)},
};
static const struct core_knob_face two[KNOBS] = {
    {"COL", "Check Colour", 0, 0, V(0), V(100), V(50)},
    {"LEN", "Check Length", LOOK_DIAL, 0, V(0), V(127), V(64)},
    {0}, {0}, {0}, {0}, {0},
    {"LCK", "Check Locked", 0, 0, 0, 0, 0},
};

static int mach_of(const void *sound)
{
    unsigned m = sound ? core_store_get(STORE(fc_mach), (void *)sound, 0) : OFF;
    return m < MACHS ? (int)m : OFF;
}

/* ---- faces ---- */

static const struct core_knob_face *face(int32_t id, void *sound)
{
    int m = mach_of(sound), osc2 = id >= OSC2_DET;
    const struct core_knob_face *f = m == ONE ? one : m == TWO && !osc2 ? two : 0;
    if (sound && sound != core_current_sound_item())
        fc_seen.others++;
    if (!f)
        return 0;
    f += id - (osc2 ? OSC2_DET : OSC1_DET);
    return f->label ? f : 0;
}

const struct core_knob_faces fc_faces1 = {OSC1_DET, OSC1_PWM, face};
const struct core_knob_faces fc_faces2 = {OSC2_DET, OSC2_PWM, face};

/* ONE's MOD shows a letter */
static int text(struct core_text *t)
{
    int v = t->value >> 8;
    if ((t->id != OSC1_DET + 1 && t->id != OSC2_DET + 1) || mach_of(core_current_sound_item()) != ONE)
        return CORE_TEXT_PASS;
    t->buf[0] = (char)('A' + (v < 0 ? 0 : v > 3 ? 3 : v));
    t->buf[1] = 0;
    return CORE_TEXT_DONE;
}

const struct core_param fc_params1 = {OSC1_DET, OSC1_PWM, 0, 0, text};
const struct core_param fc_params2 = {OSC2_DET, OSC2_PWM, 0, 0, text};

/* ---- empty knobs: the stock pages without SUB ---- */

#define PAGE_OSC1 6
#define PAGE_OSC2 8
static const struct core_page page1 = {PAGE_OSC1, "OSC 1 (P 1/2)", {40, 41, 42, 43, 44, 45, 0, 47, 48, 49}};
static const struct core_page page2 = {PAGE_OSC2, "OSC 2 (P 1/2)", {53, 54, 55, 56, 57, 58, 0, 60, 61, 62}};

static const struct core_page *info1(int32_t page)
{
    (void)page;
    return mach_of(core_current_sound_item()) != OFF ? &page1 : 0;
}

static const struct core_page *info2(int32_t page)
{
    (void)page;
    return mach_of(core_current_sound_item()) == ONE ? &page2 : 0;
}

const struct core_page_fn fc_page1 = {PAGE_OSC1, info1};
const struct core_page_fn fc_page2 = {PAGE_OSC2, info2};

/* ---- the guard: TWO's OSC1 PWM ---- */

int fc_guard(int32_t track, int32_t id, int32_t *stored)
{
    const uint8_t *kit = core_current_kit_item(), *s;
    if (id != OSC1_PWM || !kit)
        return 0;
    s = kit + 0x1c + 0x152 * track;
    if (mach_of(s) != TWO)
        return 0;
    *stored = *(const int16_t *)(s + 0x14 + 2 * 16);
    fc_seen.refused++;
    return 1;
}

/* ---- the SOUND SETUP row ---- */

static const char *row_text(const struct core_value_row *t)
{
    static const char *const names[MACHS] = {"OFF", "ONE", "TWO"};
    void *s = core_current_sound_item();
    (void)t;
    return s ? names[mach_of(s)] : 0;
}

static void row_set(int m)
{
    void *s = core_current_sound_item();
    if (!s)
        return;
    core_store_set(STORE(fc_mach), s, 0, (unsigned)m);
    core_project_edited();
}

static void row_step(const struct core_value_row *t, int32_t steps)
{
    int m = mach_of(core_current_sound_item()) + (steps > 0 ? 1 : -1);
    (void)t;
    if (m >= OFF && m < MACHS)
        row_set(m);
}

static void row_yes(const struct core_value_row *t)
{
    (void)t;
    row_set((mach_of(core_current_sound_item()) + 1) % MACHS);
}

static const struct core_value_row row = {"CHECK MACH", row_text, row_step, row_yes};

void fc_setup(void *menu)
{
    if (core_current_sound_item())
        core_sound_setup_value(menu, &row);
}

/* ---- for the emulator ---- */

void fc_tick(void *ctrl)
{
    const uint8_t *kit = core_current_kit_item();
    int t, k;
    (void)ctrl;
    fc_seen.ticks++;
    if (!kit)
        return;
    for (t = 0; t < 4; t++) {
        const uint8_t *s = kit + 0x1c + 0x152 * t;
        fc_seen.mach[t] = (uint8_t)mach_of(s);
        for (k = 0; k < KNOBS; k++)
            fc_seen.word[t][k] = *(const uint16_t *)(s + 0x14 + 2 * (2 + 2 * k));
    }
}
