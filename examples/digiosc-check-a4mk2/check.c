/* SPDX-License-Identifier: GPL-2.0-or-later */
/* a4-digiosc-check: a report-only oscillator for a4-digiosc, and a log.
 *
 *   knob   A    B    C       F        G         H          I        J
 *          AMT  TON  (none)  V1       SEM       MODE       SW       TOP
 *                            0..127   -24..24   A B C D    OFF ON   10..20
 *                            def 64   0         A          OFF      15
 *
 * and LOW, the same knobs without the log: it does what a mod that sends the
 * notes on does with them, so its cost is such a mod's.
 *
 * digiosc_check (exported) is for a memory dump, big-endian as below. */
#include <stdint.h>
#include "analog-four-mk2/digiosc.h"
#include "analog-four-mk2/ui.h"

#define VOICES A4V_VOICES
#define FRAMES A4V_FRAMES
#define BLOCK (*(const volatile uint32_t *)0x41865518u)
#define NCO(v, o) (*(const volatile uint32_t *)(0x80006a2cu + 8 * (v) + 4 * (o)))
#define WORD(p, v) (*(const volatile uint16_t *)(0x80005af0u + 8 * (p) + 2 * (v)))
#define DTIM0 (*(volatile uint32_t *)0xFC07000Cu)
#define LOG 128
#define TRACE 512
#define WATCH 32
#define CAPS 32

struct digiosc_check {
    uint32_t magic;                     /* 0x41344443 "A4DC" */
    uint32_t id;                        /* the report oscillator's */
    uint32_t calls, starts, logged, traced, watched, captured;
    uint32_t bad_call;                  /* a call that breaks voices.h */
    uint32_t bad_range;                 /* a value outside its knob's range */
    uint32_t pad[2];
    struct {                            /* calls with a flag besides GATE and LEAD: 32 bytes each */
        uint32_t block;
        uint8_t voice, track, flags, note, velocity, count, notes[4];
        uint16_t snh, col;
        int16_t x[DOSC_XS];             /* put in when they come */
        uint16_t came, pad;             /* 1 + the blocks they took, 0: not yet */
    } log[LOG];
    struct { uint8_t voice, flags; int16_t x[DOSC_XS]; } trace[TRACE];  /* every call on a held note */
    struct { uint8_t track, from, to, pad; } watch[WATCH];
    struct {                            /* the first two blocks of what another oscillator plays on a voice */
        uint32_t block, step1, step2;   /* as stock keeps them: step1's bit 31 the retrig */
        uint8_t voice, id;
        uint16_t snh, col, fad;
        int32_t s[FRAMES];
    } cap[CAPS];
    uint32_t reads, ticks, most;        /* dosc_read where it read, in ticks of DMA timer 0 (a block: 88,284) */
    uint32_t twice;                     /* blocks with more than one read: a fault */
    uint32_t late, latest;              /* values that came after their note's block, and the most blocks */
    uint32_t low_reads, low_ticks, low_most, low_sent;  /* LOW's reads, and the changed values it had to send */
};
volatile struct digiosc_check digiosc_check;

extern const char __pool_a4v_engine_ids[];
#define MY_ID ((uint32_t)&__pool_a4v_engine_ids[0])
#define LOW_ID ((uint32_t)&__pool_a4v_engine_ids[1])

static const int16_t low[DOSC_XS] = {0, -24, 0, 0, 10}, high[DOSC_XS] = {127, 24, 3, 1, 20};

static int read(const struct a4v_play *p, int32_t *x, uint32_t *ticks)
{
    static uint32_t last;
    uint32_t t = DTIM0;
    int got = dosc_read(p, x);
    *ticks = DTIM0 - t;
    if (got == DOSC_READ) {
        if (last == BLOCK)
            digiosc_check.twice++;
        last = BLOCK;
    }
    return got;
}

static void report(const struct a4v_play *p, int32_t *out)
{
    volatile struct digiosc_check *c = &digiosc_check;
    static int32_t kept[VOICES][DOSC_XS];
    static uint16_t open[VOICES];       /* 1 + the log's entry that waits for its values */
    int32_t *x = kept[p->voice];
    unsigned i, k;
    uint32_t t;
    int got;
    c->calls++;
    if (out)
        c->bad_call++;
    got = read(p, x, &t);
    if (p->flags & A4V_LEFT) {
        open[p->voice] = 0;
        for (k = 0; k < DOSC_XS; k++)
            x[k] = 0;
    }
    if (got == DOSC_READ) {
        c->reads++;
        c->ticks += t;
        if (t > c->most)
            c->most = t;
        for (k = 0; k < DOSC_XS; k++)
            if (x[k] < low[k] * 256 || x[k] > high[k] * 256)
                c->bad_range++;
    }
    if (p->flags & A4V_START)
        c->starts++;
    if (p->flags & (A4V_START | A4V_TRIGLESS | A4V_ENDED | A4V_TAKEN | A4V_LEFT)) {
        i = c->logged++ % LOG;
        c->log[i].block = BLOCK;
        c->log[i].voice = p->voice;
        c->log[i].track = p->track;
        c->log[i].flags = p->flags;
        c->log[i].note = p->note;
        c->log[i].velocity = p->velocity;
        c->log[i].count = p->count;
        for (k = 0; k < A4V_NOTES; k++)
            c->log[i].notes[k] = p->notes[k];
        c->log[i].snh = p->flags & A4V_LEFT ? 0 : A4V_WORD(p, DOSC_WORD_SNH);
        c->log[i].col = p->flags & A4V_LEFT ? 0 : A4V_WORD(p, DOSC_WORD_COL);
        for (k = 0; k < DOSC_XS; k++)
            c->log[i].x[k] = 0;
        c->log[i].came = 0;
        if (p->flags & (A4V_START | A4V_TRIGLESS | A4V_TAKEN))
            open[p->voice] = 1 + i;
    }
    if (got == DOSC_READ && open[p->voice]) {
        i = open[p->voice] - 1;
        open[p->voice] = 0;
        t = BLOCK - c->log[i].block;
        c->log[i].came = 1 + t;
        for (k = 0; k < DOSC_XS; k++)
            c->log[i].x[k] = x[k];
        if (t)
            c->late++;
        if (t > c->latest)
            c->latest = t;
    }
    if (p->flags & A4V_GATE) {
        i = c->traced++ % TRACE;
        c->trace[i].voice = p->voice;
        c->trace[i].flags = p->flags;
        for (k = 0; k < DOSC_XS; k++)
            c->trace[i].x[k] = x[k];
    }
}

