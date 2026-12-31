/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core-ar2's and core-a4mk2's extension (extio.c) across the guard (store.c's
 * core_store_guard) on a computer: a guarded load leaves no extension, and
 * the guard's lift (core_ext_unguard) starts it as the load would have
 * unguarded, so extension fields take writes again. tests/test_core_extio_guard.py
 * builds it once per core with -DCORE_HOST and the core's cflags, with
 * ext.c and cold.c, non-PIE: the firmware's RAM and the routines extio.c
 * calls at fixed addresses (the eMMC driver, the mutex, the tasks) are
 * mapped at those addresses, each routine a jump to a fake here.
 * "ok NAME" or "FAIL NAME: why" for each scenario. */
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>

#include "extio.c"

/* ---- the fakes extio.c links to ---- */
unsigned char __ext_ram[1 << 20] __attribute__((aligned(16)));
const unsigned core_ext_fields[1];
char core_xh_sound[1], core_xh_kit[1], core_xh_pattern[1], core_x_id[1], core_x_count[1];
#ifndef CORE_A4
volatile unsigned core_follow_flags;
const ev_ext_t ev_ext[1];                   /* (core-ar2 0.37) no ev_ext handler */
#endif
unsigned core_store_stage_dropped;
static int guarded;
static unsigned st_id, st_count;            /* the stored project's stamp */

/* the live items' handles: a word at the item's start (0 but in part()) */
static int handles_in;
static int is_handle(unsigned field)
{
    return handles_in && (field == (unsigned)(unsigned long)core_xh_sound || field == (unsigned)(unsigned long)core_xh_kit
                          || field == (unsigned)(unsigned long)core_xh_pattern);
}

unsigned core_store_get(unsigned field, void *item, int index)
{
    unsigned h;
    (void)index;
    if (is_handle(field))
        return memcpy(&h, item, 4), h;
    return field == (unsigned)(unsigned long)core_x_id ? st_id : field == (unsigned)(unsigned long)core_x_count ? st_count : 0;
}

#ifndef CORE_A4
void core_store_handles(unsigned field, const unsigned char *item, unsigned step, int n, unsigned *out)
{
    for (; n--; item += step)
        *out++ = is_handle(field) ? core_store_get(field, (void *)item, 0) : 0;
}
#endif

void core_store_set(unsigned field, void *item, int index, unsigned value)
{
    (void)index;
    if (is_handle(field))
        memcpy(item, &value, 4);
    else if (field == (unsigned)(unsigned long)core_x_id)
        st_id = value;
    else if (field == (unsigned)(unsigned long)core_x_count)
        st_count = value;
}

int core_store_guarded(void) { return guarded; }
int core_store_field_in(unsigned field, void *item, unsigned a, unsigned n) { (void)field, (void)item, (void)a, (void)n; return 0; }
static int stage_kept, stage_lost;           /* the replays that kept the staged conversions, and that dropped them */
void core_store_stage_replay(int keep) { if (keep) stage_kept++; else stage_lost++; }
int core_store_stage_get(unsigned field, void *item, int index, unsigned *raw) { (void)field, (void)item, (void)index, (void)raw; return 0; }
void core_store_stored_handles(unsigned fs, unsigned fk, unsigned fp, void (*f)(int, unsigned)) { (void)fs, (void)fk, (void)fp, (void)f; }
static void *stage_forgot;
void core_store_stage_forget(void *item) { stage_forgot = item; }
#ifndef CORE_A4
unsigned core_store_image_word(const unsigned char *img, unsigned field) { (void)img, (void)field; return 0; }
void core_sample_unsync(void) {}
int core_track_copy_body(void *track) { (void)track; return 0; }
int core_track_paste_body(void *track, int undo) { (void)track, (void)undo; return 0; }
/* (core-ar2 0.39) the step fields' data gate (stepxio.c): only which handle it was last told of */
static unsigned stepx_told;
void core_stepx_stale(void) {}
void core_stepx_mark(const unsigned char *rec) { (void)rec; }
void core_stepx_check(const unsigned char *rec) { (void)rec; }
void core_stepx_handle(unsigned h) { stepx_told = h; }
void core_stepx_tick(void) {}
#endif

