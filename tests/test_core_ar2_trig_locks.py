# SPDX-License-Identifier: GPL-2.0-or-later
"""When a trig's mod p-locks (core_lock_value) switch: as the audio interrupt takes the trig or a live play, not when the
sequencer makes it a step ahead (mods/core-ar2/seq.c and rows.c), run in unicorn (ColdFire V4e) with the rest of core
as stubs (tests/fixtures/core-ar2-trig-locks). Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the
unicorn module; without them the test is skipped, not passed."""
import os
import struct
import sys
import unittest

try:
    from unicorn import m68k_const as R
except ImportError:          # pragma: no cover
    R = None

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import CORE, ROOT, STACK, Image, _tools      # noqa: E402

FIX = os.path.join(ROOT, 'tests', 'fixtures', 'core-ar2-trig-locks')
NEW, DELETE = 0x400827c4, 0x40082a4c
REC_STATE, LIVE_RECORDING = 0x401816f4, 0x40036370       # not recording


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class TrigLocks(unittest.TestCase):
    def test_a_trigs_mod_locks_switch_when_it_is_taken_to_play(self):
        img = Image([os.path.join(FIX, 'harness.s'), os.path.join(FIX, 'handlers.c'), os.path.join(CORE, 'seq.c')])
        uc = img.machine()
        uc.reg_write(R.UC_M68K_REG_SR, 0x2000)
        uc.reg_write(R.UC_M68K_REG_A7, STACK)
        uc.mem_map(0x40082000, 0x1000)
        uc.mem_map(0x405c0000, 0xe40000)            # the play state, the live patterns and the stored project
        uc.mem_map(0x42ac0000, 0x2000)              # the clock's records
        uc.mem_map(0x80000000, 0x10000)             # the trig queue
        for at, sym in ((NEW, 'stub_new'), (DELETE, 'stub_delete')):
            uc.mem_write(at, struct.pack('>HI', 0x4ef9, img.sym[sym]))
        for at in (REC_STATE, LIVE_RECORDING):
            uc.mem_map(at & ~0xfff, 0x1000)
            uc.mem_write(at, bytes.fromhex('70004e75'))         # moveq #0,%d0; rts
        uc.emu_start(img.sym['_start'], img.sym['done'], count=3000000)
        self.assertEqual(uc.reg_read(R.UC_M68K_REG_PC), img.sym['done'])
        self.assertEqual(img.get(uc, 'outs'), 19)
        got = struct.unpack('>19i', struct.pack('>19I', *img.get(uc, 'out', 19)))
        self.assertEqual(got, (-1, -1, 10, 10, 20, 20, -1, -1, 20, -1, 20, -1, -1, -1, -1, 20, 10, -1, -1))


if __name__ == '__main__':
    unittest.main()
