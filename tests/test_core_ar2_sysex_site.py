# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's site at stock's SysEx router (mods/core-ar2/moments.s, 0x40083dd8), run in unicorn: a message no mod takes
goes on to stock with its arguments, one taken does not, and with items noted (core_ext_keep) stock's router is called
and the items get their handles back after it (core_ext_rx_done), with the stack and stock's registers as they were.
Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the unicorn module; without them it is skipped, not passed."""
import os
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import CORE, STACK, Image, R, _tools      # noqa: E402

END, LOG = 0x90000, 0x91000
FAKES = """
        .text
        .globl core_sysex_in, core_ext_rx_done, core_ext_rx_n
core_sysex_in:                  | logs 1 and its arguments; takes the message when LOG + 4 says so
        move.l  #1,%d0
        bsr.s   log
        move.l  4(%sp),%d0
        bsr.s   log
        move.l  0x91004,%d0
        rts
core_ext_rx_done:
        move.l  #3,%d0
        bsr.s   log
        clr.l   core_ext_rx_n
        rts
log:    move.l  0x91000,%a0
        move.l  %d0,(%a0)+
        move.l  %a0,0x91000
        rts
        .data
core_ext_rx_n: .long 0
"""
STOCK = """
        .text                   | the router after its first two instructions: logs 2 and the message, answers 0x55
        move.l  0x91000,%a0
        move.l  #2,(%a0)+
        move.l  20(%sp),(%a0)+
        move.l  28(%sp),(%a0)+
        move.l  %a0,0x91000
        moveq   #7,%d2
        move.l  #0x55,%d0
        movem.l (%sp),%d2-%d3/%a2-%a3
        lea     16(%sp),%sp
        rts
"""


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class Router(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.mkdtemp()
        fakes, stock = os.path.join(d, 'fakes.s'), os.path.join(d, 'stock.s')
        with open(fakes, 'w') as fh:
            fh.write(FAKES)
        with open(stock, 'w') as fh:
            fh.write(STOCK)
        cls.img = Image([os.path.join(CORE, 'moments.s'), fakes], ld=['--unresolved-symbols=ignore-all'])
        cls.stock = Image([stock]).secs[0][1]

    def call(self, take=0, noted=0):
        uc = self.img.machine()
        uc.mem_map(0x40083000, 0x1000)
        uc.mem_write(0x40083de0, self.stock)
        uc.mem_write(LOG, struct.pack('>2I', LOG + 0x100, take))
        uc.mem_write(self.img.sym['core_ext_rx_n'], struct.pack('>I', noted))
        uc.mem_write(STACK, struct.pack('>4I', END, 0x1234, 99, 5))
        uc.reg_write(R.UC_M68K_REG_D2, 0xd2d2)
        uc.reg_write(R.UC_M68K_REG_A3, 0xa3a3)
        uc.emu_start(self.img.sym['core_sysex_site'], END)
        self.assertEqual(uc.reg_read(R.UC_M68K_REG_A7), STACK + 4)
        self.assertEqual(uc.reg_read(R.UC_M68K_REG_D2), 0xd2d2)
        self.assertEqual(uc.reg_read(R.UC_M68K_REG_A3), 0xa3a3)
        end = struct.unpack('>I', uc.mem_read(LOG, 4))[0]
        n = (end - LOG - 0x100) // 4
        return list(struct.unpack('>%dI' % n, uc.mem_read(LOG + 0x100, 4 * n))), uc.reg_read(R.UC_M68K_REG_D0)

    def test_goes_on_to_stock(self):
        self.assertEqual(self.call()[0], [1, 0x1234, 2, 0x1234, 5])

    def test_taken(self):
        self.assertEqual(self.call(take=1)[0], [1, 0x1234])

    def test_with_items_noted(self):
        self.assertEqual(self.call(noted=2), ([1, 0x1234, 2, 0x1234, 5, 3], 0x55))


if __name__ == '__main__':
    unittest.main()
