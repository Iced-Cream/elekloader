/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/smplist.c on the computer (test_core_ar2_smplist.py) */
#include <stdint.h>
#include <stdio.h>
static int closed, popped, downed;
static void list_close(void *list, int32_t yes) { (void)list; closed += yes ? 100 : 1; }
static void view_pop(void *view) { ((uint8_t *)view)[0x30] = 1; popped++; }
static void *popup(void) { return &downed; }
static void popup_down(void *p) { ++*(int *)p; }
#define LIST_CLOSE list_close
#define VIEW_POP view_pop
#define POPUP popup
#define POPUP_DOWN popup_down
#include "../mods/core-ar2/smplist.c"

static int mine, odd, asked_other;
static int first(int32_t id) { asked_other |= id != 41; return odd ? 2 : 0; }      /* only 1 counts */
static int second(int32_t id) { return id == 41 && mine; }
const core_knob_no_list_t core_knob_no_lists[] = {first, second, 0};

static _Alignas(4) uint8_t list[0xe0];
static int open;
void *core_view_of(uint32_t vt) { return open && vt == 0x401e7384u ? list : 0; }

int main(void)
{
    int bad = core_smpl_plain() != 0;
    odd = 1;
    bad |= (core_smpl_plain() != 0) << 1;
    mine = 1;
    bad |= (core_smpl_plain() != 1) << 2;
    odd = 0;
    bad |= (core_smpl_plain() != 1) << 3 | asked_other << 4;
    *(int32_t *)(list + 0xd8) = 3;
    bad |= (core_sample_list_close(3, 1) || closed) << 5;                       /* not open */
    open = 1;
    bad |= (core_sample_list_close(4, 1) || closed || popped) << 6;             /* another track's */
    bad |= (core_sample_list_close(3, 1) != 1 || closed != 1 || popped) << 7;   /* as NO */
    bad |= (core_sample_list_close(3, 0) != 1 || closed != 1 || popped != 1 || downed != 1) << 8;
    bad |= (core_sample_list_close(3, 0) || core_sample_list_close(3, 1) || closed != 1 || popped != 1) << 9;    /* leaving already */
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
