/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core-ar2's core_midi_try_send (moments.c) on the computer: test_core_ar2_midisend.py
 * builds it with stock's sender, mutex and port state as the variables below. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int port_state = 1, tx_level, tx_at, other_task, irq;
unsigned usb_on = 1, tx_owner, timer;
unsigned char tx_sysex, request[2][0x40], *req_free;
static unsigned char out[4096];
static int n_out;

int try_lock(void *m) { (void)m; if (other_task) return 0; assert(!tx_owner); tx_owner = 1; return 1; }
void give(void *m) { (void)m; assert(tx_owner == 1); tx_owner = 0; }
void sender(int len, const unsigned char *m)
{
    assert(tx_owner != 2);                      /* never beside another task's send */
    memcpy(out + n_out, m, (size_t)len);
    n_out += len;
}

int core_midi_try_send(int len, const unsigned char *msg);
void core_midi_irq_drain(void);

static void hold(int on) { other_task = on; tx_owner = on ? 2 : 0; }
static int note(int k, int from_irq)
{
    unsigned char m[3] = {0x90, (unsigned char)k, 100};
    int r;
    irq = from_irq;
    r = core_midi_try_send(3, m);
    irq = 0;
    return r;
}
static void tick(void) { irq = 1; core_midi_irq_drain(); irq = 0; }
static void expect(const char *what, int n, const int *keys)
{
    int i, ok = n_out == 3 * n;
    for (i = 0; ok && i < n; i++)
        ok = out[3 * i + 1] == keys[i];
    if (!ok) {
        printf("%s: %d bytes out, first key %d\n", what, n_out, out[1]);
        assert(0);
    }
    n_out = 0;
}
#define EXPECT(what, ...) do { int k[] = {__VA_ARGS__}; expect(what, sizeof k / sizeof *k, k); } while (0)

int main(void)
{
    unsigned char sx[200] = {0xf0};
    int i, n;
    *(unsigned char **)(request[0] + 0x34) = request[1];
    req_free = request[0];

    assert(note(1, 0) == 1); EXPECT("free", 1);

    /* another task in the sender, nothing waiting: kept, sent in order by the next tick */
    hold(1);
    assert(note(1, 0) == 1); assert(note(2, 1) == 1); assert(note(3, 0) == 1);
    tick(); assert(n_out == 0);
    hold(0);
    tick(); EXPECT("held, then the tick", 1, 2, 3);

    /* or by the next message, which stays behind them */
    hold(1); assert(note(1, 0) == 1); hold(0);
    assert(note(2, 0) == 1); EXPECT("held, then a task's", 1, 2);

    /* a stock SysEx under way, a full buffer, no request free */
    tx_sysex = 0xf0; assert(note(1, 0) == 1); assert(n_out == 0); tx_sysex = 0; tick(); EXPECT("sysex", 1);
    tx_level = 0xff8; assert(note(1, 0) == 1); assert(n_out == 0); tx_level = 0; tick(); EXPECT("full", 1);
    req_free = 0; assert(note(1, 0) == 1); assert(n_out == 0); req_free = request[0]; tick(); EXPECT("requests", 1);

    /* the port down: refused, nothing kept */
    port_state = 0; assert(note(1, 0) == 0); hold(1); assert(note(1, 0) == 0); hold(0); port_state = 1;
    usb_on = 0; assert(note(1, 0) == 0); usb_on = 1;
    tick(); assert(n_out == 0);

    /* a message too long for the ring is refused when it can't go at once (telos.c tries again) */
    sx[199] = 0xf7;
    hold(1); assert(core_midi_try_send(200, sx) == 0); hold(0);
    assert(core_midi_try_send(200, sx) == 1 && n_out == 200); n_out = 0;

    /* the ring full: refused, and what is in it goes out whole */
    hold(1);
    for (n = 0; note(n & 127, 0); n++)
        assert(n < 1000);
    hold(0);
    assert(n == 256);
    tick(); assert(n_out == 3 * n);
    for (i = 0; i < n; i++)
        assert(out[3 * i] == 0x90 && out[3 * i + 1] == (i & 127));
    puts("ok");
    return 0;
}
