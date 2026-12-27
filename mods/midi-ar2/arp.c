/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: the arp (poly-seq design.md, section 6.3; the A4's names).
 *
 * A step's notes (its chord, else stock's note) and NO2..NO4 are the set. A
 * run lasts the step's LEN and plays a note every SPD pulses (24 a quarter,
 * 6 a 1x step); a run that starts while the one before still goes takes its
 * place in the cycle over, unless the step has ARP RESTART.
 *
 * On a MIDI-machine track the notes go to midi.c's sender. On a sound track
 * the first note is the step's own trig, given its pitch in the last tick
 * before it is due (PLAY's first step, due at once, in ev_play), and each later one is queued with core_track_play in
 * the tick before it is due: one waits at a time, with the step's sound lock
 * and a copy of its p-locks. With TRK SEND MIDI stock asks for each note as
 * its trig is taken, and midi.c answers with arp_out. */
#include "midi.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/moments.h"

STORE_FIELD(midi_arp);
#define BLOB 22

/* the compiler's own calls, for struct copies */
__attribute__((visibility("hidden"), optimize("no-tree-loop-distribute-patterns")))
void *memcpy(void *to, const void *from, unsigned long n)
{
    uint8_t *d = to;
    const uint8_t *s = from;
    while (n--)
        *d++ = *s++;
    return to;
}

/* ---- the settings: midi_arp, 22 bytes, all 0 the defaults ---- */

static int s7(unsigned v)
{
    v &= 127u;
    return (int)(v & 64u ? v | ~127u : v);
}

static void unpack(const uint8_t *b, struct arp_set *a)
{
    int i;
    a->mode = (b[0] & 15) < ARP_MODES ? b[0] & 15 : 0;
    a->rng = (uint8_t)((b[0] >> 4 & 7) + 1);
    a->leg = b[0] >> 7;
    a->spd = (uint8_t)((b[1] & 127) ^ 6);               /* 6 */
    if (!a->spd)
        a->spd = 1;
    a->len = (uint8_t)((b[2] & 127) ^ 6);               /* half a 1x step */
    a->steps = 0;
    for (i = 0; i < 3; i++) {
        a->no[i] = (int8_t)s7(b[3 + i]);
        a->steps |= (uint8_t)(b[3 + i] >> 7 << i);
    }
    a->steps = (uint8_t)(((a->steps | b[1] >> 7 << 3) ^ 15) + 1);   /* 16 */
    for (i = 0; i < 16; i++)
        a->off[i] = (int8_t)s7(b[6 + i]);
}

static void pack(const struct arp_set *a, uint8_t *b)
{
    unsigned st = (unsigned)(a->steps - 1) ^ 15u;
    int i;
    b[0] = (uint8_t)(a->mode | (a->rng - 1) << 4 | a->leg << 7);
    b[1] = (uint8_t)((a->spd ^ 6) | (st >> 3 & 1u) << 7);
    b[2] = (uint8_t)(a->len ^ 6);
    for (i = 0; i < 3; i++)
        b[3 + i] = (uint8_t)(((unsigned)a->no[i] & 127u) | (st >> i & 1u) << 7);
    for (i = 0; i < 16; i++)
        b[6 + i] = (uint8_t)((unsigned)a->off[i] & 127u);
}

/* the sets of the pattern playing and the one it changes to, for the
 * interrupts: core reads a blob in tasks only */
static struct {
    volatile int p;
    struct arp_set a[TRACKS];
} cache[2] = {{-1}, {-1}};
static int turn;

void arp_read(int p, int t, struct arp_set *a)
{
    uint8_t b[BLOB];
    int i;
    for (i = 0; i < BLOB; i++)
        b[i] = 0;
    core_store_read(STORE(midi_arp), pattern_item(p), t, b, 0, BLOB);
    unpack(b, a);
}

void arp_write(int p, int t, const struct arp_set *a)
{
    uint8_t b[BLOB];
    int i;
    pack(a, b);
    core_store_write(STORE(midi_arp), pattern_item(p), t, b, 0, BLOB);
    for (i = 0; i < 2; i++)
        if (cache[i].p == p)
            cache[i].a[t] = *a;
}

const struct arp_set *arp_for(int p, int t)
{
    int i;
    for (i = 0; i < 2; i++)
        if (cache[i].p == p)
            return cache[i].a[t].mode ? &cache[i].a[t] : 0;
    return 0;
}

void arp_refresh(void)
{
    int want[2], i, k, t;
    want[0] = core_pattern_now();
    if (want[0] < 0)
        want[0] = core_current_pattern();
    want[1] = core_pattern_next();
    if (want[1] < 0)
        want[1] = want[0];
    if ((unsigned)want[0] >= 128 || (unsigned)want[1] >= 128)
        return;
    turn = (turn + 1) % TRACKS;
    for (k = 0; k < 2; k++) {
        if (k && want[1] == want[0])
            break;
        i = cache[0].p == want[k] ? 0 : cache[1].p == want[k] ? 1 : -1;
        if (i >= 0) {                                   /* a load, a paste, an undo: seen within 12 ticks */
            arp_read(want[k], turn, &cache[i].a[turn]);
            continue;
        }
        i = cache[0].p == want[!k];                     /* the one not wanted */
        cache[i].p = -1;
        for (t = 0; t < TRACKS; t++)
            arp_read(want[k], t, &cache[i].a[t]);
        cache[i].p = want[k];
    }
}

/* ---- the runs (clock interrupt) ---- */

struct run {
    uint8_t on, inf, n, vel, fl;                        /* fl the step's FL_ flags */
    uint8_t notes[ARP_NOTES];                           /* as entered */
    uint8_t up[ARP_NOTES];                              /* lowest first */
    uint32_t due, end;                                  /* its first note, the end */
    struct arp_set a;
    /* on a sound track */
    volatile struct core_trig_rec *rec;                 /* 0 a MIDI-machine track */
    int32_t sound;
    uint32_t flags;
};
static struct run cur[TRACKS], nxt[TRACKS][2];         /* two wait: PLAY queues its first two steps at once */
static struct {
    uint32_t next;                                      /* the next note's time */
    uint8_t idx, oct, k;                                /* in the cycle, its octave, in the offsets */
    uint8_t perm[ARP_NOTES];
} pos[TRACKS];
volatile uint16_t arp_on, arp_first;
static uint32_t wake;                                   /* while arp_on: no run has a note or a start before it */
struct arp_out arp_out[TRACKS];
static uint32_t seed = 0x2545f491u;

/* the step's p-locks as stock applied them, in stock's list layout: a count
 * of 16-byte lines first. Copied in the audio interrupt as the step's trig
 * is taken, read there again as an arp's note is */
#define APPLIED(t) ((const volatile uint32_t *)(0x42adced0u + 0x15cu * (unsigned)(t)))
#define LIST_LINES 21                                   /* what 0x15c bytes hold */
static uint32_t locks[TRACKS][4 * LIST_LINES + 3];
static volatile uint8_t locked[TRACKS];

void arp_voice(int t, uint32_t flags)
{
    const volatile uint32_t *s = APPLIED(t);
    uint32_t n = s[0], i;
    if (flags & MARK_ARP)
        return;
    locked[t] = 0;
    if (n - 1u >= LIST_LINES)
        return;
    for (i = 0; i < 4 * n; i++)
        locks[t][i] = s[i];
    locked[t] = 1;
}

static uint32_t rnd(uint32_t n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return (seed >> 8) % n;
}

static int period(const struct run *r)
{
    if (r->a.mode == ARP_PLY)
        return 1;
    return (r->a.mode == ARP_CYC || r->a.mode == ARP_CYD) && r->n > 2 ? 2 * r->n - 2 : r->n;
}

static void shuffle(int t, int n)
{
    int i, j;
    for (i = 0; i < n; i++)
        pos[t].perm[i] = (uint8_t)i;
    for (i = n - 1; i > 0; i--) {
        uint8_t x = pos[t].perm[i];
        j = (int)rnd((uint32_t)i + 1);
        pos[t].perm[i] = pos[t].perm[j];
        pos[t].perm[j] = x;
    }
}

static uint8_t in_midi(int v)
{
    while (v > 127)
        v -= 12;
    while (v < 0)
        v += 12;
    return (uint8_t)v;
}

/* the run's next note or, with PLY, notes; moves on */
static int next_notes(int t, const struct run *r, uint8_t *out)
{
    int i = pos[t].idx, n = r->n, oct = pos[t].oct, k, count = 1;
    int add = r->a.off[pos[t].k % r->a.steps];
    int up = i < n ? i : 2 * n - 2 - i;
    switch (r->a.mode) {
    case ARP_UP:
    case ARP_CYC:
        out[0] = r->up[up];
        break;
    case ARP_DWN:
    case ARP_CYD:
        out[0] = r->up[n - 1 - up];
        break;
    case ARP_SHF:
        out[0] = r->notes[pos[t].perm[i] % n];
        break;
    case ARP_RND:
        out[0] = r->notes[rnd((uint32_t)n)];
        oct = (int)rnd(r->a.rng);
        break;
    case ARP_PLY:
        count = n < NOTES ? n : NOTES;
        for (k = 0; k < count; k++)
            out[k] = r->notes[k];
        break;
    default:
        out[0] = r->notes[i];
    }
    for (k = 0; k < count; k++)
        out[k] = in_midi(out[k] + 12 * oct + add);
    pos[t].k = (uint8_t)((pos[t].k + 1) % r->a.steps);
    if (++pos[t].idx >= period(r)) {
        pos[t].idx = 0;
        pos[t].oct = (uint8_t)((pos[t].oct + 1) % r->a.rng);
        if (r->a.mode == ARP_SHF)
            shuffle(t, n);
    }
    midi_stats.arp_notes++;
    return count;
}

/* plays the run's note due at due; first: the step's own trig (2 PLAY's
 * first step, whose time is not known yet) */
static void note(int t, struct run *r, uint32_t due, int first, int tied)
{
    uint8_t out[NOTES];
    int n = next_notes(t, r, out);
    uint32_t spd = (uint32_t)r->a.spd * CORE_SEQ_PULSE, len = len_time(r->a.len, 24);
    unsigned fl = r->fl & (FL_GLIDE | (first ? FL_LEGATO : 0));
    if (r->a.leg && len != NONE && len >= spd) {
        len = spd + 2 * TICK;                           /* still on as the next one comes */
        if (tied)
            fl |= FL_LEGATO;
    }
    if (!r->rec) {
        midi_pend(t, due, len, out, n, r->vel, fl);
        return;
    }
    {
        int play = fold_note(out[0]), ok = 0, k;
        uint32_t marks = (fl & FL_LEGATO ? MARK_LEGATO : 0) | (fl & FL_GLIDE ? MARK_GLIDE : 0);
        uint32_t length = len == NONE ? 0 : len / 2;    /* a trig's length runs at half the queue's rate */
        unsigned short sr;
        arp_out[t].set = 0;
        for (k = 0; k < n; k++)
            arp_out[t].notes[k] = out[k];
        arp_out[t].n = (uint8_t)n;
        arp_out[t].fl = (uint8_t)fl;
        arp_out[t].len = len;
        arp_out[t].folded = (uint8_t)play;
        arp_out[t].set = 1;
        if (first) {
            sr = irq_mask();
            if (r->rec->type) {
                r->rec->note = play + 24;
                r->rec->length = length;
                r->rec->flags = (r->rec->flags & ~CORE_TRIG_RETRIG) | CORE_TRIG_NOTE | 1u | marks;
                ok = 1;
            }
            irq_restore(sr);
            if (!ok)
                midi_stats.arp_late++;
        } else {
            struct core_play p;
            p.note = (int16_t)(play + 24);
            p.vel = r->vel;
            p.pad = 0;
            p.length = length;
            p.due = due;
            p.flags = r->flags | marks | MARK_ARP | (sendmidi >> t & 1u ? CORE_TRIG_MIDI : 0);
            p.sound = r->sound;
            p.locks = locked[t] ? locks[t] : 0;
            ok = core_track_play(t, &p);
            if (!ok)
                midi_stats.arp_full++;
        }
        if (!ok)
            arp_out[t].set = 0;
        else if ((fl & FL_LEGATO) && first != 2)
            own_hold(t, due);
    }
}

/* a run of the step whose trig q is; its times are the caller's */
static void fill(struct run *r, const struct arp_set *a, const uint8_t *notes, int n, unsigned fl, int vel,
                 const struct core_trig_queued *q)
{
    int i, j;
    r->a = *a;
    r->fl = (uint8_t)fl;
    r->vel = (uint8_t)vel;
    r->rec = q ? q->rec : 0;
    if (q) {
        r->sound = q->rec->sound;
        r->flags = q->rec->flags & (CORE_TRIG_SYN | CORE_TRIG_SMP | CORE_TRIG_ENV | CORE_TRIG_ACCENT);
    }
    for (i = 0; i < n; i++)
        r->notes[i] = notes[i];
    if (a->mode != ARP_PLY)
        for (i = 0; i < 3; i++) {
            int v = notes[0] + a->no[i];
            if (a->no[i] && v >= 0 && v <= 127)
                r->notes[n++] = (uint8_t)v;
        }
    r->n = (uint8_t)n;
    for (i = 0; i < n; i++) {
        for (j = i; j > 0 && r->up[j - 1] > r->notes[i]; j--)
            r->up[j] = r->up[j - 1];
        r->up[j] = r->notes[i];
    }
    r->on = 1;
}

static void restart(int t, int n)
{
    pos[t].idx = pos[t].oct = pos[t].k = 0;
    shuffle(t, n);
}

/* a trig on an arp's track, one step ahead; q its record, 0 on a
 * MIDI-machine track */
void arp_step(int t, const struct arp_set *a, const uint8_t *notes, int n, unsigned fl, int vel,
              uint32_t due, uint32_t len, const struct core_trig_queued *q)
{
    struct run *r = &nxt[t][nxt[t][0].on];
    r->due = due;
    r->inf = len == NONE;
    r->end = due + len;
    fill(r, a, notes, n, fl, vel, q);
    if (!arp_on || LATER(wake, due))
        wake = due;
    arp_on |= (uint16_t)(1u << t);
}

/* PLAY's first step, on a sound track (ev_play): its trig gets the arp's
 * first note now, and the run waits in cur, which the clock leaves alone
 * while the track is not in arp_on */
void arp_play(int t, const struct arp_set *a, const uint8_t *notes, int n, unsigned fl, int vel,
              uint32_t len, const struct core_trig_queued *q)
{
    struct run *r = &cur[t];
    unsigned short sr = irq_mask();
    arp_on &= (uint16_t)~(1u << t);
    r->on = nxt[t][0].on = nxt[t][1].on = 0;
    irq_restore(sr);
    r->inf = len == NONE;
    r->end = len;                                       /* from its start */
    fill(r, a, notes, n, fl, vel, q);
    restart(t, r->n);
    locked[t] = 0;
    note(t, r, 0, 2, 0);
    sr = irq_mask();
    arp_first |= (uint16_t)(1u << t);
    irq_restore(sr);
}

/* PLAY's first step, in the clock: when it started is known */
void arp_go(void)
{
    int t;
    for (t = 0; arp_first >> t; t++) {
        struct core_trig_queued q;
        if (!(arp_first >> t & 1u))
            continue;
        if (core_play_trig(t, &q)) {
            cur[t].due = q.due;
            cur[t].end += q.due;
            pos[t].next = q.due + (uint32_t)cur[t].a.spd * CORE_SEQ_PULSE;
            if (!arp_on || LATER(wake, pos[t].next))
                wake = pos[t].next;
            arp_on |= (uint16_t)(1u << t);
        } else
            cur[t].on = 0;
    }
    arp_first = 0;
}

/* ev_seq_tick; next: the time the next one comes at */
void arp_tick(uint32_t next)
{
    int t, any = 0;
    if (!arp_on || LATER(wake, next))
        return;
    for (t = 0; t < TRACKS; t++) {
        struct run *r = &cur[t];
        int guard;
        if (!(arp_on >> t & 1u))
            continue;
        for (guard = 0; guard < 8; guard++) {
            uint32_t at = pos[t].next;
            if (nxt[t][0].on && !LATER(nxt[t][0].due, next)
                && !(r->on && LATER(nxt[t][0].due, at) && (r->inf || LATER(r->end, at)))) {
                int tied = r->on && (r->inf || !LATER(nxt[t][0].due, r->end));
                *r = nxt[t][0];
                nxt[t][0] = nxt[t][1];
                nxt[t][1].on = 0;
                if (!tied || (r->fl & FL_RESTART) || pos[t].idx >= period(r) || pos[t].oct >= r->a.rng)
                    restart(t, r->n);
                locked[t] = 0;
                note(t, r, r->due, 1, tied);
                pos[t].next = r->due + (uint32_t)r->a.spd * CORE_SEQ_PULSE;
                continue;
            }
            if (!r->on || LATER(at, next))
                break;
            if (!r->inf && !LATER(r->end, at)) {
                r->on = 0;
                continue;
            }
            note(t, r, at, 0, 1);
            pos[t].next = at + (uint32_t)r->a.spd * CORE_SEQ_PULSE;
        }
        if (!r->on && !nxt[t][0].on)
            arp_on &= (uint16_t)~(1u << t);
        if (r->on && (!any || LATER(wake, pos[t].next)))
            wake = pos[t].next, any = 1;
        if (nxt[t][0].on && (!any || LATER(wake, nxt[t][0].due)))
            wake = nxt[t][0].due, any = 1;
    }
}

void arp_stop(void)
{
    int t;
    for (t = 0; t < TRACKS; t++)
        cur[t].on = nxt[t][0].on = nxt[t][1].on = arp_out[t].set = 0;
    arp_on = arp_first = 0;
}
