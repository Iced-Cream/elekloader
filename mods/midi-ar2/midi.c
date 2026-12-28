/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2: chords, absolute pitch, glide, legato and an arp for the Analog
 * Rytm MKII, over MIDI and on the tracks' own voices (poly-seq design.md).
 * This file: the step fields, the MIDI sender and its notes. own.c has the
 * voices, arp.c the arp, ui.c the menu rows.
 *
 * Step fields: midi_ca (root 7 bits, offsets 1..3, 7 bits each, signed),
 * midi_cb (offsets 4..7) and midi_fl (LEGATO, GLIDE, ARP RESTART, PITCH SET).
 * The 56-bit chord is two 28-bit fields because core_store_get_at reads 32
 * bits at most.
 *
 * Note path:
 *   - a sound track: at ev_seq_step its queued trig gets the step's pitch and
 *     marks, or starts an arp. With TRK SEND MIDI stock then queues a MIDI
 *     note as the trig is taken (std_seq_midi, audio interrupt): where the
 *     step may have chord data, or an arp gave the note, this only notes it
 *     down and lets stock's record go to its note-out task. As that task
 *     sends the note-on (std_midi_out), this sends the track's own notes in
 *     its place, on the track's channel to OUTPUT TO, with their own offs,
 *     and later swallows stock's off. The audio interrupt never sends: one
 *     send there took a render past its time (T801);
 *   - a MIDI-machine track (midi_mm, set by midimachine-ar2): at ev_seq_step
 *     the next step's notes are kept with the time stock gave its trig, then
 *     sent from ev_seq_tick.
 * Offs: a pool of notes with the time each ends (the step's LEN through
 * stock's length table; index 127, INF, ends at the track's next trig or at
 * STOP).
 *
 * Time is the trig queue's, not a count of ticks: with an external clock
 * ev_seq_tick comes 24 a quarter instead of 96.
 *
 * CPU: nothing here runs per audio block; the clock's handlers return early
 * while no note, arp or legato step waits.
 */
#include "midi.h"
#include "analog-rytm-mk2/store.h"
#include "analog-rytm-mk2/moments.h"

STORE_FIELD(midi_ca);
STORE_FIELD(midi_cb);
STORE_FIELD(midi_fl);

#define TRACK_REC 0x395u                        /* track t's record: + TRACK_REC * t */
#define TR_NOTE 0x80u                           /* + step: note (MIDI note + 24), -1 the default */
#define TR_VEL 0xc0u                            /* + step: velocity, -1 the default */
#define TR_LEN 0x100u                           /* + step: length index 0..127, -1 the default */
#define TR_DEF_NOTE 0x2c0u
#define TR_DEF_VEL 0x2c1u
#define TR_DEF_LEN 0x2c2u
#define TR_REMAP_N 0x354u
#define TR_REMAP 0x355u
#define TR_LENGTH 0x2c5u
#define TR_SENDMIDI 0x2c8u                      /* nonzero: TRK SEND MIDI */
#define TR_EUCLID 0x2cau
#define TR_EUCLID_MAP 0x2d1u
#define PAT_SCALE 0x14eb9u
#define TRIG_ACCENT 0x0008u                     /* the step's trig word */
#define TRACK_CH ((const volatile uint8_t *)0x4191b074)     /* track's MIDI channel, 16+: none */
#define NOTES_OFF (*(const volatile int32_t *)0x4190b060)   /* stock drops every note while set */
#define ACCENT_WORD(t) (*(const volatile uint16_t *)(0x8000f7f6u + 0x54u * (unsigned)(t)))

#define POOL 96

/* ---- shared with midimachine-ar2 ---- */
/* bit t: track t runs the MIDI machine (midimachine-ar2 writes it at ev_tick) */
volatile uint16_t midi_mm;
/* track t's output on a MIDI-machine track: bits 0..3 channel, bit 4 the
 * channel override on (else the track's stock channel), bits 5..6 ports
 * (1 DIN, 2 USB, 3 both; 0 OUTPUT TO) */
volatile uint8_t midi_route[TRACKS];

volatile struct midi_stats midi_stats;

/* tracks the interrupt handlers act on: MIDI-machine tracks, and SEND MIDI
 * tracks whose playing pattern holds chord data */
static volatile uint16_t active, chordy;
volatile uint16_t sendmidi;
static volatile uint8_t out_ports = 3;          /* OUTPUT TO, read at ev_tick */

struct note {
    uint32_t due;                               /* the time it ends; not used in INF */
    uint8_t state, track, ch, note, vel, port;
};
#define FREE 0
#define ON 2
#define INF 3                                   /* on, ended by the track's next trig */
static struct note pool[POOL];
static int pool_top;                            /* no note is on from here up */
volatile uint32_t seq_now;                      /* the time of the clock's last call */
static uint32_t seq_next;                       /* and of the one after it */
static volatile uint8_t any_due;                /* a note is on or waits: next_due holds */
static volatile uint32_t next_due;
static uint16_t glide_mask;                     /* bit t: CC 65 on sent for track t */

