# SPDX-License-Identifier: GPL-2.0-or-later
"""core-a4mk2's core_sysex_long (mods/core-a4mk2/sysexend.c) with core_midi_try_send (send.c), run in unicorn
(ColdFire V4e): a SYSEX SEND cancelled between two of stock's 0x90-byte calls gets its F7, so a mod's message goes
out after it. The stand-in for stock is tests/fixtures/core-a4mk2-usb-send. Needs the m68k-linux-gnu toolchain (or
ELEKLOADER_CROSS) and the unicorn module; without them every test is skipped, not passed."""
import os
import struct
import sys
import unittest

try:
    from unicorn import m68k_const as R
except ImportError:          # pragma: no cover
    R = None

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import ROOT, STACK, Image, _tools      # noqa: E402

CORE = os.path.join(ROOT, 'mods', 'core-a4mk2')
FIX = os.path.join(ROOT, 'tests', 'fixtures', 'core-a4mk2-usb-send')
CALLS = {0x40003578: 'stock_send', 0x40001d34: 'stock_try_lock', 0x40001d86: 'stock_give', 0x400687aa: 'stock_general'}
APP = 0x418717c8                                # the project model, which the long send wants made
PORT_STATE, REQ_FREE = 0x4133db58, 0x4133dc94
USB_ON, REQUESTS = 0xfc0b01c4, 0x4133d800
REPLY = b'\xf0' + bytes(i % 0x7f for i in range(1, 700)) + b'\xf7'
MSG = bytes.fromhex('f07d4558010203f7')


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class UsbSend(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.img = Image([os.path.join(FIX, 'harness.s'), os.path.join(FIX, 'stock.c'),
                         os.path.join(CORE, 'send.c'), os.path.join(CORE, 'sysexend.c')])

    def cancelled(self, stop_in, cores=1, flush=0x120, app=1):
        """SYSEX SEND with NO pressed during its call number stop_in, then MSG from an interrupt: core's answer,
        what the host got, MIRQ's counts"""
        img = self.img
        uc = img.machine()
        for page in (0x40001000, 0x40003000, 0x40068000, 0x4133d000, 0x41871000, 0x4287c000, 0xfc070000, 0xfc0b0000):
            uc.mem_map(page, 0x1000)
        for at, name in CALLS.items():
            uc.mem_write(at, struct.pack('>HI', 0x4ef9, img.sym[name]))
        uc.mem_write(PORT_STATE, struct.pack('>I', 1))
        uc.mem_write(USB_ON, struct.pack('>I', 1))
        uc.mem_write(REQ_FREE, struct.pack('>I', REQUESTS))
        for i in range(4):                      # free requests, linked at +0x34
            r = REQUESTS + 0x40 * i
            uc.mem_write(r + 4, struct.pack('>I', 0x100 << 16 | 0x8000))
            uc.mem_write(r + 0x34, struct.pack('>I', r + 0x40 if i < 3 else 0))
        uc.mem_write(APP, struct.pack('>I', app))
        uc.mem_write(img.sym['reply'], REPLY)
        uc.mem_write(img.sym['msg'], MSG)
        for name, v in (('reply_len', len(REPLY)), ('msg_len', len(MSG)), ('stop_in', stop_in), ('cores', cores),
                        ('flush', flush)):
            img.put(uc, name, v)
        uc.reg_write(R.UC_M68K_REG_SR, 0x2000)          # a task; the switch gives A7 a stack of its own
        uc.reg_write(R.UC_M68K_REG_A7, STACK)
        uc.emu_start(img.sym['_start'], img.sym['done'], count=400000)
        self.sent, self.dests = img.get(uc, 'sent'), img.get(uc, 'dests')
        got = bytes(uc.mem_read(img.sym['host'], img.get(uc, 'host_len')))
        return img.get(uc, 'answer'), got, img.get(uc, 'core_midi_irq', 4, off=4)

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

    def test_nothing_goes_before_the_project_model_is_made(self):
        self.assertEqual(self.cancelled(0, app=0), (1, MSG, (1, 0, 0, 0)))
        self.assertEqual(self.sent, 0)


if __name__ == '__main__':
    unittest.main()
