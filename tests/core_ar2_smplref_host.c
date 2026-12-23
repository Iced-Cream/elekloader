/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/smplref.c on the computer (test_core_ar2_smplref.py) */
#include <stdio.h>
#include <string.h>
#include "../mods/core-ar2/smplref.c"

static int asked;
static int never(const void *s) { (void)s; asked++; return 2; }        /* only 1 counts */
static int mine(const void *s) { return ((const uint8_t *)s)[104] == 50; }
const core_sound_no_sample_t core_sound_no_samples[] = {never, mine, 0};

static uint8_t sound[152];
static uintptr_t item(void *obj) { return ((void **)obj)[1] ? (uintptr_t)sound : 0; }
/* the vtable's slot is 40 bytes in, whatever a pointer's size here */
static struct { char pad[40]; uintptr_t (*item)(void *); } __attribute__((packed)) vt = {{0}, item};

int main(void)
{
    static const uint8_t empty[16] = {255, 255, 255, 255};
    uint8_t before[152];
    void *obj[2] = {&vt, sound}, *none[2] = {&vt, 0};
    int bad;
    memset(sound, 0x5a, sizeof sound);
    memcpy(before, sound, sizeof sound);
    bad = core_sample_ref_off(none) != 0 || asked;                  /* no sound */
    bad |= (core_sample_ref_off(obj) != 0 || memcmp(sound, before, 152)) << 1;     /* a sample machine: untouched */
    sound[104] = before[104] = 50;
    bad |= (core_sample_ref_off(obj) != 1) << 2;
    memcpy(before + 124, empty, 16);
    bad |= (memcmp(sound, before, 152) != 0) << 3;                  /* the 16 bytes, no others */
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