unsigned short irq_mask(void)
{
    unsigned short sr;
    __asm__ volatile("move.w %%sr,%0\n\tmove.w #0x2700,%%sr" : "=d"(sr) : : "memory");
    return sr;
}

void irq_restore(unsigned short sr)
{
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

static volatile unsigned char *track_rec(int p, int t)
{
    return (volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)p + TRACK_REC * (unsigned)t);
}

void *pattern_item(int p)
{
    return (void *)(PATTERNS + PATTERN_SIZE * (unsigned)p);
}

/* the step whose data the trig plays, as trig fire reads it */
static int data_step(int p, int t, int step)
{
    volatile unsigned char *o = (volatile unsigned char *)(PATTERNS + PATTERN_SIZE * (unsigned)p);
    volatile unsigned char *r = track_rec(p, t);
    int n = (signed char)r[TR_REMAP_N], len;
    if (n > 0) {
        step = (signed char)r[TR_REMAP + (unsigned)(step % n)];
        len = (signed char)r[TR_LENGTH];
        if (o[PAT_SCALE] == 1 && len > 1)
            step %= len;
    }
    if (r[TR_EUCLID] == 1)
        step = (signed char)r[TR_EUCLID_MAP + (unsigned)(step & 63)];
    return step;
}

/* ---- the sender: one call per port per message group ---- */

static int send_now(unsigned port, const unsigned char *usb, int ulen, const unsigned char *din, int dlen)
{
    int ok = 1;
    if (port & 2u)                              /* a port that is off loses nothing */
        ok &= core_midi_try_send(ulen, usb) || !core_usb_midi_up();
    if ((port & 1u) && dlen)
        ok &= core_midi_din_try_send(dlen, din) || !core_midi_din_up();
    if (!ok)
        midi_stats.refused++;
    return ok;
}

/* what play() sends for the note-out task, gathered with interrupts masked
 * and sent after: at most a core message a port (core's ring takes 128) */
struct batch {
    unsigned port;
    int ul, dl;
    unsigned char u[126], d[126];
};
static struct batch *batch;                     /* set only while interrupts are masked */

static void batch_send(struct batch *b)
{
    if (b->ul)
        send_now(b->port, b->u, b->ul, b->d, b->dl);
    b->ul = b->dl = 0;
}

static int send(unsigned port, const unsigned char *usb, int ulen, const unsigned char *din, int dlen)
{
    struct batch *b = batch;
    int i;
    if (!b)
        return send_now(port, usb, ulen, din, dlen);
    if (b->ul && (b->port != port || b->ul + ulen > (int)sizeof b->u || b->dl + dlen > (int)sizeof b->d))
        batch_send(b);
    b->port = port;
    for (i = 0; i < ulen; i++)
        b->u[b->ul++] = usb[i];
    for (i = 0; i < dlen; i++)
        b->d[b->dl++] = din[i];
    return 1;
}

/* exported: one message to a track's ports (midimachine-ar2's CCs); 1 sent */
int midi_send_msg(int track, int len, const unsigned char *msg);

static unsigned ports_of(int t)
{
    unsigned r = (unsigned)t < TRACKS ? midi_route[t] >> 5 & 3u : 0;
    return r ? r : out_ports;
}

int midi_channel(int t)
{
    unsigned r = midi_route[t];
    if ((midi_mm >> t & 1u) && (r & 0x10u))
        return (int)(r & 15u);
    return TRACK_CH[t] < 16 ? TRACK_CH[t] : -1;
}

int midi_send_msg(int track, int len, const unsigned char *msg)
{
    if ((unsigned)track >= TRACKS || len < 1)
        return 0;
    return send(ports_of(track), msg, len, msg, len);
}

/* note-ons (or offs as note-on velocity 0) on one channel: USB as whole
 * 3-byte messages, DIN with running status */
static void send_notes(unsigned port, int ch, const uint8_t *notes, const uint8_t *vels, int n)
{
    unsigned char u[3 * NOTES], d[1 + 2 * NOTES];
    int i, ul = 0, dl = 0;
    if (n <= 0 || ch < 0)
        return;
    d[dl++] = (unsigned char)(0x90 | ch);
    for (i = 0; i < n; i++) {
        u[ul++] = (unsigned char)(0x90 | ch);
        u[ul++] = notes[i];
        u[ul++] = vels[i];
        d[dl++] = notes[i];
        d[dl++] = vels[i];
    }
    send(port, u, ul, d, dl);
}