static void low_report(const struct a4v_play *p, int32_t *out)
{
    static int32_t kept[VOICES][DOSC_XS];
    static int16_t sent[VOICES][DOSC_XS];
    volatile struct digiosc_check *c = &digiosc_check;
    int32_t *x = kept[p->voice];
    uint32_t t;
    unsigned k;
    (void)out;
    if (read(p, x, &t) != DOSC_READ)
        return;
    c->low_reads++;
    c->low_ticks += t;
    if (t > c->low_most)
        c->low_most = t;
    for (k = 0; k < DOSC_XS; k++)
        if (sent[p->voice][k] != x[k]) {
            sent[p->voice][k] = x[k];
            c->low_sent++;
        }
}

static const char *mode_text(int32_t v)
{
    static const char *const t[4] = {"A", "B", "C", "D"};
    return t[v & 3];
}

static const char *switch_text(int32_t v)
{
    return v ? "ON" : "OFF";
}

const struct a4v_engine dc_engine = {(uint32_t)__pool_a4v_engine_ids, A4V_ABI, A4V_REPORT, "REPORT", report};
const struct a4v_engine dc_low_engine = {LOW_ID, A4V_ABI, A4V_REPORT, "LOW", low_report};
#define KNOBS \
    {DOSC_MAIN("AMT", "Check Amount", 0), DOSC_MAIN("TON", "Check Tone", 0), DOSC_NONE}, \
    {DOSC_X("V1", "Check Value", 0, 0, 127, 64, 0), DOSC_X("SEM", "Check Semitones", 0, -24, 24, 0, 0), \
     DOSC_X("MODE", "Check Mode", 0, 0, 3, 0, mode_text), DOSC_X("SW", "Check Switch", 0, 0, 1, 0, switch_text), \
     DOSC_X("TOP", "Check Top", 0, 10, 20, 15, 0)}
const struct dosc_osc dc_osc = {&dc_engine, DOSC_PICK("RPT", "Check Report"), KNOBS};
const struct dosc_osc dc_low = {&dc_low_engine, DOSC_PICK("LOW", "Check Low"), KNOBS};

void dc_watch(int32_t track, uint32_t from, uint32_t to)
{
    unsigned i = digiosc_check.watched++ % WATCH;
    digiosc_check.watch[i].track = track;
    digiosc_check.watch[i].from = from;
    digiosc_check.watch[i].to = to;
}

void dc_after(int32_t *bufs, const int32_t *voice_track)
{
    static uint8_t had[VOICES], blocks[VOICES];
    volatile struct digiosc_check *c = &digiosc_check;
    unsigned v, n, i;
    (void)voice_track;
    c->id = MY_ID;
    c->magic = 0x41344443;
    for (v = 0; v < VOICES; v++) {
        const int32_t *b = bufs + CORE_NOISE_VSTRIDE / 4 * v;
        int32_t any = 0;
        if (a4v_owner[v] && a4v_owner[v] != MY_ID && a4v_owner[v] != LOW_ID)
            for (n = 0; n < FRAMES; n++)
                any |= b[n];
        if (!any || had[v] != a4v_owner[v])
            blocks[v] = 0;
        if (any && blocks[v] < 2) {
            blocks[v]++;
            i = c->captured++ % CAPS;
            c->cap[i].block = BLOCK;
            c->cap[i].step1 = NCO(v, 0);
            c->cap[i].step2 = NCO(v, 1);
            c->cap[i].voice = v;
            c->cap[i].id = a4v_owner[v];
            c->cap[i].snh = WORD(DOSC_WORD_SNH, v);
            c->cap[i].col = WORD(DOSC_WORD_COL, v);
            c->cap[i].fad = WORD(DOSC_WORD_FAD, v);
            for (n = 0; n < FRAMES; n++)
                c->cap[i].s[n] = b[n];
        }
        had[v] = any ? a4v_owner[v] : 0;
    }
}
