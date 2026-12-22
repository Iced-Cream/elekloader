/* SPDX-License-Identifier: GPL-2.0-or-later
 * tests/test_core_ar2_old_locks.py: core-ar2's rows.c as it is, the rest of core as stubs, and go(): a
 * project of another layout with two mod lock rows in pattern 3, handed to a handler that takes one. */
#include "../../../mods/core-ar2/rows.c"

#define FIELD_KIT (in_ext ? 0x80000001u : 0x20000001u)  /* a kit field, code 44 here: 0..100; or in the kits' extension */
#define FIELD_SOUND 0x30000001u         /* a sound field, code 43 here */
#define PAT 3

volatile unsigned core_follow_flags, core_rows_lo = ~0u, core_rows_hi;
const unsigned core_store_ids[2] = {0x1234, 0};
static char entries[2];                 /* the two fields' core_param_locks entries: rows.c only passes them on */
#define KIT_P ((const struct core_lock_param *)&entries[0])
#define SOUND_P ((const struct core_lock_param *)&entries[1])

volatile unsigned char core_foreign;
int in_keep, in_poor, in_ext;           /* the test's: forget's keep, no memory, the kit field's home */
int out_took, out_ents_kept, out_ents_after, out_set, out_n43, out_n44, out_put, out_bad[8], out_late;
int out_steps[4];                       /* the handler's field on step 0, 5, 63 and its neighbour's lock */
int news, deletes;

static unsigned char heap[0x3000] __attribute__((aligned(4)));
static unsigned heap_n;
void *stub_new(unsigned n)
{
    void *p = heap + heap_n;
    if (in_poor || heap_n + n > sizeof heap)
        return 0;
    heap_n += (n + 3) & ~3;
    news++;
    return p;
}
void stub_delete(void *p) { deletes += p != 0; }

int core_lock_code(unsigned f) { return f == FIELD_KIT ? 44 : f == FIELD_SOUND ? 43 : 0; }
const struct core_lock_param *core_lock_by_code(unsigned c) { return c == 44 ? KIT_P : c == 43 ? SOUND_P : 0; }
unsigned core_lock_field(const struct core_lock_param *p) { return p == KIT_P ? FIELD_KIT : FIELD_SOUND; }
int core_lock_on_track(const struct core_lock_param *p, int track) { return (p == KIT_P) == (track == 12); }
int core_lock_min(const struct core_lock_param *p) { (void)p; return 0; }
int core_lock_max(const struct core_lock_param *p) { (void)p; return 100; }
int core_lock_shift(const struct core_lock_param *p) { (void)p; return 0; }
void core_steps_clear(unsigned a, unsigned b, int quiet) { (void)a; (void)b; (void)quiet; }

static int count(int code)
{
    struct ledger *l = led[PAT];
    int i, n = 0;
    for (i = 0; l && i < l->n; i++)
        n += l->e[i].code == code;
    return n;
}

static int at(int track, int step, int code)
{
    struct ledger *l = led[PAT];
    int i;
    for (i = 0; l && i < l->n; i++)
        if (l->e[i].code == code && l->e[i].addr == store_of(PAT) + TRACK_LOCKS * track + STEP_LOCKS * step)
            return l->e[i].value;
    return -1;
}

static short v[64], w[64];

/* a pattern emptied (stock's init), then read from the stored project again */
int in_loading, out_seeded, out_emptied, out_again;
void reload(void)
{
    unsigned fx = store_of(PAT) + TRACK_LOCKS * 12;
    struct ent seed[2] = {{.addr = fx, .code = 44, .value = 11}, {.addr = fx + STEP_LOCKS * 5, .code = 44, .value = 90}};
    int i;
    for (i = 0; i < ROW * ROWS; i++)
        ((volatile unsigned char *)stored_rows(PAT))[i] = 0xff;
    replace(fx, fx + STEPS_LOCKS, seed, 2);
    sync(PAT);
    out_seeded = count(44);
    core_rows_loading = in_loading;
    core_rows_clear(LIVE_PATTERNS + PATTERN_SIZE * PAT);
    core_rows_loading = 0;
    out_emptied = count(44);
    core_rows_load(store_of(PAT), stored_rows(PAT));
    out_again = count(44);
}

void go(void)
{
    void *pat = (void *)(LIVE_PATTERNS + PATTERN_SIZE * PAT);
    unsigned fx = store_of(PAT) + TRACK_LOCKS * 12;
    struct ent seed[4] = {
        {.addr = fx, .code = 42, .value = 7}, {.addr = fx, .code = 43, .value = 11},
        {.addr = fx + STEP_LOCKS * 5, .code = 43, .value = 120}, {.addr = fx + STEP_LOCKS * 63, .code = 43, .value = 0},
    };
    int poor = in_poor;
    if (in_loading >= 0) {
        reload();
        return;
    }
    in_poor = 0;
    replace(fx, fx + STEPS_LOCKS, seed, 4);
    out_late = core_pattern_old_locks(pat, 12, 43, v);          /* outside a handler's call */
    core_rows_forget(in_keep);
    out_ents_kept = core_rows_ents;
    out_took = core_rows_old_take(PAT);
    out_ents_after = core_rows_ents;
    out_n43 = core_pattern_old_locks(pat, 12, 43, v);
    out_n44 = core_pattern_old_locks(pat, 12, 44, w);
    out_bad[0] = core_pattern_old_locks((char *)pat + PATTERN_SIZE, 12, 43, w);
    out_bad[1] = core_pattern_old_locks(pat, 13, 43, w);
    out_bad[2] = core_pattern_old_locks(pat, 12, 41, w);
    out_bad[3] = core_pattern_locks_put(pat, 11, FIELD_KIT, v);
    out_bad[4] = core_pattern_locks_put(pat, 12, FIELD_SOUND, v);
    out_bad[5] = core_pattern_locks_put(pat, 12, 0x20000009u, v);
    in_poor = poor;
    out_put = core_pattern_locks_put(pat, 12, FIELD_KIT, v);
    if (out_put == 1)                   /* twice: the second replaces the first */
        out_put = core_pattern_locks_put(pat, 12, FIELD_KIT, v);
    in_poor = 0;
    out_set = core_rows_old_done();
    out_steps[0] = at(12, 0, 44);
    out_steps[1] = at(12, 5, 44);
    out_steps[2] = at(12, 63, 44);
    out_steps[3] = count(42) + count(43) + 100 * count(44);
    out_bad[6] = core_pattern_locks_put(pat, 12, FIELD_KIT, v);
    out_bad[7] = -1;
}