static void send_cc(unsigned port, int ch, int cc, int v)
{
    unsigned char m[3];
    m[0] = (unsigned char)(0xb0 | ch);
    m[1] = (unsigned char)cc;
    m[2] = (unsigned char)v;
    send(port, m, 3, m, 3);
}

/* ---- the pool (callers mask interrupts) ---- */

/* a MIDI-machine track's chord or arp note, waiting for its tick */
struct pend {
    uint32_t due, len;
    uint8_t used, n, vel, ch, port, fl;
    uint8_t notes[NOTES];
};
#define PENDS 3
static struct pend pend[TRACKS][PENDS];
static int pends;                               /* how many are used */

static void wait_for(uint32_t d)
{
    if (!any_due || LATER(next_due, d))
        next_due = d;
    any_due = 1;
}

static void recompute_due(void)
{
    int i, j;
    any_due = 0;
    while (pool_top && pool[pool_top - 1].state == FREE)
        pool_top--;
    for (i = 0; i < pool_top; i++)
        if (pool[i].state == ON)
            wait_for(pool[i].due);
    for (i = 0; pends && i < TRACKS; i++)
        for (j = 0; j < PENDS; j++)
            if (pend[i][j].used)
                wait_for(pend[i][j].due - TICK);    /* a chord goes in the last tick before its time */
}

/* ends the track's notes now: all of them (which -1), or those on one note */
static void end_track(int t, int which)
{
    uint8_t notes[NOTES], zero[NOTES] = {0};
    int i, n = 0, ch = -1;
    unsigned port = 0;
    for (i = 0; i < pool_top; i++) {
        struct note *x = &pool[i];
        if (x->state == FREE || x->track != t || (which >= 0 && x->note != which))
            continue;
        if (n == NOTES || (ch >= 0 && (x->ch != ch || x->port != port))) {
            send_notes(port, ch, notes, zero, n);
            midi_stats.notes_off += (uint32_t)n;
            n = 0;
        }
        ch = x->ch;
        port = x->port;
        notes[n++] = x->note;
        x->state = FREE;
    }
    if (n) {
        send_notes(port, ch, notes, zero, n);
        midi_stats.notes_off += (uint32_t)n;
    }
}

static struct note *take_slot(void)
{
    int i;
    for (i = 0; i < POOL; i++)
        if (pool[i].state == FREE) {
            if (i >= pool_top)
                pool_top = i + 1;
            return &pool[i];
        }
    midi_stats.dropped++;
    return 0;
}

/* ---- a step's chord ---- */

static int sign7(unsigned v)
{
    return (int)(v & 0x40u ? v | ~0x7fu : v);
}

/* the step's notes into out[] (MIDI notes), from its chord data or stock's
 * note alone; returns the count, flags into *fl. stock_note: the MIDI note
 * stock plays (its NOT around the base note) */
static int chord_notes(int p, int t, int s, int stock_note, uint8_t *out, unsigned *fl, int *has)
{
    void *item = pattern_item(p);
    unsigned a = core_store_get_at(STORE(midi_ca), item, t, (unsigned)s);
    unsigned b = core_store_get_at(STORE(midi_cb), item, t, (unsigned)s);
    unsigned f = core_store_get_at(STORE(midi_fl), item, t, (unsigned)s);
    int root, n = 0, k, v, i;
    unsigned off[7];
    *fl = f;
    *has = (a | b | f) != 0;
    root = (f & FL_PITCH) ? (int)(a >> 21 & 127u) : stock_note;
    if (root < 0 || root > 127)
        return 0;
    out[n++] = (uint8_t)root;
    off[0] = a >> 14 & 127u;
    off[1] = a >> 7 & 127u;
    off[2] = a & 127u;
    off[3] = b >> 21 & 127u;
    off[4] = b >> 14 & 127u;
    off[5] = b >> 7 & 127u;
    off[6] = b & 127u;
    for (k = 0; k < 7; k++) {
        if (!off[k])
            continue;
        v = root + sign7(off[k]);
        if (v < 0 || v > 127)
            continue;
        for (i = 0; i < n && out[i] != v; i++)
            ;
        if (i == n)
            out[n++] = (uint8_t)v;
    }
    return n;
}

static int stock_midi_note(volatile unsigned char *r, int ds)
{
    int note = (signed char)r[TR_NOTE + (unsigned)ds];
    if (note == -1)
        note = (signed char)r[TR_DEF_NOTE];
    note -= 24;                                 /* as the note queue does (0x40120074) */
    return note < 0 ? 0 : note > 127 ? 127 : note;
}

static int with_accent(int t, volatile unsigned char *r, int ds, int vel)
{
    unsigned w = (unsigned)r[2 * (unsigned)ds] << 8 | r[2 * (unsigned)ds + 1];
    if (w & TRIG_ACCENT)
        vel += ACCENT_WORD(t) >> 8;
    return vel > 127 ? 127 : vel < 1 ? 1 : vel;
}

