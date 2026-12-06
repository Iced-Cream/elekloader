/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core-ar2 (unreleased; the version is set when it goes upstream): sample
 * services (docs/ADAPTING.md, "Sample services (core-ar2, Analog Rytm
 * MKII)"; elekloader/sdk/include/analog-rytm-mk2/samples.h). Every address
 * is OS 1.74's; nothing of stock's code or tables is copied, core calls it
 * and reads its RAM.
 *
 *   - the span: the sample layer works out a voice's start and end frame
 *     each block with 0x4011bf44(STA, END, frames), called for voice 0 at
 *     0x4011c2a4 and for the others at 0x4011c84c, %a2 the track's sound
 *     block at both. Core takes its entry (samples.s) and answers a span a
 *     mod set for the track instead.
 *   - ev_sample_slot: every change of a project slot's file goes through
 *     stock's assign 0x400b719a (proj, ref, slot or -1; drive.c's
 *     core_drive_load is its entry) or its clear 0x400b730c (proj, slot;
 *     samples.s). Core compares the pool table (the project's data +0x58,
 *     16 bytes a slot) around them and sends what changed at ev_tick.
 *   - core_sample_slot_audio: the sample layer's slot table (16 bytes a
 *     slot, indexed by the slot number: +0 the audio, +4 the rate as a
 *     u16, +8 the frames, +12 the step), as 0x4011bf8a fills it when
 *     0x4009df72 loads a project slot and 0x4011c072 points an empty one
 *     at the silent dummy.
 *   - core_sample_write: a job on stock's background worker (0x40184f16,
 *     queued by 0x40033224, as the recorder's "Save recording") that
 *     writes the file with stock's writer 0x4009cf06, finds it with
 *     0x4007fb64, checks the fit with 0x4009dc44 and assigns it through
 *     0x400b719a with slot -1, as the recorder's AssignPrompt does.
 *   - core_sample_write_as: the same job with the name given: like
 *     SAMPLING's save job 0x4009d1c2 it replaces a file of that name (that
 *     job deletes it, then writes), here only after the new audio,
 *     written to a temporary name, fits; then it is renamed (0x4007bcd2).
 *   - core_sample_slot_name: the slot's reference resolved to its node
 *     (0x40080060) and the node to its path (0x4007c640), as stock's
 *     0x400bcd6a names a slot in the sound setup menu; the RAM name the
 *     load kept (0x4009cfea, 16 bytes) when the reference is stale.
 *   - core_sound_rows: the sound setup menu's constructor (0x400eef2e)
 *     adds its row 1 at 0x400ef184 (samples.s); core adds the mods' rows
 *     after it, so mods that add rows share that site through core.
 *     smpl-machines' SMPL MACH row is such an entry.
 *
 * How:
 *   - The span is double-buffered: a set fills the buffer not in use and
 *     then flips one byte, so the interrupt never reads half a span. With
 *     a span set, stock's routine is skipped for that track only.
 *   - The slot that changed is found by comparing the pool table around
 *     stock's call: the one slot for a given slot or a clear; for slot -1,
 *     the slot that holds the reference after the call and did not before
 *     (stock writes it into the one free slot it picks). Changes are kept
 *     as one bit a slot and sent at the next tick, how read from the slot
 *     then. A project load reloads its slots without the assign, so it
 *     sends none.
 *   - The write checks for an empty slot before it writes anything, picks
 *     the first <prefix>NNNN that 0x4007fb64 can't find (it answers -1 for
 *     no such file), writes with the rate given (stock's recorder always
 *     passes 48000), and deletes the file again on any failure; a slot that
 *     took the file but failed to load it is cleared. It never compacts. It
 *     reads data while it writes, so a compaction must not move it
 *     meanwhile: stock's compaction runs as a job on the same worker
 *     [inferred: that the worker is one task is not traced]. The job's
 *     std::function (storage, manager, invoker) holds &job; core's manager
 *     answers libstdc++'s operations (0 type, 1 pointer, 2 clone, 3
 *     destroy) by copying that pointer and freeing nothing.
 */

