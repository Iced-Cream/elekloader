/* SPDX-License-Identifier: GPL-2.0-or-later */
/* store-check: the smallest user of core-a4mk2's mod storage (core-a4mk2 0.1, the
 * Analog Four MKII; the Analog Rytm MKII's store-check with the A4's objects).
 *
 * mod.json declares a field in every scope, and elekloader gives each one a
 * symbol whose value is the field's descriptor. STORE CHECK in SETTINGS
 * writes a marker into every field of every item, through core_store_set:
 * the 6 tracks and the pattern of each of the 128 live patterns (the working
 * copy at the live project +0x10 is left out, as on the Rytm), the 4 sounds
 * of every live kit in both of the A4's kit arrays (the kits as edited, and
 * as last saved: a project save writes the second, and the edited copy of
 * the current kit), every sound of the pool, those kits, the four global
 * slots and the project. Seven columns at the top left of the screen, left
 * to right: pattern tracks, patterns, kit sounds, pool sounds, kits, globals,
 * project; each grows a pixel for every marker core_store_get no longer
 * reads back, up to 16. A 3x3 square at the right end of the same edge
 * changes each time the columns have all been counted.
 *
 * It also hears ev_project: to the right of the columns, a bar as long as the
 * number of project events so far (mod 16, two pixels each), and beside it a
 * dot when the last one was a load (none for CREATE NEW) and one dot for each
 * scope it dropped: global, track, pattern, project.
 *
 * From 1.1 (core-a4mk2 0.14; weak imports, so an older core shows nothing)
 * it reads the extension as store-check-ar2 1.4 does. From 1.2 that
 * readout sits right of the project events (x 64..124, y 47..57, under the
 * screen's top edge), so it covers no stock prompt: a bar two pixels for each item the core's last
 * scan saw naming no extension record (junk: garbage, or a paste from
 * another project), up to 26; the record handles the current kit and the
 * working pattern name, 12 bits each (most significant first, a 2-pixel
 * block a set bit), each followed by a mark when that handle is junk; the
 * last load's result as two blocks (left: records loaded; right: none, a
 * project with no extension or another's stamp; both: failed) and a block
 * when it found a bad sector; and at x 118..123 an eighth column for an
 * array, a byte blob and a wide field in the project's extension.
 *
 * From 1.4 (core-a4mk2 0.18, store-check-ar2 1.5's cold blobs): sc_cold
 * (the project's, 500,000 bytes: 1,000 data sectors) and sc_cold_g (32,000
 * bytes, 64 data sectors, in each global slot), kept only on the eMMC: 1,256
 * data sectors an area. STORE CHECK also picks a new salt, keeps it in
 * sc_salt (an ordinary project field) and writes a 64-byte salted marker at
 * the start of cold data sectors 0, 64, 128 .. 960 and 999 (SC_COLD_LAST) of
 * the project's blob and 0, 32 and 63 of each global slot's: 29 sectors.
 * COLD FILL writes the same salted marker into every data sector (project
 * 0..999, each global slot's 0..63: all 1,256), so every sector a full save
 * writes is not all zeros and the 29 checked ones still read back; when it
 * ends the square at x 125..127 flips. 1.3's handles readout is replaced by
 * (y counting up from the bottom row, so 63 is the top): a ninth column at
 * x 104..106 (y 54..63, growing down from the top row), the cold markers
 * that no longer read back (up to 10); a block at x 104..106, y 47..49, when
 * every one of them read as zeros (a project with no cold data: another
 * slot's, stock's); core_ext_cold_copied as 12 bits at x 64..99, y 47..49,
 * and core_ext_cold_ms as 16 bits at x 64..95, y 51..53 (most significant
 * first, a set bit a block); at x 108..115, y 55..57, the last cold load as
 * two blocks (as the extension's, y 47..49) and at x 113..115, y 51..53, a
 * bad cold sector. The junk bar now stops at 20 (x 103), clear of the cold
 * column and the cold load's blocks. COLD CLEAR zeroes the cold areas of
 * slots 121-128 and the two working areas (core_ext_cold_clear 120..129),
 * for a test's cleanup (the UI waits while it runs); when it ends the square
 * at x 125..127 flips, and a block at x 61..63, y 61..63 shows that an area
 * could not be cleared. A bar at x 56..59, y 48..63 shows that the core
 * dropped an extension write (core_ext_dropped, as store-check-ar2 1.3's).
 */
