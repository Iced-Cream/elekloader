/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core_param_range of mods/core-ar2/looks.c on the computer: test_core_ar2_setrange.py cuts it out into
 * setrange_part.h and builds this with it */
#include <stdint.h>
#include <stdio.h>

#define STOCK_IDS 469
#define PARAM_SIZE 52
static unsigned char records[PARAM_SIZE * STOCK_IDS + 32];
#define PARAMS records

struct core_knob_look { int32_t first, last, look; const void *(*ui)(int32_t id); int32_t min, max; };
struct core_knob_face { const char *label, *name; int32_t look; const void *ui; int32_t min, max, def; };

static unsigned char mine[152], other[152];     /* a sound whose machine has faces, and one with stock's */
static unsigned char *current = other;          /* the selected track's */
static struct { unsigned char *sound; } set_mine = {mine}, set_other = {other}, set_none = {0};
static const struct core_knob_look *look_of(int32_t id) { (void)id; return 0; }
unsigned char *core_lock_sound(void *set) { return *(unsigned char **)set; }
static const struct core_knob_face *core_knob_face(int32_t id, void *sound)
{
    static const struct core_knob_face f = {"VAL1", 0, 0, 0, 0, 127 << 8, 0};
    return id == 39 && (sound ? sound : current) == mine ? &f : 0;
}

#include "setrange_part.h"

static int is(void *set, int32_t min, int32_t max)
{
    int32_t out[3];
    core_param_range(out, 39, set);
    return out[0] == min && out[1] == max;
}

int main(void)
{
    int32_t *r = (int32_t *)(PARAMS + 8 + PARAM_SIZE * 39);
    int bad;
    r[0] = 40 << 8;
    r[1] = 88 << 8;
    r[2] = 64 << 8;
    /* another track is selected: a write to the machine's sound takes the face's range, one to its own stock's */
    bad = !is(&set_mine, 0, 127 << 8);
    bad |= !is(&set_other, 40 << 8, 88 << 8) << 1;
    bad |= !is(0, 40 << 8, 88 << 8) << 2;
    /* the machine's track is selected: a stock track is still clamped to stock's range */
    current = mine;
    bad |= !is(&set_other, 40 << 8, 88 << 8) << 3;
    bad |= !is(0, 0, 127 << 8) << 4;
    bad |= !is(&set_none, 0, 127 << 8) << 5;    /* a set with no kit sound: the current track, as before */
    core_range_plain = 1;
    bad |= !is(&set_mine, 40 << 8, 88 << 8) << 6;
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