#include <stdint.h>

/* ---- stock's ---- */
#define APP() (*(volatile uint32_t *)0x419f28a8)                  /* the app, 0 before it is made */
#define APP_PROJECT ((uint32_t (*)(uint32_t))0x400ae492)            /* app -> the project manager, in %d0 */
#define EMPTY_REF ((const uint8_t *)0x4027c548)                     /* the empty slot's reference */
#define FILE_REF ((int32_t (*)(const char *, uint8_t *))0x4007fb64) /* path -> reference; -1 none */
#define FILE_WRITE ((void (*)(const char *, const void *, uint32_t, uint32_t, \
                              uint32_t, uint32_t, uint32_t))0x4009cf06)
#define FILE_DELETE ((int32_t (*)(const char *))0x4007bdde)
#define FILE_RENAME ((int32_t (*)(const char *, const char *))0x4007bcd2)   /* -1 failed */
#define REF_NODE ((int32_t (*)(const uint8_t *, uint32_t *))0x40080060)  /* <0 stale or no drive */
#define NODE_PATH ((uint32_t (*)(uint32_t, void *, char *))0x4007c640)   /* the path, inside buf; in %d0 */
#define SLOT_RAM_NAME ((uint32_t (*)(int32_t))0x4009cfea)                 /* 16 bytes, maybe no NUL; in %d0 */
#define MKDIR ((int32_t (*)(const char *))0x4007c1dc)               /* through core's guard (drive.c) */
#define FITS ((int32_t (*)(const uint8_t *))0x4009dc44)            /* 0 fits, 1 after compaction, 2 not */
#define WORKER ((uint32_t (*)(void))0x40184f16)                     /* the background worker, in %d0 */
#define QUEUE ((int32_t (*)(void *, const char *, void *, void *))0x40033224)
#define SLOT_CLEAR ((void (*)(void *, int32_t))0x400b730c)        /* through core's site */
#define SLOT_TABLE ((const volatile uint32_t *)0x41329e70)        /* 4 words a slot */
#define SLOT_DUMMY 0x4132a6a0                                       /* an empty slot's audio */
#define POOL 0x58                                                   /* the pool table in the project's data */
#define SLOTS 128
#define TRACKS 12

int32_t core_drive_load_stock(void *, uint32_t *, int32_t);        /* drive.s */
int32_t core_sample_clear_stock(void *, int32_t);                   /* samples.s */

static unsigned short irq_mask(void)
{
    unsigned short sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory");
    return sr;
}