#include "analog-four-mk2/store.h"

typedef void (*fillrect_t)(void *bmp, int x0, int y0, int x1, int y1, int colour);
#define FILLRECT ((fillrect_t)FILLRECT_AT)

#define LIVE 0x40653c4c                  /* the live project */
#define LIVE_PAT(p) ((void *)(LIVE + 0x10 + 0x16fda * (p)))   /* 1..128: the patterns */
/* kits 0..127 as edited, 128..255 as saved */
#define LIVE_KIT(k) ((unsigned char *)(LIVE + 0xb95cea + 0x960 * ((k) & 127) + ((k) >> 7) * 0x4b000))
#define LIVE_KIT_SOUND(k, s) ((void *)(LIVE_KIT(k) + 0x1c + 0x152 * (s)))
#define LIVE_POOL(i) ((void *)(LIVE + 0xc4bd4e + 0x152 * (i)))

STORE_FIELD(sc_track);
STORE_FIELD(sc_pattern);
STORE_FIELD(sc_sound);
STORE_FIELD(sc_kit_a);
STORE_FIELD(sc_kit_b);
STORE_FIELD(sc_global_a);
STORE_FIELD(sc_global_b);
STORE_FIELD(sc_project_a);
STORE_FIELD(sc_project_b);
/* (1.2) in the project's extension record: an array, a byte blob and a
 * field past bit 65536 (core-a4mk2 0.14's core_ext_fields) */
STORE_FIELD(sc_array);
STORE_FIELD(sc_blob);
STORE_FIELD(sc_wide);
#define SC_ARRAY_N 300
#define SC_BLOB_N 1000
/* (1.4) cold blobs and the salt their markers use */
STORE_FIELD(sc_salt);
STORE_FIELD(sc_cold);
STORE_FIELD(sc_cold_g);
#define SC_COLD_LAST 999                /* the project blob's last data sector */
#define SC_COLD_PAY 500                 /* a cold data sector's bytes */
#define SC_COLD_RUN 64                  /* a marker's bytes */
extern volatile unsigned core_ext_cold_bad, core_ext_cold_last, core_ext_cold_copied, core_ext_cold_ms;
extern int core_ext_cold_clear(unsigned a);
extern void sc_label2(void);
extern void sc_label3(void);
static volatile unsigned sc_cold_zero, sc_cold_last, sc_cold_badsec, sc_copied, sc_ms, sc_clear_fail;

extern void core_additem(void *menu, const void *row);
extern void sc_label(void);

static volatile unsigned sc_ticks;
static int walk(int col, int mode);
/* (1.1) core-a4mk2 0.14's stats, weak imports: 0 on an older core */
extern volatile unsigned core_ext_junk, core_ext_bad, core_ext_last;
/* (1.4) the core's count of extension writes it had to drop (weak) */
extern volatile unsigned core_ext_dropped;
static volatile unsigned char sc_lost;
volatile unsigned sc_proj_n, sc_proj_how, sc_proj_dropped;

void sc_project(int how, unsigned dropped)
{
    sc_proj_how = how;
    sc_proj_dropped = dropped;
    sc_proj_n++;
}


/* a marker for item n of a field, cut to the field's width, never 0 */
static unsigned mark(unsigned field, unsigned n)
{
    unsigned w = STORE_BITS(field), v = (n + 1) * 2654435761u ^ field;
    v = w < 32 ? v & ((1u << w) - 1) : v;
    return v ? v : 1;
}

/* mode 0 writes the markers, mode 1 counts the ones that read back wrong */
static int one(unsigned field, void *item, int index, unsigned n, int mode)
{
    if (mode == 0) {
        core_store_set(field, item, index, mark(field, n));
        return 0;
    }
    return core_store_get(field, item, index) != mark(field, n);
}

/* (1.2) the extension column: the array's elements, the blob's bytes and
 * the wide field, written (mode 0) or counted (mode 1) */
