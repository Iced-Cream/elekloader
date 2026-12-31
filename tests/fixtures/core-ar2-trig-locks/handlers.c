/* SPDX-License-Identifier: GPL-2.0-or-later
 * tests/test_core_ar2_trig_locks.py: core-ar2's rows.c and seq.c as they are, the rest of core as stubs, and go():
 * the calls stock's clock, UI task and audio interrupt make around a few steps of the FX track, with out[] the
 * track's mod lock (core_lock_value) after each. */
#include "../../../mods/core-ar2/rows.c"

#define CODE 44
#define NOTE 0x380                              /* a note trig's flags; a lock trig has none of 0x180 */
#define FX 12
#define STATE (*(volatile int *)0x405c8c90)
#define RECORD (*(volatile unsigned *)0x42ac1704)
#define QUEUE ((volatile unsigned char *)0x800067a4)

volatile unsigned core_follow_flags, core_rows_lo = ~0u, core_rows_hi;
const unsigned core_store_ids[2] = {0x1234, 0};
const unsigned ev_seq_step[1], ev_seq_tick[1], ev_transport[1];
void core_seq_made(int track, unsigned out, unsigned locks);
void core_seq_fired(int track, int slot, const volatile unsigned char *clock);
void core_seq_take(int track, int slot, uint32_t flags);
void core_seq_exit(void);
void core_seq_live(int track, uint32_t with_trig);
volatile uint32_t core_block = 1000;
volatile unsigned char core_foreign;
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

int out[20], outs;
static void note(void) { out[outs++] = core_lock_value(FX, 1); }

#define SLOT(s) (0x42ac2aa0u + 0x414 * FX + 0x15c * (s))       /* where stock puts a trig's locks */
#define FIRST (0x42ac18f0u + 0x15c * FX)
#define LIVE (0x42ade3f0u + 0x15c * FX)
static unsigned char bytes[0x100];              /* the clock's per-track bytes, its %a3 inside */
static void fire(unsigned locks, int slot)      /* the clock's step, 0 for one without a trig */
{
    RECORD = locks != 0;
    if (locks)
        core_seq_made(FX, SLOT(slot), locks);
    core_seq_fired(FX, slot, bytes + 0xc0);
}

void go(void)
{
    unsigned s = store_of(1) + TRACK_LOCKS * FX;        /* pattern A01: 0 is the working one */
    struct ent seed[2] = {{.addr = s, .code = CODE, .value = 10}, {.addr = s + STEP_LOCKS, .code = CODE, .value = 20}};
    replace(s, s + STEPS_LOCKS, seed, 2);

    core_seq_made(FX, FIRST, s);                /* stopped: the UI task makes step 1 */
    note();                                     /* 0: nothing plays yet */
    QUEUE[FX] = 1;
    STATE = 1;
    fire(s + STEP_LOCKS, 1);                    /* PLAY's tick makes step 2 too */
    core_seq_exit();
    note();                                     /* 1: still nothing */
    core_seq_take(FX, 0, NOTE);
    note();                                     /* 2: step 1 sounds */
    fire(s + STEP_LOCKS * 2, 2);                /* at its boundary the clock makes step 3, which has no lock */
    note();                                     /* 3 */
    core_seq_take(FX, 1, NOTE);
    note();                                     /* 4: step 2 sounds */
    fire(0, 0);
    note();                                     /* 5 */
    core_seq_take(FX, 2, NOTE);
    note();                                     /* 6: step 3 sounds */
    core_seq_made(FX, LIVE, s + STEP_LOCKS);    /* a live play of the held step 2 */
    note();                                     /* 7: not taken yet */
    core_seq_live(FX, 0);
    note();                                     /* 8: it sounds */
    core_seq_live(FX, 0);
    note();                                     /* 9: a pad with no step held */
    fire(s + STEP_LOCKS, 1);
    core_seq_take(FX, 1, NOTE);
    core_seq_live(FX, 1 << FX);
    note();                                     /* 10: a pad in the block that took step 2's trig */
    core_lock_record(FX, CODE, 33);
    note();                                     /* 11: the knob turned */
    core_seq_made(FX, LIVE, s + STEP_LOCKS);    /* a held step's play that stays silent */
    core_block += 1000;
    core_seq_live(FX, 0);
    note();                                     /* 12: a later pad doesn't play its locks */
    fire(s + STEP_LOCKS, 1);                    /* a muted track's trig: dropped before the take */
    fire(s + STEP_LOCKS * 2, 1);
    core_seq_take(FX, 1, NOTE);
    note();                                     /* 13: the slot's next trig has its own */
    fire(s + STEP_LOCKS, 0);
    STATE = 0;
    core_seq_exit();                            /* STOP empties the queue */
    core_seq_made(FX, FIRST, s + STEP_LOCKS * 2);       /* another first step (a remap's), without a lock */
    core_seq_take(FX, 0, NOTE);
    note();                                     /* 14: that one, not the queued step 2 nor step 1 */

    fire(s + STEP_LOCKS, 1);
    core_seq_take(FX, 1, NOTE);
    fire(s + STEP_LOCKS * 2, 2);                /* a lock trig that doesn't lock it */
    core_seq_take(FX, 2, 0);
    note();                                     /* 15: step 2's stays */
    fire(s, 0);
    core_seq_take(FX, 0, 0);
    note();                                     /* 16: a lock trig that does */
    fire(s + STEP_LOCKS * 2, 1);
    core_seq_take(FX, 1, NOTE);
    note();                                     /* 17: the next note ends it */
    core_foreign = 1;
    fire(s, 0);
    core_seq_take(FX, 0, NOTE);
    note();                                     /* 18: another build's lock plays nothing */
}