static void irq_restore(unsigned short sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

/* ================================ the span ================================ */

/* read by the site (samples.s) in the audio interrupt: sel 0 none, 1 or 2
 * the buffer that holds the span; a writer fills the other and then flips
 * sel, one byte, so the interrupt never sees half a span */
volatile uint8_t core_span_sel[TRACKS];
volatile int32_t core_span_v[TRACKS][2][2];

int32_t core_sample_span_set(int32_t track, int32_t start, int32_t end)
{
    int b;
    if ((uint32_t)track >= TRACKS || start < 0 || end < 0)
        return -1;
    b = core_span_sel[track] == 1;              /* the buffer not in use */
    core_span_v[track][b][0] = start;
    core_span_v[track][b][1] = end;
    core_span_sel[track] = (uint8_t)(b + 1);
    return 0;
}

void core_sample_span_clear(int32_t track)
{
    if ((uint32_t)track < TRACKS)
        core_span_sel[track] = 0;
}

int32_t core_sample_span_get(int32_t track, int32_t *start, int32_t *end)
{
    int s;
    if ((uint32_t)track >= TRACKS || !(s = core_span_sel[track]))
        return 0;
    if (start)
        *start = core_span_v[track][s - 1][0];
    if (end)
        *end = core_span_v[track][s - 1][1];
    return 1;
}

/* ============================== ev_sample_slot ============================= */

#define CORE_SAMPLE_ASSIGNED 1
#define CORE_SAMPLE_CLEARED 2
typedef void (*ev_sample_slot_t)(int32_t slot, int32_t how);
extern const ev_sample_slot_t ev_sample_slot[];

static volatile uint32_t changed[SLOTS / 32];   /* slots to tell at the next tick */

/* the project manager's pool table (16 bytes a slot), 0 for none */
static uint8_t *pool(void *proj)
{
    uint32_t (*data)(void *);
    uint8_t *d;
    if (!proj)
        return 0;
    data = (uint32_t (*)(void *))(*(void ***)proj)[0x28 / 4];
    d = (uint8_t *)data(proj);         /* stock answers in %d0 only */
    return d ? d + POOL : 0;
}

static void *project(void)
{
    uint32_t app = APP();
    return app ? (void *)APP_PROJECT(app) : 0;
}

static int same(const uint8_t *a, const uint8_t *b)
{
    int i;
    for (i = 0; i < 16; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static void copy16(uint8_t *to, const uint8_t *from)
{
    int i;
    for (i = 0; i < 16; i++)
        to[i] = from[i];
}

static void mark(int32_t slot)
{
    unsigned short sr = irq_mask();
    changed[slot / 32] |= 1u << (slot % 32);
    irq_restore(sr);
}

int32_t core_sample_slot_ref(int32_t slot, uint8_t out[16])
{
    uint8_t *t;
    if ((uint32_t)slot >= SLOTS || !(t = pool(project())))
        return -1;
    copy16(out, t + 16 * slot);
    return !same(out, EMPTY_REF);
}

struct core_sample_audio {
    const int16_t *data;
    uint32_t frames;
    uint32_t rate;
};

int32_t core_sample_slot_audio(int32_t slot, struct core_sample_audio *out)
{
    const volatile uint32_t *e;
    uint32_t data, rate, frames;
    unsigned short sr;
    if (slot < 1 || slot >= SLOTS || !out)
        return -1;
    e = SLOT_TABLE + 4 * slot;
    sr = irq_mask();
    data = e[0];
    rate = e[1] >> 16;
    frames = e[2];
    irq_restore(sr);
    if (data == SLOT_DUMMY || !frames)
        return 0;
    out->data = (const int16_t *)data;
    out->frames = frames;
    out->rate = rate ? rate : 48000;
    return 1;
}

/* the file name of a slot's file: the last part of the path its reference
 * resolves to (0x40080060, then 0x4007c640 with buffers of 0x100 bytes, as
 * stock's 0x400bcd6a); a reference that no longer resolves gives the name
 * the slot was loaded with (0x4009cfea, 16 bytes, no NUL at 16) */
static uint32_t node_entry[0x100 / 4];
static char node_path[0x100];

int32_t core_sample_slot_name(int32_t slot, char *out, int32_t max)
{
    uint8_t ref[16];
    uint32_t node;
    const char *p = 0, *q;
    int32_t n, lim = 0x100;
    if (slot < 1 || !out || max < 1 || core_sample_slot_ref(slot, ref) != 1)
        return -1;
    if (REF_NODE(ref, &node) >= 0 && (p = (const char *)NODE_PATH(node, node_entry, node_path))) {
        for (q = p; *q; q++)
            if (*q == '/')
                p = q + 1;
    } else {
        p = (const char *)SLOT_RAM_NAME(slot);
        lim = 16;
    }
    if (!p || !*p)
        return -1;
    for (n = 0; n < lim && p[n] && n < max - 1; n++)
        out[n] = p[n];
    out[n] = 0;
    return n;
}

/* stock's assign with the slot it changed in *got (-1 none) */
static int32_t load(void *proj, uint32_t *ref, int32_t slot, int32_t *got)
{
    uint8_t *t = pool(proj), before[16];
    uint32_t was[SLOTS / 32];           /* -1: the slots that didn't hold ref */
    int32_t r, s;
    *got = -1;
    if (!t || !ref)
        return core_drive_load_stock(proj, ref, slot);
    if (slot >= 0) {
        if (slot >= SLOTS)
            return core_drive_load_stock(proj, ref, slot);
        copy16(before, t + 16 * slot);
        r = core_drive_load_stock(proj, ref, slot);
        if (!same(before, t + 16 * slot))
            *got = slot;
        return r;
    }
    /* -1: stock writes ref into the free slot it picks, so that slot is
     * the one that holds ref now and didn't before */
    for (s = 0; s < SLOTS / 32; s++)
        was[s] = 0;
    for (s = 0; s < SLOTS; s++)
        if (!same(t + 16 * s, (const uint8_t *)ref))
            was[s / 32] |= 1u << (s % 32);
    r = core_drive_load_stock(proj, ref, slot);
    for (s = 0; s < SLOTS; s++)
        if ((was[s / 32] >> (s % 32) & 1) && same(t + 16 * s, (const uint8_t *)ref)) {
            *got = s;
            break;
        }
    return r;
}

/* drive.c's core_drive_load, for a stock file reference */
int32_t core_sample_load(void *proj, uint32_t *ref, int32_t slot)
{
    int32_t got, r = load(proj, ref, slot, &got);
    if (got >= 0)
        mark(got);
    return r;
}

/* 0x400b730c(proj, slot), samples.s */
int32_t core_sample_clear(void *proj, int32_t slot)
{
    uint8_t *t = pool(proj), before[16];
    int32_t r;
    if (!t || (uint32_t)slot >= SLOTS)
        return core_sample_clear_stock(proj, slot);
    copy16(before, t + 16 * slot);
    r = core_sample_clear_stock(proj, slot);
    if (!same(before, t + 16 * slot))
        mark(slot);
    return r;
}

/* ============================ core_sample_write ============================ */

#define CORE_SAMPLE_NO_NAME (-2)
#define CORE_SAMPLE_NO_FILE (-3)
#define CORE_SAMPLE_COMPACT (-4)
#define CORE_SAMPLE_FULL (-5)
#define CORE_SAMPLE_NO_SLOT (-6)
#define CORE_SAMPLE_LOAD (-7)
typedef void (*core_sample_done_t)(void *ctx, int32_t result);

#define CORE_SAMPLE_NAME_MAX 60         /* SAMPLING's FILE NAME's longest */

static const char dir[] = "/recorded";
static const char tmp[] = "/recorded/~core-write.tmp";

static struct {
    volatile int32_t state;             /* 0 idle, 1 queued or running, 2 done */
    int32_t result;
    const int16_t *data;
    uint32_t frames, rate;
    core_sample_done_t done;
    void *ctx;
    int exact;                          /* core_sample_write_as: path is the name */
    char path[sizeof dir + 1 + CORE_SAMPLE_NAME_MAX];
    uint32_t ref[4];
} job;

/* stock's functor: 8 bytes of storage, its manager and its invoker (the
 * job's: (&storage) -> 0). The storage holds &job, which is static, so
 * copies are copies of the pointer and nothing is freed. */
struct functor {
    void *st[2];
    void *mgr;
    void *inv;
};

static const uint32_t job_type[2];      /* the type a manager reports, ours */

static uint32_t job_mgr(void **out, void *const *in, uint32_t op)
{
    if (op == 0)
        *out = (void *)job_type;
    else if (op == 1 || op == 2)
        *out = *in;                     /* move, clone */
    return 0;                           /* 3, destroy: nothing */
}

static int free_slot(const uint8_t *t)
{
    int s;
    for (s = 1; s < SLOTS; s++)
        if (same(t + 16 * s, EMPTY_REF))
            return 1;
    return 0;
}

/* the name, the next free /recorded/<prefix>NNNN */
static int name(void)
{
    char *p = job.path;
    uint8_t ref[16];
    int i, n, at;
    while (*p && *p != 0x7f)
        p++;                            /* past the prefix (0x7f marks its end) */
    at = (int)(p - job.path);
    for (n = 0; n < 10000; n++) {
        job.path[at] = (char)('0' + n / 1000);
        job.path[at + 1] = (char)('0' + n / 100 % 10);
        job.path[at + 2] = (char)('0' + n / 10 % 10);
        job.path[at + 3] = (char)('0' + n % 10);
        job.path[at + 4] = 0;
        if (FILE_REF(job.path, ref) == -1)
            return 1;
    }
    for (i = at; i < at + 5; i++)
        job.path[i] = 0;
    return 0;
}

/* core_sample_write_as's file: a name not taken is written as it is; a
 * taken one is replaced, as SAMPLING's SAVE replaces it (0x4009d1c2:
 * delete, then write), but only once the new audio is known to fit: it is
 * written to tmp first, checked, and then put in the old file's place, so
 * a refusal leaves the old file as it was. 0, or a result; job.ref is the
 * file's reference. */
static int32_t replace(void)
{
    const char *at = job.path;
    int32_t fit, taken = FILE_REF(job.path, (uint8_t *)job.ref) != -1;
    if (taken) {
        FILE_DELETE(tmp);
        at = tmp;
    }
    FILE_WRITE(at, job.data, job.frames * 2, job.rate, 0, 0, 0x7f);
    if (FILE_REF(at, (uint8_t *)job.ref) == -1)
        return CORE_SAMPLE_NO_FILE;
    fit = FITS((const uint8_t *)job.ref);
    if (fit) {
        FILE_DELETE(at);
        return fit == 1 ? CORE_SAMPLE_COMPACT : CORE_SAMPLE_FULL;
    }
    if (taken) {
        FILE_DELETE(job.path);
        if (FILE_RENAME(tmp, job.path) == -1) {
            FILE_DELETE(tmp);
            return CORE_SAMPLE_NO_FILE;
        }
        if (FILE_REF(job.path, (uint8_t *)job.ref) == -1)
            return CORE_SAMPLE_NO_FILE;
    }
    return 0;
}

static int32_t write_file(void)
{
    void *proj = project();
    uint8_t *t = pool(proj);
    int32_t got, ok, fit;
    if (!t || !free_slot(t))
        return CORE_SAMPLE_NO_SLOT;
    MKDIR(dir);
    if (job.exact) {
        int32_t r = replace();
        if (r)
            return r;
    } else {
        if (!name())
            return CORE_SAMPLE_NO_NAME;
        FILE_WRITE(job.path, job.data, job.frames * 2, job.rate, 0, 0, 0x7f);
        if (FILE_REF(job.path, (uint8_t *)job.ref) == -1)
            return CORE_SAMPLE_NO_FILE;
        fit = FITS((const uint8_t *)job.ref);
        if (fit) {
            FILE_DELETE(job.path);
            return fit == 1 ? CORE_SAMPLE_COMPACT : CORE_SAMPLE_FULL;
        }
    }
    ok = load(proj, job.ref, -1, &got) & 0xff;
    if (got >= 0)
        mark(got);
    if (got < 0) {
        FILE_DELETE(job.path);
        return CORE_SAMPLE_NO_SLOT;
    }
    if (!ok) {
        SLOT_CLEAR(proj, got);
        FILE_DELETE(job.path);
        return CORE_SAMPLE_LOAD;
    }
    return got;
}

/* the job, in the worker's task */
static int32_t job_run(void **st)
{
    (void)st;
    job.result = write_file();
    job.state = 2;
    return 0;
}

int32_t core_sample_write(const char *prefix, const int16_t *data, uint32_t frames,
                          uint32_t rate, core_sample_done_t done, void *ctx)
{
    struct functor f = {{(void *)&job, 0}, (void *)job_mgr, (void *)job_run};
    struct functor none = {{0, 0}, 0, 0};
    void *w;
    int i, n;
    if (job.state || !prefix || !data || !frames || frames > 0x2000000 || !done)
        return -1;
    for (n = 0; prefix[n]; n++) {
        char c = prefix[n];
        if (n >= 6 || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
            return -1;
    }
    if (!n || !(w = (void *)WORKER()))
        return -1;
    for (i = 0; dir[i]; i++)
        job.path[i] = dir[i];
    job.path[i++] = '/';
    for (n = 0; prefix[n]; n++)
        job.path[i++] = prefix[n];
    job.path[i] = 0x7f;
    job.exact = 0;
    job.data = data;
    job.frames = frames;
    job.rate = rate ? rate : 48000;
    job.done = done;
    job.ctx = ctx;
    job.state = 1;
    QUEUE(w, "Mod sample write", &f, &none);
    return 0;
}

int32_t core_sample_write_as(const char *name, const int16_t *data, uint32_t frames,
                             uint32_t rate, core_sample_done_t done, void *ctx)
{
    struct functor f = {{(void *)&job, 0}, (void *)job_mgr, (void *)job_run};
    struct functor none = {{0, 0}, 0, 0};
    void *w;
    int i, n;
    if (job.state || !name || !data || !frames || frames > 0x2000000 || !done)
        return -1;
    for (n = 0; name[n]; n++)
        if (n >= CORE_SAMPLE_NAME_MAX || name[n] == '/' || (unsigned char)name[n] < 0x20
            || (unsigned char)name[n] > 0x7e)
            return -1;
    if (!n || (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))))
        return -1;
    if (!(w = (void *)WORKER()))
        return -1;
    for (i = 0; dir[i]; i++)
        job.path[i] = dir[i];
    job.path[i++] = '/';
    for (n = 0; name[n]; n++)
        job.path[i++] = name[n];
    job.path[i] = 0;
    job.exact = 1;
    job.data = data;
    job.frames = frames;
    job.rate = rate ? rate : 48000;
    job.done = done;
    job.ctx = ctx;
    job.state = 1;
    QUEUE(w, "Mod sample write", &f, &none);
    return 0;
}

/* ================================ the tick ================================ */

/* ev_tick (UI task): the slots that changed, then a write that finished */
void core_samples_tick(void *ctrl)
{
    const ev_sample_slot_t *f;
    uint32_t c[SLOTS / 32];
    uint8_t ref[16];
    unsigned short sr;
    int32_t s, how;
    (void)ctrl;
    sr = irq_mask();
    for (s = 0; s < SLOTS / 32; s++) {
        c[s] = changed[s];
        changed[s] = 0;
    }
    irq_restore(sr);
    for (s = 0; s < SLOTS; s++)
        if (c[s / 32] >> (s % 32) & 1) {
            how = core_sample_slot_ref(s, ref) > 0 ? CORE_SAMPLE_ASSIGNED : CORE_SAMPLE_CLEARED;
            for (f = ev_sample_slot; *f; f++)
                (*f)(s, how);
        }
    if (job.state == 2) {
        core_sample_done_t d = job.done;
        job.state = 0;                  /* done may start the next write */
        d(job.ctx, job.result);
    }
}

/* ============================= core_sound_rows ============================ */

typedef void *(*core_sound_row_t)(void *view);
extern const core_sound_row_t core_sound_rows[];

/* samples.s, as the sound setup menu is built, after its row 1: add
 * (stock's 0x400727f2, the constructor's %a5) each mod's row */
void core_sound_rows_add(void (*add)(void *, void *), void *view)
{
    const core_sound_row_t *f;
    void *row;
    for (f = core_sound_rows; *f; f++)
        if ((row = (*f)(view)))
            add(view, row);
}