static int extension(int mode)
{
    unsigned char buf[64];
    unsigned e, i, k, v;
    int bad = 0;
    for (e = 0; e < SC_ARRAY_N; e++) {
        v = mark(STORE(sc_array), 3000 + e);
        if (mode == 0)
            core_store_set_at(STORE(sc_array), 0, 0, e, v);
        else
            bad += core_store_get_at(STORE(sc_array), 0, 0, e) != v;
    }
    for (i = 0; i < SC_BLOB_N; i += k) {
        k = SC_BLOB_N - i < sizeof buf ? SC_BLOB_N - i : sizeof buf;
        if (mode == 0) {
            for (e = 0; e < k; e++)
                buf[e] = (unsigned char)((i + e) * 13 + 7);
            core_store_write(STORE(sc_blob), 0, 0, buf, i, k);
        } else {
            if (core_store_read(STORE(sc_blob), 0, 0, buf, i, k) != (int)k)
                bad += k;
            else
                for (e = 0; e < k; e++)
                    bad += buf[e] != (unsigned char)((i + e) * 13 + 7);
        }
    }
    bad += one(STORE(sc_wide), 0, 0, 0, mode);
    return bad;
}

/* (1.4) marker byte j of cold sector sec (g: 0 the project's blob, 1..4
 * global slot g-1's) under salt: never all zero */
static unsigned char cold_byte(unsigned salt, unsigned g, unsigned sec, unsigned j)
{
    unsigned v = (salt ^ (g << 28) ^ (sec << 12) ^ j) * 2654435761u;
    v ^= v >> 15;
    return j == 0 ? (unsigned char)(v | 1) : (unsigned char)(v >> 8);
}

/* (1.4) one cold marker written (mode 0) or checked (mode 1): 1 when it
 * does not read back; *zero cleared when it read as anything but zeros */
static int cold_one(unsigned field, int index, unsigned g, unsigned sec, unsigned salt, int mode, int *zero)
{
    unsigned char buf[SC_COLD_RUN];
    unsigned j, bad = 0;
    if (mode == 0) {
        for (j = 0; j < SC_COLD_RUN; j++)
            buf[j] = cold_byte(salt, g, sec, j);
        return core_store_write(field, 0, index, buf, sec * SC_COLD_PAY, SC_COLD_RUN) != SC_COLD_RUN;
    }
    if (core_store_read(field, 0, index, buf, sec * SC_COLD_PAY, SC_COLD_RUN) != SC_COLD_RUN) {
        *zero = 0;
        return 1;
    }
    for (j = 0; j < SC_COLD_RUN; j++) {
        if (buf[j])
            *zero = 0;
        bad |= buf[j] != cold_byte(salt, g, sec, j);
    }
    return bad != 0;
}

/* (1.4) the cold column: the project blob's 17 markers and the globals' 12,
 * written (mode 0) or counted (mode 1) under the project's salt */
static int cold(int mode)
{
    static const unsigned short gsec[3] = {0, 32, 63};
    unsigned salt = core_store_get(STORE(sc_salt), 0, 0), s;
    int bad = 0, zero = 1, g;
    for (s = 0; s <= SC_COLD_LAST; s = s == 960 ? SC_COLD_LAST : s + 64) {
        bad += cold_one(STORE(sc_cold), 0, 0, s, salt, mode, &zero);
        if (s == SC_COLD_LAST)
            break;
    }
    for (g = 0; g < 4; g++)
        for (s = 0; s < 3; s++)
            bad += cold_one(STORE(sc_cold_g), g, g + 1, gsec[s], salt, mode, &zero);
    if (mode)
        sc_cold_zero = zero;
    return bad;
}

static int walk(int col, int mode)
{
    int a, b, bad = 0;
    switch (col) {
    case 8:
        return cold(mode);
    case 7:
        return extension(mode);
    case 0:
        for (a = 1; a < 129; a++)
            for (b = 0; b < 6; b++)
                bad += one(STORE(sc_track), LIVE_PAT(a), b, 6 * a + b, mode);
        break;
    case 1:
        for (a = 1; a < 129; a++)
            bad += one(STORE(sc_pattern), LIVE_PAT(a), 0, a, mode);
        break;
    case 2:
        for (a = 0; a < 256; a++)
            for (b = 0; b < 4; b++)
                bad += one(STORE(sc_sound), LIVE_KIT_SOUND(a, b), 0, 4 * (a & 127) + b, mode);
        break;
    case 3:
        for (a = 0; a < 128; a++)
            bad += one(STORE(sc_sound), LIVE_POOL(a), 0, 2000 + a, mode);
        break;
    case 4:
        for (a = 0; a < 256; a++) {
            bad += one(STORE(sc_kit_a), LIVE_KIT(a), 0, a & 127, mode);
            bad += one(STORE(sc_kit_b), LIVE_KIT(a), 0, a & 127, mode);
        }
        break;
    case 5:
        for (a = 0; a < 4; a++) {
            bad += one(STORE(sc_global_a), 0, a, a, mode);
            bad += one(STORE(sc_global_b), 0, a, a, mode);
        }
        break;
    default:
        bad += one(STORE(sc_project_a), 0, 0, 0, mode);
        bad += one(STORE(sc_project_b), 0, 0, 0, mode);
        break;
    }
    return bad;
}

