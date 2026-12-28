# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's core_midi_try_send (mods/core-ar2/moments.c), built for the computer with
tests/core_ar2_midisend_host.c: a message that can't go out at once, from a task or an interrupt,
waits in core's ring and leaves in order; only a port that is down, a message too long for the ring
or a full ring refuses.

    python tests/test_core_ar2_midisend.py

Needs a C compiler (cc)."""
import os
import re
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(HERE), 'mods', 'core-ar2', 'moments.c')

HEAD = '''#include <stdint.h>
extern int port_state, tx_level, tx_at, irq, try_lock(void *);
extern unsigned usb_on, tx_owner, timer;
extern unsigned char tx_sysex, *req_free;
void give(void *), sender(int, const unsigned char *);
#define TX_MUTEX ((void *)0)
#define TX_OWNER tx_owner
#define TRY_LOCK try_lock
#define GIVE give
#define SEND sender
#define PORT_STATE port_state
#define USB_ON usb_on
#define TX_SYSEX tx_sysex
#define TX_LEVEL tx_level
#define TX_AT tx_at
#define REQ_FREE req_free
#define DTCN0 timer
#define REQ_NEXT 0x34
#define TX_ROOM 0xffb
static unsigned short irq_mask(void) { return 0; }
static void irq_restore(unsigned short sr) { (void)sr; }
static int in_interrupt(void) { return irq; }
static unsigned short irq_raise5(void) { return 0; }
'''


def sender_source():
    """moments.c's sender, without its hardware addresses and status register code"""
    with open(SRC, encoding='utf-8') as fh:
        s = fh.read()
    s = s[s.index('/* ---- core_usb_midi_up, core_midi_try_send ---- */'):s.index('/* ---- ev_kit and ev_project_slot')]
    s, n = re.subn(r'#define DTCN0 .*\n', '', s)
    assert n == 1
    s, n = re.subn(r'static unsigned short irq_raise5\(void\)\n\{.*?\n\}\n', '', s, flags=re.S)
    assert n == 1 and '__asm__' not in s
    return HEAD + s


def test_core_ar2_midisend():
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, 'send.c'), os.path.join(d, 'host')
        with open(src, 'w', encoding='utf-8') as fh:
            fh.write(sender_source())
        subprocess.run([os.environ.get('CC', 'cc'), '-O1', '-Wall', '-Wno-unused-function', '-o', exe, src,
                        os.path.join(HERE, 'core_ar2_midisend_host.c')], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    assert r.returncode == 0, r.stdout + r.stderr
    print('core_midi_try_send:', r.stdout.strip())


if __name__ == '__main__':
    test_core_ar2_midisend()
