/* SPDX-License-Identifier: GPL-2.0-or-later */
/* midi-ar2's arp (mods/midi-ar2/arp.c) on the computer: its settings' packing, each mode's order, and a
 * run's times on a MIDI-machine track, where every note comes out through midi_pend. The clock is
 * played here: a tick is 1/96, and a step is told one step ahead, PLAY's first two at once. */
#include <stdio.h>
#include <string.h>
#define memcpy arp_memcpy
#include "../mods/midi-ar2/arp.c"
#undef memcpy

char midi_arp[1];
volatile struct midi_stats midi_stats;
volatile uint32_t seq_now;
volatile uint16_t sendmidi;
static uint8_t blob[BLOB];
static int bad, got[64], got_n;
static uint32_t at[64], lens[64];
static unsigned fls[64];
int core_store_read(unsigned f, void *i, int x, void *b, unsigned o, unsigned n) { (void)f; (void)i; (void)x; memmove(b, blob + o, n); return (int)n; }
int core_store_write(unsigned f, void *i, int x, const void *b, unsigned o, unsigned n) { (void)f; (void)i; (void)x; memmove(blob + o, b, n); return (int)n; }
void *pattern_item(int p) { (void)p; return blob; }
unsigned short irq_mask(void) { return 0; }
void irq_restore(unsigned short sr) { (void)sr; }
uint32_t len_time(int i, int tps) { (void)tps; return i >= LEN_INF ? NONE : (uint32_t)(i + 2) / 8u * 3u * CORE_SEQ_PULSE; }   /* 6: 3 pulses, 14: 6 */
int fold_note(int n) { return n; }
void own_hold(int t, uint32_t due) { (void)t; (void)due; }
int core_track_play(int t, const struct core_play *p) { (void)t; (void)p; return 0; }
int32_t core_pattern_now(void) { return 0; }
int32_t core_pattern_next(void) { return -1; }
int core_current_pattern(void) { return 0; }
void midi_pend(int t, uint32_t due, uint32_t len, const uint8_t *notes, int n, int vel, unsigned fl)
{
    int k;
    (void)t; (void)vel;
    for (k = 0; k < n && got_n < 64; k++) { at[got_n] = due; lens[got_n] = len; fls[got_n] = fl; got[got_n++] = notes[k]; }
}
static void ok(int c, const char *what) { printf("%s  %s\n", c ? "ok" : "BAD", what); bad |= !c; }

#define STEP (6u * CORE_SEQ_PULSE)
/* trigs: a bit a step; each lasts len; base the queue time of PLAY (the time wraps in the second test) */
static void run16(const struct arp_set *a, unsigned trigs, uint32_t len, unsigned fl, uint32_t base)
{
    static const uint8_t chord[1] = {48};
    int i, s;
    arp_stop();
    got_n = 0;
    for (i = 0; i <= 16 * 24; i++) {
        if (i % 24 == 0)
            for (s = i ? i / 24 + 1 : 0; s <= i / 24 + 1; s++)
                if (s < 16 && trigs >> s & 1)
                    arp_step(3, a, chord, 1, fl, 100, base + (uint32_t)s * STEP, len, 0);
        arp_tick(base + (uint32_t)i * CORE_SEQ_TICK);
    }
}
static int is(const int *want, int n) { int i; if (got_n < n) return 0; for (i = 0; i < n; i++) if (got[i] != want[i]) return 0; return 1; }

