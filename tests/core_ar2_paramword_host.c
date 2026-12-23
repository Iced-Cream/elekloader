/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/sound.c's core_param_set and core_param_word on the computer (test_core_ar2_paramword.py) */
#include <stdint.h>
#include <stdio.h>
static uint8_t app[0x1240 + 0x1c * 12 + 8];
static uintptr_t app_at;
static void set_value(void *model, int32_t id, int32_t v, int32_t a, int32_t b, int32_t out);
#define APP() app_at
#define SET_VALUE set_value
#include "../mods/core-ar2/sound.c"

/* stock's two places for a value: the buffer a set goes to, and the sound's word it reaches later */
static int32_t word[12][64], pending[12][64], flagged[12][64];

static int track_of(void *model) { return (int)(((uint8_t *)model - app - 0x1240) / 0x1c); }
static int32_t record_of(void *model, int32_t index) { (void)model; return index == 5 ? 0 : index == 6 ? -1 : index + 20; }
static int32_t get(void *model, int32_t id)
{
    int t = track_of(model);
    return flagged[t][id] ? pending[t][id] : word[t][id];
}
static void set_value(void *model, int32_t id, int32_t v, int32_t a, int32_t b, int32_t out)
{
    int t = track_of(model);
    (void)a, (void)b, (void)out;
    pending[t][id] = v;
    flagged[t][id] = 1;
}
static uint8_t vt[0x4c + sizeof(void *)];

int main(void)
{
    model_fn g = get, r = record_of;
    void *v = vt;
    int t, bad;
    __builtin_memcpy(vt + 0x28, &g, sizeof g);
    bad = core_param_word(0, 17) != -1;                                 /* no app yet */
    __builtin_memcpy(vt + 0x4c, &r, sizeof r);
    app_at = (uintptr_t)app;
    for (t = 0; t < 12; t++)
        __builtin_memcpy(app + 0x1240 + 0x1c * t, &v, sizeof v);
    word[3][37] = 0x4000;
    bad |= (core_param_word(3, 17) != 0x4000) << 1;                     /* nothing set: the word */
    bad |= (core_param_set(3, 17, 0x1580, 0) != 1 || word[3][37] != 0x4000) << 2;
    bad |= (core_param_word(3, 17) != 0x1580) << 3;                     /* set, not in the sound yet */
    bad |= (core_param_word(4, 17) != 0 || core_param_word(3, 18) != 0) << 4;
    core_param_set(3, 17, 0xff00, 0);
    bad |= (core_param_word(3, 17) != 0xff00) << 5;
    bad |= (core_param_word(3, 5) != -1 || core_param_word(3, 6) != -1 || core_param_set(3, 5, 1, 0)) << 6;
    bad |= (core_param_word(12, 17) != -1 || core_param_word(-1, 17) != -1 || core_param_word(3, 42) != -1) << 7;
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
