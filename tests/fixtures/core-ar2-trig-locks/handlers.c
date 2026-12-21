/* SPDX-License-Identifier: GPL-2.0-or-later
 * tests/test_core_ar2_trig_locks.py: core-ar2's rows.c and seq.c as they are, the rest of core as stubs, and go():
 * the calls stock's clock, UI task and audio interrupt make around three steps of the FX track, with out[] the
 * track's mod lock (core_lock_value) after each. */
#include "../../../mods/core-ar2/rows.c"

#define CODE 44
#define FX 12
#define STATE (*(volatile int *)0x405c8c90)
#define RECORD (*(volatile unsigned *)0x42ac1704)
#define QUEUE ((volatile unsigned char *)0x800067a4)

volatile unsigned core_follow_flags, core_rows_lo = ~0u, core_rows_hi;
const unsigned core_store_ids[2] = {0x1234, 0};
const unsigned ev_seq_step[1], ev_seq_tick[1], ev_transport[1];
void core_seq_made(int track, unsigned locks);
void core_seq_fired(int track, int slot, const volatile unsigned char *clock);
void core_seq_take(int track, int slot);
void core_seq_exit(void);
void core_midi_irq_drain(void) {}

static unsigned char heap[0x3000] __attribute__((aligned(4)));
static unsigned heap_n;
void *stub_new(unsigned n)
{
    void *p = heap + heap_n;
    heap_n += (n + 3) & ~3;
    return p;
}
void stub_delete(void *p) { (void)p; }

int core_lock_code(unsigned f) { return f ? CODE : 0; }
const struct core_lock_param *core_lock_by_code(unsigned c) { (void)c; return 0; }
unsigned core_lock_field(const struct core_lock_param *p) { (void)p; return 0; }
int core_lock_on_track(const struct core_lock_param *p, int track) { (void)p; return track == FX; }
int core_lock_min(const struct core_lock_param *p) { (void)p; return 0; }
int core_lock_max(const struct core_lock_param *p) { (void)p; return 127; }
int core_lock_shift(const struct core_lock_param *p) { (void)p; return 0; }
void core_steps_clear(unsigned a, unsigned b, int quiet) { (void)a; (void)b; (void)quiet; }

int out[16], outs;
static void note(void) { out[outs++] = core_lock_value(FX, 1); }

static unsigned char bytes[0x100];              /* the clock's per-track bytes, its %a3 inside */
static void fire(unsigned locks, int slot, int trig)
{
    RECORD = trig;
    core_seq_made(FX, locks);
    core_seq_fired(FX, slot, bytes + 0xc0);
}

void go(void)
{
    unsigned s = store_of(1) + TRACK_LOCKS * FX;      /* pattern A01: 0 is the working one */
    struct ent seed[2] = {{.addr = s, .code = CODE, .value = 10}, {.addr = s + STEP_LOCKS, .code = CODE, .value = 20}};
    replace(s, s + STEPS_LOCKS, seed, 2);

    core_seq_made(FX, s);                       /* stopped: the UI task makes step 1 */
    note();                                     /* 0: nothing plays yet */
    QUEUE[FX] = 1;
    STATE = 1;
    fire(s + STEP_LOCKS, 1, 1);                 /* PLAY's tick makes step 2 too */
    core_seq_exit();
    note();                                     /* 1: still nothing */
    core_seq_take(FX, 0);
    note();                                     /* 2: step 1 sounds */
    fire(s + STEP_LOCKS * 2, 2, 1);             /* at its boundary the clock makes step 3, which has no lock */
    note();                                     /* 3 */
    core_seq_take(FX, 1);
    note();                                     /* 4: step 2 sounds */
    fire(s, 3, 0);                              /* a step whose condition failed */
    core_seq_take(FX, 3);                       /* so a pad's play in that slot: no step, the last trig's stay */
    note();                                     /* 5 */
    core_seq_take(FX, 2);
    note();                                     /* 6: step 3 sounds */
    fire(s + STEP_LOCKS, 0, 1);
    STATE = 0;
    core_seq_exit();                            /* STOP empties the queue */
    note();                                     /* 7 */
    core_seq_made(FX, s);                       /* the UI task makes a step and plays it, stopped */
    core_seq_take(FX, 0);
    note();                                     /* 8 */
}