static void sc_select(void)
{
    int col;
    /* (1.4) a new salt each time, never 0, so cold markers an earlier
     * STORE CHECK left (an older save's area) no longer read back */
    unsigned salt = (sc_ticks * 2654435761u) ^ (core_store_get(STORE(sc_salt), 0, 0) + 0x9e3779b9u);
    core_store_set(STORE(sc_salt), 0, 0, salt ? salt : 1);
    for (col = 0; col < 9; col++)
        walk(col, 0);
}

static volatile unsigned sc_rounds;

/* (1.4) COLD CLEAR: the cold areas of slots 121-128 (120..127) and both
 * working areas (128, 129) zeroed */
static void sc_cold_clear(void)
{
    unsigned a;
    int fail = 0;
    for (a = 120; a < 130; a++)
        fail |= core_ext_cold_clear(a) != 0;
    sc_clear_fail = fail;
    sc_rounds++;
}

/* (1.4) COLD FILL: the salted marker (cold_one, mode 0, the current
 * sc_salt) in every data sector: the project blob's 0..SC_COLD_LAST (g 0)
 * and the 64 of each global slot (g 1..4, index g-1) */
static void sc_cold_fill(void)
{
    unsigned salt = core_store_get(STORE(sc_salt), 0, 0), s;
    int g, zero;
    for (s = 0; s <= SC_COLD_LAST; s++)
        cold_one(STORE(sc_cold), 0, 0, s, salt, 0, &zero);
    for (g = 1; g <= 4; g++)
        for (s = 0; s < 64; s++)
            cold_one(STORE(sc_cold_g), g - 1, g, s, salt, 0, &zero);
    sc_rounds++;
}

static int sc_nothing(void)
{
    return 0;
}

static const void *const sc_row[4] = {
    (const void *)sc_label, (const void *)sc_select,
    (const void *)sc_nothing, (const void *)sc_nothing,
};

static const void *const sc_row3[4] = {
    (const void *)sc_label3, (const void *)sc_cold_fill,
    (const void *)sc_nothing, (const void *)sc_nothing,
};

static const void *const sc_row2[4] = {
    (const void *)sc_label2, (const void *)sc_cold_clear,
    (const void *)sc_nothing, (const void *)sc_nothing,
};

void sc_settings(void *menu)
{
    core_additem(menu, sc_row);
    core_additem(menu, sc_row3);
    core_additem(menu, sc_row2);
}

/* (1.3) the columns' counts and the readout, from the last walk of each:
 * the tick walks one column every fourth tick and the draw only shows what
 * it found, as store-check-ar2 does (walking every column each frame held
 * the CPU at 100% on a unit once its fields were in the extension) */
static volatile unsigned char sc_bad[9];
static volatile unsigned sc_junk, sc_last, sc_bad_sectors;

void sc_tick(void *ctrl)
{
    static int col, redraw;
    int bad;
    if ((++sc_ticks & 3) != 0)
        return;
    /* a column every fourth tick: all nine in 36 ticks */
    bad = walk(col, 1);
    if (bad > 16)
        bad = 16;
    if (sc_bad[col] != bad) {
        sc_bad[col] = bad;
        redraw = 1;
    }
    if (col == 8) {
        sc_lost = core_ext_dropped != 0;
        sc_junk = core_ext_junk;
        sc_last = core_ext_last;
        sc_bad_sectors = core_ext_bad;
        sc_cold_last = core_ext_cold_last;
        sc_cold_badsec = core_ext_cold_bad;
        sc_copied = core_ext_cold_copied;
        sc_ms = core_ext_cold_ms;
        sc_rounds++;
        redraw = 1;
    }
    col = col == 8 ? 0 : col + 1;
    /* the screen is redrawn only when something it shows has changed (and
     * once a round, for the blinking square) */
    if (redraw) {
        *((volatile unsigned char *)ctrl + 0x20) = 1;
        redraw = 0;
    }
}

