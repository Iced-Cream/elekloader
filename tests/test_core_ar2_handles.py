# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's core_store_handles (mods/core-ar2/store.c), which the scan of the live items (extio.c)
reads a kit's 12 sound handles with, against core_store_get, run in unicorn: the same numbers for any
bytes, for handles of any width, at an odd address too, and for a field it leaves to core_store_get.
Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the unicorn module; without them every
test is skipped, not passed."""
import os
import random
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import CORE, STACK, Image, R, _tools      # noqa: E402

KIT, OUT, END, SOUND, N = 0x90000, 0x8f000, 0x8e000, 162, 12


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class Handles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.img = Image([os.path.join(CORE, 'store.c')], ld=['--unresolved-symbols=ignore-all'])

    def call(self, uc, name, *args):
        uc.reg_write(R.UC_M68K_REG_SR, 0x2000)          # interrupts get masked
        uc.reg_write(R.UC_M68K_REG_A7, STACK)
        uc.mem_write(STACK, struct.pack('>%dI' % (1 + len(args)), END, *args))
        uc.emu_start(self.img.sym[name], END)
        return uc.reg_read(R.UC_M68K_REG_D0)

    def test_the_same_as_one_by_one(self):
        rnd = random.Random(1)
        uc = self.img.machine()
        # scope 1 (a sound's) at bit 0, some widths; then what goes by core_store_get: off bit 0, too wide
        for width, at in ((8, 0), (9, 0), (11, 0), (16, 0), (1, 0), (9, 3), (20, 0)):
            field = self.scope() << 28 | width << 22 | at
            for item in (KIT, KIT + 1):
                uc.mem_write(KIT, bytes(rnd.randrange(256) for _ in range(SOUND * N + 0x200)))
                self.call(uc, 'core_store_handles', field, item, SOUND, N, OUT)
                got = struct.unpack('>%dI' % N, bytes(uc.mem_read(OUT, 4 * N)))
                want = tuple(self.call(uc, 'core_store_get', field, item + SOUND * k, 0) for k in range(N))
                self.assertEqual(got, want, (width, at, item))
                self.assertGreater(len(set(got)), 1)

    @staticmethod
    def scope():
        with open(os.path.join(CORE, 'store.c')) as fh:
            for line in fh:
                if 'SC_SOUND' in line and ('enum' in line or 'define' in line):
                    return int(line.split('SC_SOUND', 1)[1].strip(' =').split(',')[0].split()[0])
        raise AssertionError('SC_SOUND')


if __name__ == '__main__':
    unittest.main()
