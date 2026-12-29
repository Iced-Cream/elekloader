/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/smplist.c on the computer (test_core_ar2_smplist.py) */
#include <stdio.h>
#include "../mods/core-ar2/smplist.c"

static int mine, odd, asked_other;
static int first(int32_t id) { asked_other |= id != 41; return odd ? 2 : 0; }      /* only 1 counts */
static int second(int32_t id) { return id == 41 && mine; }
const core_knob_no_list_t core_knob_no_lists[] = {first, second, 0};

int main(void)
{
    int bad = core_smpl_plain() != 0;
    odd = 1;
    bad |= (core_smpl_plain() != 0) << 1;
    mine = 1;
    bad |= (core_smpl_plain() != 1) << 2;
    odd = 0;
    bad |= (core_smpl_plain() != 1) << 3 | asked_other << 4;
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
