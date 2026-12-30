# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's core_midi_try_send (mods/core-ar2/moments.c), run in unicorn (ColdFire V4e) while stock sends a
long SysEx: stock gives its sender's mutex between two calls of 0x90 bytes, and only the framing state tells that
its message is still open. A mod's message sent there ends stock's, and the sender skips the rest. The stand-in for
stock is tests/fixtures/core-ar2-usb-send. Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the unicorn
module; without them every test is skipped, not passed."""
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import CORE, ROOT, STACK, Image, R, _tools      # noqa: E402

FIX = os.path.join(ROOT, 'tests', 'fixtures', 'core-ar2-usb-send')
CALLS = {0x400029e0: 'stock_send', 0x4000119c: 'stock_try_lock', 0x400011ee: 'stock_give', 0x400857ca: 'stock_general'}
APP = 0x419f28a8                                # the project model, which the long send wants made
PORT_STATE, REQ_FREE = 0x413db254, 0x413db390
USB_ON, REQUESTS = 0xfc0b01c4, 0x413db800
REPLY = b'\xf0' + bytes(i % 0x7f for i in range(1, 700)) + b'\xf7'
MSG = bytes.fromhex('f07d4558010203f7')


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class UsbSend(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.img = Image([os.path.join(FIX, 'harness.s'), os.path.join(FIX, 'stock.c'),
                         os.path.join(CORE, 'moments.c'), os.path.join(CORE, 'sysexend.c')])

    def go(self, cut_at, from_irq, reply=REPLY, busy=0, **more):
        """the reply with MSG tried after byte cut_at: core's answer, what the host got, MIRQ's counts"""
        img = self.img
        uc = img.machine()
        for page in (0x40000000, 0x40001000, 0x40002000, 0x413db000, 0x42f67000, 0x40085000, 0x419f2000, 0xfc070000, 0xfc0b0000):
            uc.mem_map(page, 0x1000)
        for at, name in CALLS.items():
            uc.mem_write(at, struct.pack('>HI', 0x4ef9, img.sym[name]))
        uc.mem_write(PORT_STATE, struct.pack('>I', 1))
        uc.mem_write(USB_ON, struct.pack('>I', 1))
        uc.mem_write(REQ_FREE, struct.pack('>I', REQUESTS))
        for i in range(4):                      # free requests of one 0x100-byte transfer each, linked at +0x34
            r = REQUESTS + 0x40 * i
            uc.mem_write(r + 4, struct.pack('>I', 0x100 << 16 | 0x8000 | (0x80 if busy and i == 0 else 0)))
            uc.mem_write(r + 0x34, struct.pack('>I', r + 0x40 if i < 3 else 0))
        uc.mem_write(APP, struct.pack('>I', 1))
        uc.mem_write(img.sym['reply'], reply)
        uc.mem_write(img.sym['msg'], MSG)
        for name, v in (('reply_len', len(reply)), ('msg_len', len(MSG)), ('cut_at', cut_at), ('from_irq', from_irq), *more.items()):
            img.put(uc, name, v)
        uc.reg_write(R.UC_M68K_REG_SR, 0x2000)          # a task; the switch gives A7 a stack of its own
        uc.reg_write(R.UC_M68K_REG_A7, STACK)
        uc.emu_start(img.sym['_start'], img.sym['done'], count=400000)
        self.sent, self.dests = img.get(uc, 'sent'), img.get(uc, 'dests')
        got = bytes(uc.mem_read(img.sym['host'], img.get(uc, 'host_len')))
        now, queued, drained, refused = img.get(uc, 'core_midi_irq', 4, off=4)
        return img.get(uc, 'answer'), got, (now, queued, drained, refused)

    def test_an_interrupts_message_waits_for_stocks_open_sysex(self):
        for cut in (0x90, 0x120, 0x240):
            answer, got, counts = self.go(cut, 1)
            self.assertEqual(got, REPLY + MSG)
            self.assertEqual((answer, counts), (1, (0, 1, 1, 0)))

    def test_a_tasks_message_is_refused_while_stocks_sysex_is_open(self):
        answer, got, _ = self.go(0x120, 0)
        self.assertEqual((answer, got), (0, REPLY))

    def test_with_nothing_open_it_goes_at_once(self):
        short = REPLY[:0x8f] + b'\xf7'
        self.assertEqual(self.go(0x90, 1, short), (1, short + MSG, (1, 0, 0, 0)))
        self.assertEqual(self.go(0x90, 0, short)[:2], (1, short + MSG))

    def test_a_busy_first_request_makes_it_wait(self):
        """stock's pop (0x40003a10) spins while the head's token has bit 7, in the long's last byte"""
        short = REPLY[:0x8f] + b'\xf7'
        self.assertEqual(self.go(0x90, 1, short, busy=1), (1, short, (0, 1, 0, 0)))
        self.assertEqual(self.go(0x90, 0, short, busy=1)[:2], (0, short))

    def cancelled(self, stop_in, cores=1, flush=0x120, reply=REPLY):
        """SYSEX SEND with NO pressed during its call number stop_in, then MSG"""
        return self.go(0, 1, reply, flush=flush, stop_in=stop_in, cores=cores)

    def test_stocks_cancelled_sysex_send_holds_a_mods_message_back(self):
        """what core_sysex_long is there for: no F7, so the message waits, and nothing ends the wait"""
        self.assertEqual(self.cancelled(3, cores=0), (1, REPLY[:3 * 0x90], (0, 1, 0, 0)))

    def test_a_cancelled_sysex_send_ends_its_sysex(self):
        for calls in (1, 2, 3, 4):              # inside a flush of the writer and at its end
            self.assertEqual(self.cancelled(calls), (1, REPLY[:calls * 0x90] + b'\xf7' + MSG, (1, 0, 0, 0)))
            self.assertEqual((self.sent, self.dests), (0, 1 << 2))

    def test_a_sysex_send_that_was_all_sent_gets_no_second_f7(self):
        self.assertEqual(self.cancelled(5), (1, REPLY + MSG, (1, 0, 0, 0)))     # NO during the last call
        self.assertEqual(self.cancelled(0), (1, REPLY + MSG, (1, 0, 0, 0)))     # no NO
        self.assertEqual(self.sent, 1)


if __name__ == '__main__':
    unittest.main()