static int step_vel(volatile unsigned char *r, int ds)
{
    int v = (signed char)r[TR_VEL + (unsigned)ds];
    return v == -1 ? (signed char)r[TR_DEF_VEL] : v;
}

/* a LEN index in queue time on a track of tps ticks a step; NONE for INF */
uint32_t len_time(int i, int tps)
{
    uint32_t u;
    if (i < 0 || i >= LEN_INF)
        return NONE;
    u = LEN_TABLE[i] / 12;                      /* 225,000: one tick at 24 ticks a step */
    return u > 0x7f000000u / (unsigned)tps ? 0x7f000000u : u * (unsigned)tps;
}

static int step_len(volatile unsigned char *r, int ds)
{
    int i = (signed char)r[TR_LEN + (unsigned)ds];
    return i == -1 ? (signed char)r[TR_DEF_LEN] : i;
}

static const uint8_t tps_of_speed[7] = {12, 16, 24, 32, 48, 96, 192};

static int tps_of(int t)
{
    int s = core_track_speed(t);
    return (unsigned)s < 7 ? tps_of_speed[s] : 24;
}

/* plays a chord on track t now (at), with glide and legato */
static void play(int t, int ch, unsigned port, const uint8_t *notes, int n, int vel, uint32_t len,
                 unsigned fl, uint32_t at)
{
    uint8_t vels[NOTES];
    int i, overlap = (fl & (FL_GLIDE | FL_LEGATO)) != 0;
    if (fl & FL_GLIDE) {
        if (!(glide_mask >> t & 1u))
            send_cc(port, ch, 65, 127);
        glide_mask |= (uint16_t)(1u << t);
    } else if (glide_mask >> t & 1u) {
        send_cc(port, ch, 65, 0);
        glide_mask &= (uint16_t)~(1u << t);
    }
    for (i = 0; i < n; i++) {
        vels[i] = (uint8_t)vel;
        if (!overlap)
            end_track(t, notes[i]);             /* a note still on: its off first, as stock does */
    }
    /* INF notes end at the track's next trig */
    for (i = 0; !overlap && i < pool_top; i++)
        if (pool[i].state == INF && pool[i].track == t)
            end_track(t, pool[i].note);
    send_notes(port, ch, notes, vels, n);
    if (overlap)                                /* the previous notes end after the new ones start */
        for (i = 0; i < pool_top; i++)
            if (pool[i].state != FREE && pool[i].track == t) {
                int j, keep = 0;
                for (j = 0; j < n; j++)
                    keep |= pool[i].note == notes[j];
                if (!keep)
                    end_track(t, pool[i].note);
            }
    midi_stats.chords++;
    midi_stats.notes_on += (uint32_t)n;
    for (i = 0; i < 4; i++)
        midi_stats.last_on[i] = i < n ? (uint32_t)ch << 16 | (uint32_t)notes[i] << 8 | (uint32_t)vel : 0;
    for (i = 0; i < n; i++) {
        struct note *x;
        int j;
        for (j = 0; j < pool_top; j++)              /* a kept (legato) note takes the new length */
            if (pool[j].state != FREE && pool[j].track == t && pool[j].note == notes[i])
                pool[j].state = FREE;
        x = take_slot();
        if (!x)
            break;
        x->state = len == NONE ? INF : ON;
        x->track = (uint8_t)t;
        x->ch = (uint8_t)ch;
        x->note = notes[i];
        x->vel = (uint8_t)vel;
        x->port = (uint8_t)port;
        x->due = at + len;
    }
    recompute_due();
}

/* the voice's range, +-24 semitones, in MIDI notes: past it by octaves */
int fold_note(int n)
{
    while (n < 12)
        n += 12;
    while (n > 60)
        n -= 12;
    return n;
}

/* ---- std_seq_midi: stock queues a sound track's note (audio interrupt) ----
 *
 * This runs in the render that takes the trigs, the longest there is, so it
 * only notes down when, and which tracks may have sent it. The rest is
 * midi_note_out's, in the note-out task, within a block or so. */

struct ask {
    uint32_t at;
    uint16_t m, stop;                           /* the tracks, and stops, as it was asked */
    uint8_t ch, key;                            /* stock's note */
};
#define ASKS 16
static struct ask asks[ASKS];
static volatile unsigned asks_in, asks_out;     /* free-running */
static volatile uint16_t stops;                 /* counts STOPs */
static uint32_t ours[16][4];                    /* a channel's notes whose stock off is to go */

