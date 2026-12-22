# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2 0.38's handover of an old project's mod p-locks (mods/core-ar2/rows.c, store.h's
core_pattern_old_locks and core_pattern_locks_put), run in unicorn (ColdFire V4e) with the rest of core as
stubs (tests/fixtures/core-ar2-old-locks). Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the
unicorn module; without them every test is skipped, not passed."""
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

FIX = os.path.join(ROOT, 'tests', 'fixtures', 'core-ar2-old-locks')
NEW, DELETE = 0x400827c4, 0x40082a4c


def signed(words):
    return tuple(struct.unpack('>i', struct.pack('>I', w))[0] for w in words)


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class OldLocks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.img = Image([os.path.join(FIX, 'harness.s'), os.path.join(FIX, 'handlers.c')])

    def go(self, keep=1, poor=0, ext=0, loading=-1):
        img = self.img
        uc = img.machine()
        uc.reg_write(R.UC_M68K_REG_SR, 0x2000)      # rows.c masks interrupts
        uc.reg_write(R.UC_M68K_REG_A7, STACK)
        uc.mem_map(0x40082000, 0x1000)
        uc.mem_map(0x405c0000, 0xe40000)            # the stored project and the live patterns
        uc.mem_write(NEW, struct.pack('>HI', 0x4ef9, img.sym['stub_new']))
        uc.mem_write(DELETE, struct.pack('>HI', 0x4ef9, img.sym['stub_delete']))
        for k, v in (('in_keep', keep), ('in_poor', poor), ('in_ext', ext), ('in_loading', loading & 0xffffffff)):
            img.put(uc, k, v)
        uc.emu_start(img.sym['_start'], img.sym['done'], count=3000000)
        self.assertEqual(uc.reg_read(R.UC_M68K_REG_PC), img.sym['done'])
        get = lambda name, n=1: signed((img.get(uc, name, n),) if n == 1 else img.get(uc, name, n))
        if loading >= 0:
            return get
        self.assertEqual(get('out_late'), (-1,))    # only inside a handler's call
        self.assertEqual(get('out_bad', 8), (-1,) * 8)
        return get

    def test_a_handler_reads_the_old_rows_and_sets_its_own(self):
        get = self.go()
        self.assertEqual(get('out_ents_kept') + get('out_took'), (4, 1))
        self.assertEqual(get('out_ents_after'), (0,))           # they left the ledger for the call
        self.assertEqual(get('out_n43') + get('out_n44'), (3, 0))
        self.assertEqual(get('out_put') + get('out_set'), (1, 1))
        # its field's values, clamped to its range; the old codes are gone, and the second put replaced the first
        self.assertEqual(get('out_steps', 4), (11, 100, 0, 300))

    def test_a_field_in_the_kits_extension_takes_them_too(self):
        get = self.go(ext=1)
        self.assertEqual(get('out_put') + get('out_set'), (1, 1))
        self.assertEqual(get('out_steps', 4), (11, 100, 0, 300))

    def test_a_load_from_the_stored_project_keeps_its_rows(self):
        """The +Drive boot's second load: emptying a pattern whose locks are in the ledger leaves the stored
        rows it reads next (emulator gate 2026-12-22); outside a load they go with the pattern's locks."""
        for loading, again in ((1, 2), (0, 0)):
            get = self.go(loading=loading)
            self.assertEqual(get('out_seeded') + get('out_emptied') + get('out_again'), (2, 0, again))

    def test_without_handlers_the_old_rows_go_at_once(self):
        get = self.go(keep=0)
        self.assertEqual(get('out_ents_kept') + get('out_took'), (0, 0))
        self.assertEqual(get('out_n43'), (0,))

    def test_no_memory_sets_nothing(self):
        get = self.go(poor=1)
        self.assertEqual(get('out_put') + get('out_set'), (0, 0))
        self.assertEqual(get('out_steps', 4), (-1, -1, -1, 0))


if __name__ == '__main__':
    unittest.main()
