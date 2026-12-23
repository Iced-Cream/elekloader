/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/flags.c on the computer: what stock reads as a knob's flags (test_core_ar2_flags.py) */
#include <stdio.h>
#include "../mods/core-ar2/flags.c"

#define LIST KNOWN
#define OTHER 0x600u                    /* a record's other bits: the list kinds */

static const struct core_knob_flag own = {560, 561, 0xffffffff}, stock = {41, 42, 0xffffffff};
const struct core_knob_flag *const core_knob_flags[] = {&own, &stock, 0};

static int mine, asked;                 /* the current track is on the machine; the calls */
static int first(int32_t id) { asked++; return id == 41 && mine; }
static int second(int32_t id) { return id == 67 && mine ? 2 : id == 560; }     /* only 1 counts */
const core_knob_no_list_t core_knob_no_lists[] = {first, second, 0};

static int bad;
static void is(const char *what, uint32_t got, uint32_t want)
{
    if (got != want)
        bad++, printf("FAIL %s: %#x, not %#x\n", what, (unsigned)got, (unsigned)want);
}

int main(void)
{
    is("a stock list knob, not on the machine", core_knob_flags_now(LIST | OTHER, 41), LIST | OTHER);
    mine = 1;
    is("on the machine: no list, the other bits kept", core_knob_flags_now(LIST | OTHER, 41), OTHER);
    is("another list knob", core_knob_flags_now(LIST | OTHER, 67), LIST | OTHER);
    asked = 0;
    is("a stock knob without a list, and a core_knob_flags entry on it", core_knob_flags_now(OTHER, 42), OTHER);
    is("... is not asked for", asked, 0);
    is("an own knob's list", core_knob_flags_now(0, 560), LIST);
    is("an own knob with no entry", core_knob_flags_now(0, 570), 0);
    if (!bad)
        printf("ok\n");
    return bad != 0;
}