int midi_seq_midi(const uint8_t *msg, unsigned len, unsigned buffer)
{
    unsigned m = (active | arp_on | arp_first) & sendmidi;
    struct ask *q;
    (void)buffer;
    if (!m || len < 3 || !out_ports)            /* OUTPUT TO off: the task sends nothing */
        return 0;
    if (asks_in - asks_out >= ASKS) {           /* the task never sent them */
        midi_stats.dropped++;
        asks_out = asks_in;
    }
    q = &asks[asks_in % ASKS];
    q->at = seq_now;
    q->m = (uint16_t)m;
    q->stop = stops;
    q->ch = msg[0] & 15u;
    q->key = msg[1];
    asks_in++;
    midi_stats.seq_midi++;
    return 0;
}

/* ---- std_midi_out: stock sends a message (its note-out task, for these) ---- */

/* the track of q's that gave the note, *arp set for an arp's; -1 for none,
 * or for two that fit: those are left to stock */
static int asked_by(const struct ask *q, int *arp, struct core_trig_step *ts, int *step)
{
    int t, found = -1;
    for (t = 0; q->m >> t; t++) {
        volatile unsigned char *r;
        struct core_trig_step x;
        int a = 0, s;
        if (!(q->m >> t & 1u) || TRACK_CH[t] != q->ch || !core_trig_step(t, &x))
            continue;
        r = track_rec(x.pattern, t);
        if (!r[TR_SENDMIDI])
            continue;
        s = data_step(x.pattern, t, x.step);
        if (s < 0)
            continue;
        if (arp_out[t].set && arp_out[t].folded == q->key)
            a = 1;
        else {
            void *item = pattern_item(x.pattern);
            int stock = stock_midi_note(r, s);
            if (core_store_get_at(STORE(midi_fl), item, t, (unsigned)s) & FL_PITCH)
                stock = fold_note((int)(core_store_get_at(STORE(midi_ca), item, t, (unsigned)s) >> 21 & 127u));
            if (stock != q->key)
                continue;
        }
        if (found >= 0)
            return -1;
        found = t;
        *arp = a;
        *ts = x;
        *step = s;
    }
    return found;
}

int midi_note_out(const uint8_t *msg, unsigned len, unsigned port)
{
    struct batch b;
    struct ask q;
    struct arp_out o;
    struct core_trig_step ts;
    volatile unsigned char *r;
    unsigned ch, key, i, fl;
    uint32_t bit, *w;
    unsigned short sr;
    int n, t, s, has, vel, arp;
    (void)port;
    if (len != 3 || (msg[0] & 0xf0u) != 0x90u)
        return 0;
    ch = msg[0] & 15u;
    key = msg[1] & 127u;
    w = &ours[ch][key >> 5];
    bit = 1u << (key & 31u);
    if (!msg[2]) {                              /* an off: stock's for a note of ours goes */
        if (!(*w & bit))
            return 0;
        sr = irq_mask();
        *w &= ~bit;
        irq_restore(sr);
        return 1;
    }
    sr = irq_mask();
    *w &= ~bit;
    for (i = asks_out; i != asks_in; i++)
        if (asks[i % ASKS].ch == ch && asks[i % ASKS].key == key)
            break;
    if (i == asks_in) {
        irq_restore(sr);
        return 0;                               /* a pad's, or no track of ours plays */
    }
    q = asks[i % ASKS];
    asks_out = i + 1;                           /* those before it were never sent */
    irq_restore(sr);
    t = asked_by(&q, &arp, &ts, &s);
    if (t < 0)
        return 0;
    if (midi_mm >> t & 1u) {                    /* a MIDI-machine track sends its own */
        sr = irq_mask();
        *w |= bit;
        irq_restore(sr);
        return 1;
    }
    r = track_rec(ts.pattern, t);
    vel = with_accent(t, r, s, msg[2]);
    if (!arp) {
        n = chord_notes(ts.pattern, t, s, (int)key, o.notes, &fl, &has);
        if (!has || n <= 0)
            return 0;                           /* no chord data: stock's note */
        o.n = (uint8_t)n;
        o.fl = (uint8_t)fl;
        o.len = len_time(step_len(r, s), ts.speed < 7 ? tps_of_speed[ts.speed] : 24);
    }
    b.ul = b.dl = 0;
    sr = irq_mask();
    if (stops != q.stop) {
        irq_restore(sr);
        return 0;                               /* STOP came first: stock's note, which stock ends */
    }
    if (arp) {
        o = arp_out[t];
        if (!o.set || o.folded != key) {        /* the clock has given the next one since */
            irq_restore(sr);
            return 0;
        }
        arp_out[t].set = 0;
    }
    batch = &b;
    play(t, (int)ch, out_ports, o.notes, o.n, vel, o.len, o.fl, q.at);
    batch = 0;
    *w |= bit;
    irq_restore(sr);
    batch_send(&b);
    if (stops != q.stop) {                      /* its offs may have gone before the notes */
        uint8_t zero[NOTES] = {0};
        send_notes(out_ports, (int)ch, o.notes, zero, o.n);
    }
    return 1;
}