/* ---- the firmware's routines ---- */
#define SECTORS 4096
static unsigned sec_no[SECTORS], sec_n;
static unsigned char sec_data[SECTORS][EXT_SECTOR];
static int depth, bad_lock;

static unsigned char *sector(unsigned s, int make)
{
    unsigned i;
    for (i = 0; i < sec_n; i++)
        if (sec_no[i] == s)
            return sec_data[i];
    if (!make || sec_n == SECTORS)
        return 0;
    sec_no[sec_n] = s;
    memset(sec_data[sec_n], 0, EXT_SECTOR);
    return sec_data[sec_n++];
}

static int f_read(unsigned s, unsigned n, void *b)
{
    unsigned char *p = b, *d;
    for (; n >= EXT_SECTOR; n -= EXT_SECTOR, s++, p += EXT_SECTOR)
        if ((d = sector(s, 0)))
            memcpy(p, d, EXT_SECTOR);
        else
            memset(p, 0, EXT_SECTOR);
    return 0;
}

static int f_write(unsigned s, unsigned n, const void *b)
{
    const unsigned char *p = b;
    unsigned char *d;
    for (; n >= EXT_SECTOR; n -= EXT_SECTOR, s++, p += EXT_SECTOR) {
        if (!(d = sector(s, 1)))
            return -1;
        memcpy(d, p, EXT_SECTOR);
    }
    return 0;
}

static int f_lock(void *m) { (void)m; if (depth++) bad_lock = 1; return 0; }
static int f_try_lock(void *m) { (void)m; if (depth) return 0; depth = 1; return 1; }
static void f_unlock(void *m) { (void)m; if (--depth) bad_lock = 1; }
static int f_none(void) { return 0; }

static void jump(unsigned long at, void *to)
{
    unsigned char *p = (unsigned char *)at;
    unsigned long t = (unsigned long)to;
    p[0] = 0x48, p[1] = 0xb8;                  /* movabs rax, to */
    memcpy(p + 2, &t, 8);
    p[10] = 0xff, p[11] = 0xe0;                /* jmp rax */
}