int main(void)
{
    struct arp_set a, b;
    int i, m, same = 1;
    arp_read(0, 0, &a);
    ok(a.mode == 0 && a.spd == 6 && a.len == 6 && a.rng == 1 && !a.leg && a.steps == 16 && !a.no[0] && !a.off[15], "all zeros are the defaults");
    for (i = 0; i < 4000; i++) {
        memset(&a, 0, sizeof a);
        a.mode = (uint8_t)rnd(ARP_MODES); a.rng = (uint8_t)(1 + rnd(8)); a.leg = (uint8_t)rnd(2);
        a.spd = (uint8_t)(1 + rnd(127)); a.len = (uint8_t)rnd(128); a.steps = (uint8_t)(1 + rnd(16));
        for (m = 0; m < 3; m++) a.no[m] = (int8_t)((int)rnd(128) - 64);
        for (m = 0; m < 16; m++) a.off[m] = (int8_t)((int)rnd(128) - 64);
        arp_write(0, 0, &a); arp_read(0, 0, &b);
        same &= a.mode == b.mode && a.rng == b.rng && a.leg == b.leg && a.spd == b.spd && a.len == b.len && a.steps == b.steps
                && !memcmp(a.no, b.no, 3) && !memcmp(a.off, b.off, 16);
    }
    ok(same, "4000 random settings come back as written");
    memset(&a, 0, sizeof a);
    a.spd = 6; a.len = 6; a.rng = 2; a.steps = 16; a.no[0] = 7; a.no[1] = 3;
    {
        static const int thr[] = {48, 55, 51, 60, 67, 63, 48}, up[] = {48, 51, 55, 60, 63, 67, 48}, dn[] = {55, 51, 48, 67, 63, 60, 55},
                         cyc[] = {48, 51, 55, 51, 60, 63, 67, 63, 48}, cyd[] = {55, 51, 48, 51, 67, 63, 60, 63, 55}, ply[] = {48, 60, 48};
        a.mode = ARP_THR; run16(&a, 1, 16 * STEP, 0, 0); ok(is(thr, 7) && got_n == 16, "THR: as entered, up an octave, then again");
        for (i = 0, same = 1; i < 16; i++) same &= at[i] == (uint32_t)i * STEP && lens[i] == STEP / 2;
        ok(same, "a note a 1/16, each half of it long");
        a.mode = ARP_UP; run16(&a, 1, 16 * STEP, 0, 0); ok(is(up, 7), "UP");
        a.mode = ARP_DWN; run16(&a, 1, 16 * STEP, 0, 0); ok(is(dn, 7), "DWN");
        a.mode = ARP_CYC; run16(&a, 1, 16 * STEP, 0, 0); ok(is(cyc, 9), "CYC");
        a.mode = ARP_CYD; run16(&a, 1, 16 * STEP, 0, 0); ok(is(cyd, 9), "CYD");
        a.mode = ARP_PLY; run16(&a, 1, 16 * STEP, 0, 0); ok(is(ply, 3), "PLY: the step's own notes");
        a.mode = ARP_SHF; run16(&a, 1, 16 * STEP, 0, 0);
        for (i = 0, same = got_n == 16; i < 15; i += 3) same &= got[i] + got[i + 1] + got[i + 2] == (i / 3 % 2 ? 190 : 154);
        ok(same, "SHF: each note once an octave");
        a.mode = ARP_RND; run16(&a, 1, 16 * STEP, 0, 0);
        for (i = 0, same = got_n == 16; i < got_n; i++) { m = got[i] >= 60 ? got[i] - 12 : got[i]; same &= m == 48 || m == 51 || m == 55; }
        ok(same, "RND: only the set's notes");
    }
    a.mode = ARP_UP; a.rng = 1;
    {
        static const int each[] = {48, 51, 55, 48, 51, 55, 48}, again[] = {48, 48, 48}, gap[] = {48, 51, 48, 51};
        a.spd = 12; run16(&a, 0xffff, STEP, 0, 0xffff0000u);
        ok(is(each, 7) && got_n == 16 && at[0] == 0xffff0000u && at[1] == at[0] + STEP, "a trig a step from PLAY on goes on in the cycle, over the time's wrap");
        run16(&a, 0xffff, STEP, FL_RESTART, 0); ok(is(again, 3) && got_n == 16, "ARP RESTART starts it again");
        a.spd = 6; run16(&a, 0x11, 2 * STEP, 0, 0); ok(is(gap, 4) && got_n == 4, "a gap starts it again; a run ends with its trig's length");
        a.leg = 1; a.len = 14; run16(&a, 1, 4 * STEP, 0, 0);
        ok(got_n == 4 && !(fls[0] & FL_LEGATO) && fls[1] & FL_LEGATO && lens[0] > STEP, "LEGATO overlaps the notes");
    }
    return bad;
}