void sc_draw(void *bmp, void *ctrl)
{
    int col, bad;
    (void)ctrl;
    FILLRECT(bmp, 0, 47, 60, 63, 0);
    for (col = 0; col < 7; col++) {
        bad = sc_bad[col];
        if (bad)
            FILLRECT(bmp, 8 * col, 64 - bad, 8 * col + 5, 63, 1);
    }
    if (sc_lost)                         /* (1.4) the core dropped writes */
        FILLRECT(bmp, 56, 48, 59, 63, 1);
    FILLRECT(bmp, 61, 61, 63, 63, sc_clear_fail != 0);  /* (1.4) COLD CLEAR failed */
    FILLRECT(bmp, 64, 47, 100, 63, 0);
    if (sc_proj_n & 15)
        FILLRECT(bmp, 64, 62, 64 + 2 * (sc_proj_n & 15) - 1, 63, 1);
    if (sc_proj_how == CORE_PROJECT_LOADED)
        FILLRECT(bmp, 64, 58, 65, 59, 1);
    for (col = 0; col < 4; col++)
        if (sc_proj_dropped & STORE_DROPPED(col ? STORE_TRACK + col - 1 : STORE_GLOBAL))
            FILLRECT(bmp, 68 + 4 * col, 58, 69 + 4 * col, 59, 1);
    FILLRECT(bmp, 125, 61, 127, 63, sc_rounds & 1);
    /* the extension readout beside the project events (y counts up from
     * the bottom row, as the columns' does): the junk bar (y 55..56), at
     * x 108..115 the last load (y 47..49) and a bad sector (y 51..53), and
     * the extension column at x 118..123 */
    FILLRECT(bmp, 64, 47, 124, 57, 0);
    FILLRECT(bmp, 101, 58, 124, 63, 0);
    bad = sc_junk > 20 ? 20 : (int)sc_junk;
    if (bad)
        FILLRECT(bmp, 64, 55, 63 + 2 * bad, 56, 1);
    /* (1.4) in place of 1.3's handles: the sectors the last cold save
     * copied (y 47..49, 12 bits) and its time in ms (y 51..53, 16 bits) */
    for (col = 0; col < 12; col++)
        if ((sc_copied > 4095 ? 4095 : sc_copied) >> (11 - col) & 1)
            FILLRECT(bmp, 64 + 3 * col, 47, 65 + 3 * col, 49, 1);
    for (col = 0; col < 16; col++)
        if ((sc_ms > 65535 ? 65535 : sc_ms) >> (15 - col) & 1)
            FILLRECT(bmp, 64 + 2 * col, 51, 65 + 2 * col, 53, 1);
    /* (1.4) the cold column, its all-zeros block, the last cold load and a
     * bad cold sector */
    bad = sc_bad[8] > 10 ? 10 : sc_bad[8];
    if (bad)
        FILLRECT(bmp, 104, 64 - bad, 106, 63, 1);
    if (sc_cold_zero)
        FILLRECT(bmp, 104, 47, 106, 49, 1);
    if (sc_cold_last == 1 || sc_cold_last == 3)
        FILLRECT(bmp, 108, 55, 110, 57, 1);
    if (sc_cold_last == 2 || sc_cold_last == 3)
        FILLRECT(bmp, 113, 55, 115, 57, 1);
    if (sc_cold_badsec)
        FILLRECT(bmp, 113, 51, 115, 53, 1);
    if (sc_last == 1 || sc_last == 3)
        FILLRECT(bmp, 108, 47, 110, 49, 1);
    if (sc_last == 2 || sc_last == 3)
        FILLRECT(bmp, 113, 47, 115, 49, 1);
    if (sc_bad_sectors)
        FILLRECT(bmp, 108, 51, 110, 53, 1);
    if (sc_bad[7])
        FILLRECT(bmp, 118, 64 - sc_bad[7], 123, 63, 1);
}