static int map(void)
{
    void *a = mmap((void *)0x40000000ul, 0x0a000000ul, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    void *b = mmap((void *)0xfc070000ul, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE,
                   -1, 0);
    if (a != (void *)0x40000000ul || b != (void *)0xfc070000ul)
        return 0;
    jump((unsigned long)DRV_READ, (void *)f_read);
    jump((unsigned long)DRV_WRITE, (void *)f_write);
    jump((unsigned long)MUTEX_LOCK, (void *)f_lock);
    jump((unsigned long)MUTEX_UNLOCK, (void *)f_unlock);
    jump((unsigned long)TASK_CREATE, (void *)f_none);
    jump((unsigned long)TASK_START, (void *)f_none);
    jump((unsigned long)EVENT_WAIT, (void *)f_none);
    jump((unsigned long)EVENT_SET, (void *)f_none);
#ifdef TRY_LOCK
    jump((unsigned long)TRY_LOCK, (void *)f_try_lock);
#endif
#ifdef DRV_TRIM
    jump((unsigned long)DRV_TRIM, (void *)f_none);
#endif
    (void)f_try_lock;
    BOOT_STATE = -1;
    return 1;
}

/* ---- the scenarios ---- */
/* one project record of 8 bytes, in 4 sectors; the field its first byte */
#define FIELD ((unsigned)SC_XPROJECT << 28 | 8u << 22)
static int fails;

static void check(const char *name, int ok, const char *why)
{
    if (ok)
        printf("ok %s\n", name);
    else {
        printf("FAIL %s: %s\n", name, why);
        fails++;
    }
}

static void load(int guard, int slot)
{
    core_ext_load_begin();
    guarded = guard;
    core_ext_finish(0, slot);
}

/* store.c's core_store_guard(0): the guard off, the stored project's
 * store cleared where this layout can't read it (keep: the stamp stays) */
static void lift(int keep, int slot)
{
    guarded = 0;
    if (!keep)
        st_id = st_count = 0;
    core_ext_unguard(0, slot);
}

#ifdef CORE_A4
#define ext_new() core_ext_new()
#else
#define ext_new() core_ext_new(0)
#endif
#define FIELD2 (FIELD | 8)                  /* the record's second byte */
#define KIT_FIELD ((unsigned)SC_XKIT << 28 | 8u << 22)

/* a guarded load in which an ev_store_adopt handler sets fields */
static void load_adopts(int slot)
{
    core_ext_load_begin();
    core_ext_set(FIELD, 0, 0, 0x41);
    core_ext_set(FIELD2, 0, 0, 0x16);
    guarded = 1;
    stage_kept = stage_lost = 0;
    core_ext_finish(0, slot);
}

/* what a guarded load's handlers wrote reaches the records when the
 * guard is lifted, and nothing else does */
static void adopted(void)
{
    static unsigned char item[2];
    unsigned i, n;
    load_adopts(8);
    check("adopt-guarded-none", core_ext_get(FIELD, 0, 0) == 0, "no extension while the guard is on");
    check("adopt-stage-held", !stage_lost && !stage_kept, "the staged conversions wait for the lift");
    lift(0, 8);
    check("adopt-lift-keeps", core_ext_get(FIELD, 0, 0) == 0x41 && core_ext_get(FIELD2, 0, 0) == 0x16,
          "lifted: the fields the load wrote are in the records");
    check("adopt-stage-kept", stage_kept == 1, "and the staged conversions are replayed once");
    core_ext_save(8);
    load(0, 8);
    check("adopt-saved", core_ext_get(FIELD, 0, 0) == 0x41, "saved and loaded again: still there");

    load_adopts(9);
    st_id = st_count = 0;
    load(0, 9);
    check("adopt-next-load-drops", core_ext_get(FIELD, 0, 0) == 0, "another load before the lift drops them");

    load_adopts(9);
    guarded = 0;
    core_ext_forget(0);
    ext_new();
    lift(1, 9);
    check("adopt-new-drops", core_ext_get(FIELD, 0, 0) == 0 && stage_lost == 1, "CREATE NEW before the lift drops them");

    core_ext_load_begin();
    core_ext_set(KIT_FIELD, item, 0, 1);
    core_ext_set(KIT_FIELD, item + 1, 0, 2);
    guarded = 1;
    core_ext_finish(0, 10);
    core_ext_forget(item);
    for (n = i = 0; i < log_n; i++)
        n += log_item[i] == item + 1 ? 1 : log_item[i] == item ? 16 : 0;
    check("adopt-item-loaded-alone", n == 1 && stage_forgot == item, "an item loaded alone drops its own entries only");
    core_ext_forget(0);
#ifdef CORE_A4
    load_adopts(11);
    core_ext_load_begin();
    core_ext_load_failed();
    lift(0, 11);
    check("adopt-failed-load-drops", core_ext_get(FIELD, 0, 0) == 0, "a load that failed before the lift drops them");
#endif
}

#ifndef CORE_A4
#define PAT(k) (LIVE_PATTERNS + LIVE_PATTERN_SIZE * (k))
#define KIT(s, k) (LIVE_KITS + ((s) ? LIVE_KITS_SAVED : 0) + LIVE_KIT_SIZE * (k))
#define KSND(s, k, t) (KIT(s, k) + LIVE_KIT_SOUNDS + LIVE_SOUND_SIZE * (t))
#define PFIELD ((unsigned)SC_XPATTERN << 28 | 8u << 22)
#define SFIELD ((unsigned)SC_XSOUND << 28 | 8u << 22)
static unsigned hd(void *item) { return core_store_get((unsigned)(unsigned long)core_xh_pattern, item, 0); }
static void copy_item(unsigned char *to, unsigned char *from) { memcpy(to, from, 4); }

/* core_ext_keep and core_ext_rx_done (moments.s calls it once stock's router
 * is back): the items a received dump replaces have their handles again */
static void ticks(int n) { while (n--) core_ext_tick(0); }
static void dump_kit(int k)                    /* store.c's load of a received kit: no handles */
{
    int t;
    memset(KIT(0, k), 0, 4);
    for (t = 0; t < 12; t++)
        memset(KSND(0, k, t), 0, 4);
}

static void keep(void)
{
    unsigned k, s[12], p, n;
    int t, ok;
    core_ext_layout[0] = 4u << 16 | 4, core_ext_layout[3] = 1u << 16 | 4;
    core_ext_layout[5] = 0x01010000u | 64;
    core_ext_relayout();
    handles_in = 1;
    load(0, 21);
    k = core_ext_handle(2, KIT(0, 7), 1);
    for (t = 0; t < 12; t++) {
        s[t] = core_ext_handle(1, KSND(0, 7, t), 1);
        core_ext_set(SFIELD, KSND(0, 7, t), 0, 30 + t);
    }
    copy_item(KIT(1, 7), KIT(0, 7));           /* SAVE KIT */
    p = core_ext_handle(5, PAT(3), 1);
    core_ext_set(PFIELD, PAT(3), 0, 0x35);
    copy_item(LIVE_PATTERN0, PAT(3));
    ticks(20);

    dump_kit(7);
    core_ext_rx_done();
    check("dump-alone", !hd(KIT(0, 7)) && !hd(KSND(0, 7, 4)), "a dump nobody vouched for leaves the item no handle");
    copy_item(KIT(0, 7), KIT(1, 7));
    for (t = 0; t < 12; t++)
        memcpy(KSND(0, 7, t), &s[t], 4);

    core_ext_keep(2, KIT(0, 7));
    dump_kit(7);
    core_ext_rx_done();
    for (ok = hd(KIT(0, 7)) == k && hd(KIT(1, 7)) == k, t = 0; t < 12; t++)
        ok &= hd(KSND(0, 7, t)) == s[t] && core_ext_get(SFIELD, KSND(0, 7, t), 0) == 30u + t;
    check("keep-kit", ok && !core_ext_rx_n, "a kept kit and its 12 sounds have their handles and values again");
    core_ext_rx_done();
    dump_kit(8);
    core_ext_rx_done();
    check("keep-once", !hd(KIT(0, 8)), "it holds for one message");

    /* the UI gives the kit a new handle, and a scan passes, before the router is back */
    core_ext_keep(2, KIT(0, 7));
    dump_kit(7);
    n = core_ext_handle(1, KSND(0, 7, 2), 1);
    X.scan_due = 1;
    ticks(6);
    core_ext_rx_done();
    ticks(20);
    check("keep-over-new", n && n != s[2] && hd(KSND(0, 7, 2)) == s[2] && core_ext_get(SFIELD, KSND(0, 7, 2), 0) == 32,
          "a handle given in between goes, the old one comes back");
    core_ext_save(21);
    check("keep-saved", hd(KSND(0, 7, 2)) == s[2] && core_ext_get(SFIELD, KSND(0, 7, 2), 0) == 32 &&
          core_ext_get(SFIELD, KSND(0, 7, 11), 0) == 41, "a save after it keeps the records");
    core_ext_set(SFIELD, KSND(0, 7, 2), 0, 77);
    check("keep-own", hd(KSND(0, 7, 2)) == s[2] && core_ext_get(SFIELD, KSND(0, 7, 2), 0) == 77, "and writes go into them");

    core_ext_keep(5, PAT(3));
    memset(PAT(3), 0, 4), memset(LIVE_PATTERN0, 0, 4);
    core_ext_rx_done();
    check("keep-pattern", hd(PAT(3)) == p && hd(LIVE_PATTERN0) == p && core_ext_get(PFIELD, PAT(3), 0) == 0x35 &&
          core_ext_shared(5, PAT(3)), "a kept pattern, and RELOAD PATTERN's copy of it, still sharing");
    ticks(20);
    check("keep-shared", core_ext_shared(5, PAT(3)) && !core_ext_shared(1, KSND(0, 7, 3)), "the next scan says who shares");

    core_ext_keep(5, PAT(3));
    memset(PAT(3), 0, 4);
    core_ext_load_begin();
    core_ext_rx_done();
    check("keep-not-loading", !hd(PAT(3)), "a project load in between: the handle was the old project's");
    guarded = 0;
    core_ext_finish(0, 22);
    handles_in = 0;
}

/* core_ext_part, core_ext_shared and core_ext_handle's make 2: an item keeps
 * its handle, and what else names it gets another */
static void part(void)
{
    unsigned h, n, m, used;
    core_ext_layout[0] = 4u << 16 | 4, core_ext_layout[3] = 1u << 16 | 4;
    core_ext_layout[5] = 0x01010000u | 64;
    core_ext_relayout();
    handles_in = 1;
    load(0, 20);
    check("part-none", !core_ext_part(5, PAT(3)) && !core_ext_shared(5, PAT(3)), "an item with no handle has nothing to part");
    h = core_ext_handle(5, PAT(3), 2);
    check("make2-gives", h && h == hd(PAT(3)), "make 2 gives a handle to an item with none");
    core_ext_set(PFIELD, PAT(3), 0, 0x21);
    copy_item(LIVE_PATTERN0, PAT(3));          /* the playing copy, and a paste */
    copy_item(PAT(9), PAT(3));
    scan_all();
    check("shared", core_ext_shared(5, PAT(3)) && core_ext_shared(5, LIVE_PATTERN0) && !core_ext_shared(5, PAT(4)),
          "the scan finds the handle named by three");
    check("make2-keeps", core_ext_handle(5, PAT(3), 2) == h, "make 2 leaves a shared handle as it is");
    stepx_told = 0;
    n = core_ext_part(5, PAT(3));
    check("part-step-data", n && stepx_told == n, "the step fields' gate is told of the others' new handle");
    check("part-pattern", n && n != h && hd(PAT(3)) == h && hd(LIVE_PATTERN0) == n && hd(PAT(9)) == n,
          "the item keeps its handle, the others get one between them");
    check("part-marks", !core_ext_shared(5, PAT(3)) && core_ext_shared(5, PAT(9)), "the marks follow at once");
    core_ext_set(PFIELD, PAT(3), 0, 0x22);
    check("part-values", hd(PAT(3)) == h && core_ext_get(PFIELD, PAT(3), 0) == 0x22 && core_ext_get(PFIELD, PAT(9), 0) == 0x21
          && core_ext_get(PFIELD, LIVE_PATTERN0, 0) == 0x21, "a write to the item goes in place, the others keep the old value");
    scan_all();
    check("part-scan", !core_ext_shared(5, PAT(3)) && core_ext_shared(5, PAT(9)), "the next scan says the same");
    check("part-again", !core_ext_part(5, PAT(3)) && hd(PAT(9)) == n, "nothing left to part");

    /* a scan under way has counted the old handles */
    copy_item(LIVE_PATTERN0, PAT(3));
    ext_mark_shared(&X, XS_PATTERN, h);
    phase = 0;
    for (m = 0; m < 8; m++)
        core_ext_tick(0);
    m = core_ext_part(5, PAT(3));
    core_ext_tick(0);
    check("part-mid-scan", m && !core_ext_shared(5, PAT(3)) && X.scanning, "the scan starts again");
    for (used = 0; used < 8; used++)
        core_ext_tick(0);
    check("part-mid-scan-end", !core_ext_shared(5, PAT(3)) && hd(LIVE_PATTERN0) == m, "and finds them apart");

    /* a scan under way, and nothing left to part: it still comes to its end */
    X.scan_due = 1;
    for (used = 0; used < 8; used++)
        core_ext_tick(0);
    m = core_ext_part(5, PAT(3));
    core_ext_tick(0);
    check("part-scan-goes-on", !m && X.scanning, "a part that finds nothing starts the scan again too");

    /* a job has the records: nothing is done, and the item is still shared */
    copy_item(LIVE_PATTERN0, PAT(3));
    ext_mark_shared(&X, XS_PATTERN, h);
    mutex[0] = CURRENT_TASK + 1;
    check("part-busy", !core_ext_part(5, PAT(3)) && hd(LIVE_PATTERN0) == h && core_ext_shared(5, PAT(3)),
          "while a job holds the mutex the call does nothing");
    mutex[0] = 0;

    /* the clipboard's copy of a pattern */
    {
        static unsigned board[8], rec[8];
        rec[0] = VT_PATTERN, rec[1] = h;
        board[1] = (unsigned)(unsigned long)rec;
        CLIPBOARD = (unsigned char *)board;
        n = core_ext_part(5, PAT(3));
        check("part-clipboard", n && rec[1] == n && hd(LIVE_PATTERN0) == n && hd(PAT(3)) == h, "the clipboard's copy too");
        CLIPBOARD = 0;
    }

    /* a kit and its saved copy; a sound in both, the pool and another kit */
    h = core_ext_handle(2, KIT(0, 5), 1);
    copy_item(KIT(1, 5), KIT(0, 5));
    n = core_ext_part(2, KIT(0, 5));
    check("part-kit", n && hd(KIT(0, 5)) == h && hd(KIT(1, 5)) == n, "the saved kit gets the other handle");
    h = core_ext_handle(1, KSND(0, 5, 11), 1);
    core_ext_set(SFIELD, KSND(0, 5, 11), 0, 7);
    copy_item(KSND(1, 5, 11), KSND(0, 5, 11));
    copy_item(KSND(0, 127, 0), KSND(0, 5, 11));
    copy_item(LIVE_POOL + LIVE_SOUND_SIZE * 127, KSND(0, 5, 11));
    n = core_ext_part(1, KSND(0, 5, 11));
    check("part-sound", n && hd(KSND(0, 5, 11)) == h && hd(KSND(1, 5, 11)) == n && hd(KSND(0, 127, 0)) == n
          && hd(LIVE_POOL + LIVE_SOUND_SIZE * 127) == n && core_ext_get(SFIELD, KSND(1, 5, 11), 0) == 7, "a sound's copies alike");
    handles_in = 0;
}
#endif

int main(void)
{
    unsigned id;
    if (!map()) {
        printf("FAIL map: the firmware's addresses are taken on this computer\n");
        return 1;
    }
    core_ext_boot_init();
    core_ext_layout[0] = 0, core_ext_layout[1] = 0, core_ext_layout[2] = 8, core_ext_layout[3] = 0;
    core_ext_layout[4] = 0x01010101u, core_ext_layout[5] = 0x01010000u | 4;
    core_ext_relayout();

    load(0, 5);
    core_ext_set(FIELD, 0, 0, 0x5a);
    check("unguarded-load-writes", core_ext_get(FIELD, 0, 0) == 0x5a && st_id, "a field set after an unguarded load reads back");

    load(1, 6);
    core_ext_set(FIELD, 0, 0, 0x33);
    check("guarded-load-drops", core_ext_get(FIELD, 0, 0) == 0, "a guarded load keeps no extension");

    guarded = 0;
    st_id = st_count = 0;
    core_ext_set(FIELD, 0, 0, 0x33);
    check("guard-off-alone-drops", core_ext_get(FIELD, 0, 0) == 0, "the guard off without the lift's start: still none");

    core_ext_unguard(0, 6);
    core_ext_set(FIELD, 0, 0, 0x44);
    check("lift-writes", core_ext_get(FIELD, 0, 0) == 0x44 && st_id, "after the lift a field set reads back, under a new stamp");

    id = st_id;
    core_ext_set(FIELD, 0, 0, 0x11);
    guarded = 1;                         /* the guard put on over a live extension (drive loader's NO) */
    lift(1, 6);
    check("lift-keeps-live", core_ext_get(FIELD, 0, 0) == 0x11 && st_id == id, "a live extension keeps its records");

    load(0, 7);
    core_ext_set(FIELD, 0, 0, 0x77);
    core_ext_save(7);
    load(1, 7);
    check("guarded-reload-none", core_ext_get(FIELD, 0, 0) == 0, "the slot's project loaded guarded: no extension");
    lift(1, 7);
    check("lift-loads-slot", core_ext_get(FIELD, 0, 0) == 0x77, "lifted with the slot's stamp: its saved records back");

    load(0, -1);                         /* a recall of the same project: its records kept */
    check("recall-keeps", core_ext_get(FIELD, 0, 0) == 0x77, "a load from elsewhere under the same stamp keeps the records");

    adopted();
#ifndef CORE_A4
    part();
    keep();
#endif
    check("lock-balanced", !bad_lock && !depth, "the mutex taken twice or released unheld");
    return fails ? 1 : 0;
}
