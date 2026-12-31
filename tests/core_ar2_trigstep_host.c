/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/seq.c's core_trig_step on the computer (test_core_ar2_trigstep.py): stock's RAM mapped where it is */
#define _GNU_SOURCE
#include <stdio.h>
#include <sys/mman.h>
/* seq.c's __asm__ volatile(...), the ColdFire's interrupt mask, left out */
#define volatile(...)
#define __asm__ (void)(sr = 0)
#include "../mods/core-ar2/seq.c"
#undef volatile
#undef __asm__

volatile uint32_t core_block;
const ev_seq_step_t ev_seq_step[1];
const ev_seq_tick_t ev_seq_tick[1];
const ev_transport_t ev_transport[1];
void core_rows_trig(int track, unsigned step, int keep) { (void)track, (void)step, (void)keep; }
void core_midi_irq_drain(void) {}

#define RAM 0x40280000u
#define RAM_END 0x42ad0000u

static uint8_t frame[0x100];    /* the clock's, %a3 at + 0xc0 */

/* the clock queues track 2's step, and the audio interrupt takes it: the pattern it is in */
static int pattern_of(int countdown, int step)
{
    struct core_trig_step ts;
    frame[0xc0 + CLOCK_FLAG] = (uint8_t)countdown;
    frame[0xc0 + CLOCK_STEP] = (uint8_t)step;
    core_seq_fired(2, 1, frame + 0xc0);
    core_seq_take(2, 1, 0);
    return core_trig_step(2, &ts) && ts.step == step ? ts.pattern : -1;
}

/* the audio interrupt takes a live play (a pad, a trig key) of a track */
static int known_after_live(int track, uint32_t with_trig)
{
    struct core_trig_step ts;
    core_seq_live(track, with_trig);
    return core_trig_step(2, &ts);
}

int main(void)
{
    int bad;
    if (mmap((void *)(uintptr_t)RAM, RAM_END - RAM, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0) != (void *)(uintptr_t)RAM) {
        printf("skipped: stock's addresses are in use here\n");
        return 0;
    }
    TRIG_RECORD = 1;
    PATTERN_NOW = 1;            /* pattern 2 plays, changed from pattern 1 */
    PATTERN_FLAGGED = 0;
    bad = pattern_of(-1, 5) != 1;               /* at rest: the pattern playing */
    bad |= (pattern_of(0, 6) != 1) << 1;
    bad |= (pattern_of(3, 7) != 0) << 2;        /* the track still counts down: the one before */
    bad |= (known_after_live(3, 0) != 1) << 3;  /* another track's pad leaves the trig's step */
    bad |= known_after_live(2, 0) << 4;         /* its own pad has none */
    bad |= (pattern_of(-1, 8) != 1) << 5;       /* its next trig has one again */
    bad |= known_after_live(2, 1 << 2) << 6;    /* a pad in the same block as a trig: the pad plays */
    printf(bad ? "FAIL %#x\n" : "ok\n", bad);
    return bad != 0;
}