/* ---- ev_seq_step: the tracks' next steps (clock interrupt) ---- */

void midi_pend(int t, uint32_t due, uint32_t len, const uint8_t *notes, int n, int vel, unsigned fl)
{
    int k, i, ch = midi_channel(t);
    struct pend *q;
    unsigned short sr;
    if (ch < 0 || n <= 0)
        return;
    sr = irq_mask();
    for (k = 0; k < PENDS && pend[t][k].used; k++)
        ;
    if (k == PENDS)
        midi_stats.dropped++;
    else {
        q = &pend[t][k];
        for (i = 0; i < n; i++)
            q->notes[i] = notes[i];
        q->due = due;
        q->len = len;
        q->n = (uint8_t)n;
        q->vel = (uint8_t)vel;
        q->ch = (uint8_t)ch;
        q->port = (uint8_t)ports_of(t);
        q->fl = (uint8_t)fl;
        q->used = 1;
        pends++;
        wait_for(due - TICK);
    }
    irq_restore(sr);
}

/* the step ev_seq_step tells of on track t, where core no longer knows its
 * trig: 1 and its pattern, step and time */
static int coming(int t, uint32_t steps, struct core_trig_queued *q)
{
    int p = core_pattern_now(), s = 0, len, tps = tps_of(t);
    if (!(steps & CORE_SEQ_FIRST)) {
        len = core_track_length(t);
        s = core_track_step(t) + 1;
        if (len > 0 && s >= len) {
            s = 0;
            if (core_pattern_next() >= 0)
                p = core_pattern_next();
        }
    }
    if ((unsigned)p >= 128)
        return 0;
    q->pattern = (int8_t)p;
    q->step = (int8_t)s;
    q->speed = (int8_t)core_track_speed(t);
    q->due = seq_next;
    if (!(steps & CORE_SEQ_FIRST))
        q->due += (uint32_t)tps * TICK + (uint32_t)(core_step_delay(p, t, s) * tps / 256 * (int32_t)(TICK / 256));
    return 1;
}

/* the step of track t whose trig q is: MIDI notes, a pitch and marks for its
 * voice, or an arp. play: PLAY's first step, in ev_play */
static void step(int t, struct core_trig_queued *q, int mm, int play)
{
    const struct arp_set *a;
    int p = q->pattern, ds, n, has, vel, note, tps;
    unsigned fl;
    uint32_t len;
    uint8_t notes[NOTES];
    volatile unsigned char *r = track_rec(p, t);
    ds = data_step(p, t, q->step);
    if (ds < 0 || core_step_trig(p, t, q->step) != CORE_STEP_NOTE)
        return;
    a = arp_for(p, t);
    if (mm)
        midi_stats.mm_trigs++;
    else if (!a) {                              /* a voice's step: most have nothing of ours */
        fl = core_store_get_at(STORE(midi_fl), pattern_item(p), t, (unsigned)ds);
        if (!(fl & (FL_LEGATO | FL_GLIDE | FL_PITCH)))
            return;
        own_step(t, q, fl, (int)(core_store_get_at(STORE(midi_ca), pattern_item(p), t, (unsigned)ds) >> 21 & 127u));
        if ((fl & FL_LEGATO) && !play)
            own_hold(t, q->due);
        return;
    }
    note = stock_midi_note(r, ds);
    n = chord_notes(p, t, ds, note, notes, &fl, &has);
    if (n <= 0)
        return;
    tps = (unsigned)q->speed < 7 ? tps_of_speed[q->speed] : 24;
    vel = mm ? with_accent(t, r, ds, step_vel(r, ds)) : q->rec->vel >> 8;
    if (!a) {
        midi_pend(t, q->due, len_time(step_len(r, ds), tps), notes, n, vel, fl);
        return;
    }
    len = mm ? len_time(step_len(r, ds), tps) : q->rec->length ? q->rec->length * 2 : NONE;
    if (play) {
        arp_play(t, a, notes, n, fl, vel, len, q);
        return;
    }
    if (fl & FL_LEGATO && !mm)
        own_hold(t, q->due);
    arp_step(t, a, notes, n, fl, vel, q->due, len, mm ? 0 : q);
}

/* ev_play: PLAY's first step on the sound tracks. Its trigs are due one audio
 * block after PLAY, before ev_seq_step can be sure to change them */
void midi_play(void)
{
    struct core_trig_queued q;
    int t;
    for (t = 0; t < TRACKS; t++)
        if (!(midi_mm >> t & 1u) && core_play_trig(t, &q))
            step(t, &q, 0, 1);
}

