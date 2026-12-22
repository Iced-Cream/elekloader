/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: its menu rows.
 *   sound setup menu > GLIDE   TIME, TYPE, MODE (the sound's)
 *   TRACK menu > ARP           the track's arp in this pattern, with
 *                              ARP SETUP: its length and note offsets
 *   SETTINGS                   MIDI CHORD TEST, MIDI STEP TEST
 * A turn changes a row's value; YES does the same as a turn up, and wraps. */
#pragma GCC optimize("Os")                      /* 28 rows of small callbacks round shared code */
#include "midi.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/moments.h"
#include "analog-rytm-mk2/settings.h"

#define DRAW_TEXT ((void (*)(void *, const void *, int, int, int, int, int, const char *, ...))0x4007154c)
#define MENU_FONT ((const void *)0x4027aa28)
#define DIRTY(menu) ((void (*)(void *))0x40078580)((char *)(menu) + 0x38)

extern void core_additem(void *menu, const void *row);
extern void midi_test_select(void), midi_steps_select(void);

/* label.s: a row's label, std::string by table */
#define L(n) extern void midi_label_##n(void);
L(0) L(1) L(2) L(3) L(4) L(5) L(6) L(7) L(8) L(9) L(10) L(11) L(12) L(13) L(14) L(15)
#undef L

static void put(void *canvas, int x, int y, const char *s)
{
    DRAW_TEXT(canvas, MENU_FONT, x + 0x13, y + 2, 2, 0, 0, "%s", s);
}

static char *num(char *at, int v)
{
    if (v < 0) {
        *at++ = '-';
        v = -v;
    }
    if (v >= 100)
        *at++ = (char)('0' + v / 100);
    if (v >= 10)
        *at++ = (char)('0' + v / 10 % 10);
    *at++ = (char)('0' + v % 10);
    *at = 0;
    return at;
}

static void offset(char *at, int v)
{
    if (v > 0)
        *at++ = '+';
    num(at, v);
}

/* ---- values: a row's kind and number ---- */

enum { K_TIME, K_TYPE, K_GMODE, K_MODE, K_SPD, K_RNG, K_LEG, K_LEN, K_NO2, K_NO3, K_NO4, K_STEPS, K_OFF };

static const struct { int16_t lo, hi; } range[] = {
    {0, 127}, {0, 1}, {0, 1}, {0, ARP_MODES - 1}, {1, 96}, {1, 8}, {0, 1}, {0, 127},
    {-64, 63}, {-64, 63}, {-64, 63}, {1, 16}, {-64, 63},
};

static int arp_place(int *p, int *t)
{
    *p = core_current_pattern();
    *t = core_current_track();
    return (unsigned)*p < 128 && (unsigned)*t < TRACKS;
}

__attribute__((noinline)) static int get(int k, int i, int *v)
{
    struct arp_set a;
    int p, t;
    if (k <= K_GMODE) {
        void *s = core_current_sound_item();
        unsigned g;
        if (!s)
            return 0;
        g = glide_get(s);
        *v = (int)(k == K_TIME ? G_TIME(g) : k == K_TYPE ? G_TYPE(g) : G_MODE(g));
        return 1;
    }
    if (!arp_place(&p, &t))
        return 0;
    arp_read(p, t, &a);
    switch (k) {
    case K_MODE: *v = a.mode; break;
    case K_SPD: *v = a.spd; break;
    case K_RNG: *v = a.rng; break;
    case K_LEG: *v = a.leg; break;
    case K_LEN: *v = a.len; break;
    case K_STEPS: *v = a.steps; break;
    case K_OFF: *v = a.off[i]; break;
    default: *v = a.no[k - K_NO2];
    }
    return 1;
}

__attribute__((noinline)) static void set(int k, int i, int v)
{
    struct arp_set a;
    int p, t;
    if (k <= K_GMODE) {
        void *s = core_current_sound_item();
        unsigned g;
        if (!s)
            return;
        g = glide_get(s);
        g = k == K_TIME ? (g & ~127u) | (unsigned)v : k == K_TYPE ? (g & ~128u) | (unsigned)v << 7
                                                                 : (g & ~256u) | (unsigned)v << 8;
        glide_put(s, g);
        for (t = 0; t < TRACKS; t++)
            glide_refresh(t);
    } else {
        if (!arp_place(&p, &t))
            return;
        arp_read(p, t, &a);
        switch (k) {
        case K_MODE: a.mode = (uint8_t)v; break;
        case K_SPD: a.spd = (uint8_t)v; break;
        case K_RNG: a.rng = (uint8_t)v; break;
        case K_LEG: a.leg = (uint8_t)v; break;
        case K_LEN: a.len = (uint8_t)v; break;
        case K_STEPS: a.steps = (uint8_t)v; break;
        case K_OFF: a.off[i] = (int8_t)v; break;
        default: a.no[k - K_NO2] = (int8_t)v;
        }
        arp_write(p, t, &a);
    }
    core_project_edited();
}

__attribute__((noinline)) static void show(int k, int i, void *canvas, int x, int y)
{
    static const char *const modes[ARP_MODES] = {"OFF", "THR", "UP", "DWN", "CYC", "SHF", "RND", "PLY", "CYD"};
    char b[12], *e;
    int v;
    if (!get(k, i, &v)) {
        put(canvas, x, y, "-");
        return;
    }
    switch (k) {
    case K_TYPE:
        put(canvas, x, y, v ? "GLISS" : "PORTA");
        return;
    case K_GMODE:
        put(canvas, x, y, v ? "LEGATO" : "ALL");
        return;
    case K_MODE:
        put(canvas, x, y, modes[v]);
        return;
    case K_LEG:
        put(canvas, x, y, v ? "ON" : "OFF");
        return;
    case K_TIME:
        if (!v) {
            put(canvas, x, y, "OFF");
            return;
        }
        break;
    case K_LEN:                                 /* in 1/16 notes */
        if (v == LEN_INF) {
            put(canvas, x, y, "INF");
            return;
        }
        v = (int)(LEN_TABLE[v] / 27000u);       /* hundredths */
        e = num(b, v / 100);
        if (v % 100) {
            *e++ = '.';
            *e++ = (char)('0' + v % 100 / 10);
            if (v % 10)
                *e++ = (char)('0' + v % 10);
            *e = 0;
        }
        put(canvas, x, y, b);
        return;
    case K_NO2:
    case K_NO3:
    case K_NO4:
        if (!v) {
            put(canvas, x, y, "OFF");
            return;
        }
        offset(b, v);
        put(canvas, x, y, b);
        return;
    case K_OFF:
        offset(b, v);
        put(canvas, x, y, b);
        return;
    }
    num(b, v);
    put(canvas, x, y, b);
}

__attribute__((noinline)) static void move(int k, int i, void *menu, int by, int wrap)
{
    int v, n;
    if (by && get(k, i, &v)) {
        n = v + by;
        if (n > range[k].hi)
            n = wrap ? range[k].lo : range[k].hi;
        if (n < range[k].lo)
            n = range[k].lo;
        if (n != v)
            set(k, i, n);
    }
    DIRTY(menu);
}

/* a row's four callbacks (core_additem): nothing in them says which row, so
 * each has its own three */
#define ROW(name, k, i, label) \
    static void name##_press(void **f) { move(k, i, *f, 1, 1); } \
    static void name##_draw(void **f, void *row, void *c, int x, int y) { (void)f; (void)row; show(k, i, c, x, y); } \
    static int name##_turn(void **f, void *row, int32_t d) { (void)row; move(k, i, *f, d, 0); return 0; } \
    static const void *const name[4] = {(const void *)label, (const void *)name##_press, \
                                        (const void *)name##_draw, (const void *)name##_turn}

static void plain(void) {}
static int nothing(void) { return 0; }
#define OPENS(name, sub, label) \
    static void name##_press(void **f) { core_submenu_open(*f, &sub); } \
    static const void *const name[4] = {(const void *)label, (const void *)name##_press, \
                                        (const void *)plain, (const void *)nothing}

ROW(g_time, K_TIME, 0, midi_label_1);
ROW(g_type, K_TYPE, 0, midi_label_2);
ROW(g_mode, K_GMODE, 0, midi_label_3);
static const void *const glide_rows[] = {g_time, g_type, g_mode};
static struct core_submenu glide_menu = {"GLIDE", glide_rows, 3, 0, {0, 0, 0}};
OPENS(r_glide, glide_menu, midi_label_0);

ROW(a_steps, K_STEPS, 0, midi_label_5);
/* ARP SETUP's sixteen note offsets */
extern void midi_step_label_0(void), midi_step_label_1(void), midi_step_label_2(void), midi_step_label_3(void),
    midi_step_label_4(void), midi_step_label_5(void), midi_step_label_6(void), midi_step_label_7(void),
    midi_step_label_8(void), midi_step_label_9(void), midi_step_label_10(void), midi_step_label_11(void),
    midi_step_label_12(void), midi_step_label_13(void), midi_step_label_14(void), midi_step_label_15(void);
#define S(i) ROW(o_##i, K_OFF, i, midi_step_label_##i);
S(0) S(1) S(2) S(3) S(4) S(5) S(6) S(7) S(8) S(9) S(10) S(11) S(12) S(13) S(14) S(15)
#undef S
static const void *const setup_rows[] = {
    a_steps, o_0, o_1, o_2, o_3, o_4, o_5, o_6, o_7, o_8, o_9, o_10, o_11, o_12, o_13, o_14, o_15,
};
static struct core_submenu setup_menu = {"ARP SETUP", setup_rows, 17, 0, {0, 0, 0}};

ROW(a_mode, K_MODE, 0, midi_label_3);
ROW(a_spd, K_SPD, 0, midi_label_6);
ROW(a_rng, K_RNG, 0, midi_label_7);
ROW(a_leg, K_LEG, 0, midi_label_8);
ROW(a_len, K_LEN, 0, midi_label_9);
ROW(a_no2, K_NO2, 0, midi_label_10);
ROW(a_no3, K_NO3, 0, midi_label_11);
ROW(a_no4, K_NO4, 0, midi_label_12);
OPENS(a_setup, setup_menu, midi_label_13);
static const void *const arp_rows[] = {a_mode, a_spd, a_rng, a_leg, a_len, a_no2, a_no3, a_no4, a_setup};
static struct core_submenu arp_menu = {"ARP", arp_rows, 9, 0, {0, 0, 0}};
OPENS(r_arp, arp_menu, midi_label_4);

/* core_sound_rows and core_menu_rows makers: they add their row themselves */
void *midi_glide_row(void *menu)
{
    core_additem(menu, r_glide);
    return 0;
}

void *midi_arp_row(void *menu)
{
    core_additem(menu, r_arp);
    return 0;
}

static const void *const t_chord[4] = {(const void *)midi_label_14, (const void *)midi_test_select,
                                       (const void *)plain, (const void *)nothing};
static const void *const t_steps[4] = {(const void *)midi_label_15, (const void *)midi_steps_select,
                                       (const void *)plain, (const void *)nothing};

void midi_settings(void *menu)
{
    core_additem(menu, t_chord);
    core_additem(menu, t_steps);
}