void midi_seq_step(uint32_t steps, uint32_t trigs)
{
    int t;
    trigs &= (1u << TRACKS) - 1;
    if (steps & CORE_SEQ_FIRST) {               /* the sound tracks' are done: midi_play */
        arp_go();
        trigs &= midi_mm;
    }
    for (t = 0; trigs; t++, trigs >>= 1) {
        struct core_trig_queued q;
        int mm = midi_mm >> t & 1;
        if (!(trigs & 1u))
            continue;
        if (core_trig_queued(t, &q) || (mm && coming(t, steps, &q)))
            step(t, &q, mm, 0);                 /* else a voice has it already: it plays as stock's */
    }
}

/* a note whose track's next one, an arp's, is to start before it ends, and
 * waits for the note-out task still: its off comes after that, if it is not
 * more than two pulses late (its trig was not taken) */
static int overlaps(const struct note *x)
{
    const struct arp_out *o = &arp_out[x->track];
    return o->set && (o->fl & (FL_GLIDE | FL_LEGATO)) && LATER(x->due + 2 * CORE_SEQ_PULSE, seq_now);
}

/* ---- ev_seq_tick: due chords and offs, the arps, the held notes (clock interrupt) ---- */

void midi_seq_tick(void)
{
    int i, j;
    unsigned short sr;
    uint32_t next = core_seq_time(), past = next - seq_next;
    if (past - 1u >= CORE_SEQ_PULSE)            /* the time jumped: PLAY, or the first call */
        past = TICK;
    seq_next = next;
    seq_now = next - past;
    arp_tick(next);
    own_tick(next);
    if (!any_due || LATER(next_due, seq_now))
        return;
    sr = irq_mask();
    for (i = 0; i < TRACKS; i++)
        for (j = 0; j < PENDS; j++) {
            struct pend *q = &pend[i][j];
            if (q->used && !LATER(q->due - TICK, seq_now)) {
                q->used = 0;
                pends--;
                if (!NOTES_OFF)
                    play(i, q->ch, q->port, q->notes, q->n, q->vel, q->len, q->fl, seq_now);
            }
        }
    for (i = 0; i < pool_top; i++) {
        struct note *x = &pool[i];
        if (x->state == ON && !LATER(x->due, seq_now) && !overlaps(x)) {
            uint8_t z = 0;
            x->state = FREE;
            send_notes(x->port, x->ch, &x->note, &z, 1);
            midi_stats.notes_off++;
        }
    }
    recompute_due();
    irq_restore(sr);
}

/* ---- ev_transport: STOP ends every note (clock interrupt) ---- */

void midi_transport(int32_t state)
{
    int i, j;
    unsigned short sr;
    if (state == 1)
        return;
    arp_stop();
    own_stop();
    sr = irq_mask();
    for (i = 0; i < TRACKS; i++) {
        for (j = 0; j < PENDS; j++)
            pend[i][j].used = 0;
        end_track(i, -1);
        if (glide_mask >> i & 1u) {
            int ch = midi_channel(i);
            if (ch >= 0)
                send_cc(ports_of(i), ch, 65, 0);
        }
    }
    glide_mask = 0;
    pends = 0;
    asks_out = asks_in;                         /* a note not played yet goes out as stock's, and ends as it */
    stops++;
    recompute_due();
    irq_restore(sr);
}

/* ---- ev_tick (UI task): the masks the handlers test ---- */

static unsigned stock_out_ports(void)
{
    unsigned s = ((unsigned (*)(void))0x4017fa0a)();
    s = ((unsigned (*)(unsigned))0x400ae49e)(s);
    return ((unsigned (*)(unsigned))0x400b55b6)(s) & 3u;  /* PORT_DIN 1, PORT_USB 2 (stdmidi.c's out_bits) */
}

static int scan_p = -1, scan_t, scan_s, glide_t;
static uint16_t scan_found;

void midi_tick(void *ctrl)
{
    int p = core_pattern_now(), t, s;
    uint16_t sm = 0;
    void *item;
    (void)ctrl;
    midi_stats.magic = 0x4d494432u;
    arp_refresh();
    glide_t = (glide_t + 1) % TRACKS;           /* a sound loaded, pasted or turned elsewhere */
    glide_refresh(glide_t);
    if (p < 0)
        p = core_current_pattern();
    if ((unsigned)p >= 128) {
        active = midi_mm;
        return;
    }
    for (t = 0; t < TRACKS; t++)
        if (track_rec(p, t)[TR_SENDMIDI])
            sm |= (uint16_t)(1u << t);
    sendmidi = sm;
    if (!sm) {                                  /* nothing sends MIDI: no scan, no port read */
        scan_p = -1;                            /* a track turned on later is scanned afresh */
        active = midi_mm;
        if (midi_mm)
            out_ports = (uint8_t)stock_out_ports();
        return;
    }
    out_ports = (uint8_t)stock_out_ports();
    if (p != scan_p) {                          /* a new pattern: every track may hold data */
        scan_p = p;
        chordy = (1u << TRACKS) - 1;
        scan_s = 0;
        scan_found = 0;
    }
    if (!(sm >> scan_t & 1u)) {                 /* only SEND MIDI tracks are scanned */
        for (t = 1; t <= TRACKS; t++)
            if (sm >> ((scan_t + t) % TRACKS) & 1u)
                break;
        scan_t = (scan_t + t) % TRACKS;
        scan_s = 0;
    }
    /* 8 steps of one track a tick: a track's bit clears after a whole pass
     * finds nothing, and sets at once when a step holds data */
    item = pattern_item(p);
    for (s = scan_s; s < scan_s + 8; s++)
        if (core_store_get_at(STORE(midi_ca), item, scan_t, (unsigned)s)
            | core_store_get_at(STORE(midi_cb), item, scan_t, (unsigned)s)
            | core_store_get_at(STORE(midi_fl), item, scan_t, (unsigned)s))
            scan_found |= (uint16_t)(1u << scan_t);
    scan_s += 8;
    if (scan_s >= 64) {
        if (scan_found >> scan_t & 1u)
            chordy |= (uint16_t)(1u << scan_t);
        else
            chordy &= (uint16_t)~(1u << scan_t);
        scan_found &= (uint16_t)~(1u << scan_t);
        scan_s = 0;
        scan_t = (scan_t + 1) % TRACKS;
    }
    active = (uint16_t)(midi_mm | (sendmidi & chordy));
    midi_stats.active = active;
    midi_stats.sendmidi = sendmidi;
    midi_stats.chordy = chordy;
    midi_stats.mm = midi_mm;
}

/* ---- SETTINGS > MIDI CHORD TEST: a fixed set of chords on the current
 * track's trigs of the current pattern, for the emulator gate (chord entry
 * by pads and MIDI comes in the next build) ---- */

static unsigned enc7(int v)
{
    return (unsigned)v & 127u;
}

void midi_test_select(void)
{
    int p = core_current_pattern(), t = core_current_track(), s, k = 0;
    void *item;
    if ((unsigned)p >= 128 || (unsigned)t >= TRACKS)
        return;
    item = pattern_item(p);
    for (s = 0; s < 64; s++) {
        unsigned a = 0, b = 0, f = 0;
        if (core_step_trig(p, t, s) != CORE_STEP_NOTE)
            continue;
        switch (k++ % 4) {                      /* by the trig's order on the track */
        case 0:                                 /* major triad on stock's note */
            a = enc7(4) << 14 | enc7(7) << 7;
            break;
        case 1:                                 /* minor 7th */
            a = enc7(3) << 14 | enc7(7) << 7 | enc7(10);
            break;
        case 2:                                 /* absolute C5 + octaves either side, PITCH SET */
            a = 72u << 21 | enc7(-12) << 14 | enc7(12) << 7;
            f = FL_PITCH;
            break;
        case 3:                                 /* fifth with GLIDE; 8 notes on step 4 */
            a = enc7(7) << 14 | enc7(12) << 7 | enc7(16);
            b = enc7(19) << 21 | enc7(24) << 14 | enc7(28) << 7 | enc7(31);
            f = FL_GLIDE;
            break;
        }
        core_store_set_at(STORE(midi_ca), item, t, (unsigned)s, a);
        core_store_set_at(STORE(midi_cb), item, t, (unsigned)s, b);
        core_store_set_at(STORE(midi_fl), item, t, (unsigned)s, f);
    }
    chordy |= (uint16_t)(1u << t);
    core_project_edited();
}

/* SETTINGS > MIDI STEP TEST: the step flags, by the trig's order: none,
 * LEGATO, GLIDE, PITCH SET with both */
void midi_steps_select(void)
{
    static const uint8_t f[4] = {0, FL_LEGATO, FL_GLIDE, FL_PITCH | FL_LEGATO | FL_GLIDE};
    int p = core_current_pattern(), t = core_current_track(), s, k = 0;
    void *item;
    if ((unsigned)p >= 128 || (unsigned)t >= TRACKS)
        return;
    item = pattern_item(p);
    for (s = 0; s < 64; s++) {
        if (core_step_trig(p, t, s) != CORE_STEP_NOTE)
            continue;
        core_store_set_at(STORE(midi_ca), item, t, (unsigned)s, (k & 3) == 3 ? 72u << 21 : 0);
        core_store_set_at(STORE(midi_cb), item, t, (unsigned)s, 0);
        core_store_set_at(STORE(midi_fl), item, t, (unsigned)s, f[k++ & 3]);
    }
    chordy |= (uint16_t)(1u << t);
    core_project_edited();
}
