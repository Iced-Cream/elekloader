# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's ev_ob_send, run in unicorn (ColdFire V4e): the site before stock's Overbridge packet writer
(mods/core-ar2/modpoints.s, core_ob_send_site) with the block driver's side of the call and a stand-in writer
(tests/fixtures/core-ar2-ob-send). Needs the m68k-linux-gnu toolchain (or ELEKLOADER_CROSS) and the unicorn
module; without them every test but the table's is skipped, not passed."""
import json
import os
import struct
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from test_core_ar2_sample import CORE, ROOT, STACK, Image, R, _tools      # noqa: E402

FIX = os.path.join(ROOT, 'tests', 'fixtures', 'core-ar2-ob-send')
WRITER = 0x40005c6e
MAC = (0x40, 0x11112222, 0x80000001, 0x7ffffffe, 0x00c0ffee, 0x12345678, 0x9abcdef0, 0xffff0f0f)
CLEAR = (0xa0, 0, 0, 0, 0, 0, 0, 0xffffffff)


class Table(unittest.TestCase):
    def test_both_of_stocks_calls_go_through_the_site(self):
        with open(os.path.join(CORE, 'mod.json'), encoding='utf-8') as fh:
            doc = json.load(fh)
        sites = {s['addr']: s for s in doc['sites'] if s.get('target') == 'core_ob_send_site'}
        self.assertEqual(sorted(sites), ['0x4011fe74', '0x401214b8'])
        for s in sites.values():
            self.assertEqual((s['op'], s['stock']), ('keep2', '4eb9%08x' % WRITER))
        self.assertEqual(doc['collections']['ev_ob_send'], {'entry': 4, 'render': True, 'spare': 256})


@unittest.skipUnless(_tools(), 'needs unicorn and the m68k-linux-gnu toolchain')
class ObSend(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.img = Image([os.path.join(FIX, 'harness.s'), os.path.join(CORE, 'modpoints.s'),
                         os.path.join(CORE, 'modpoints.c'), os.path.join(FIX, 'handlers.c')])

    def go(self, handlers, resting=0, blocks=1):
        img = self.img
        uc = img.machine()
        try:
            uc.mem_map(WRITER & ~0xfff, 0x1000)
        except Exception:                                           # the harness's own memory covers it
            pass
        uc.mem_write(WRITER, struct.pack('>HI', 0x4ef9, img.sym['stock_writer']))
        uc.mem_write(img.sym['rx'] + 40, struct.pack('>ii', 111, 222))
        img.put(uc, 'ev_ob_send', *([img.sym[h] for h in handlers] + [0] * (4 - len(handlers))))
        img.put(uc, 'in_mac', *MAC)
        img.put(uc, 'core_ob_send_resting', resting)
        for _ in range(blocks):
            img.put(uc, 'writer_calls', 0)
            uc.reg_write(R.UC_M68K_REG_A7, STACK)
            img.run(uc)
        self.assertEqual(img.get(uc, 'out_sp'), STACK)
        self.assertEqual((img.get(uc, 'out_d2'), img.get(uc, 'out_a2')), (0x2222, 0xa2a2))
        self.assertEqual(img.get(uc, 'writer_calls'), 1)            # stock's writer, once, after the handlers
        self.assertEqual(img.get(uc, 'writer_args', 3), (img.sym['rx'], 0, 32))
        self.assertEqual(img.get(uc, 'writer_mac', 8), MAC)         # as the block driver had it
        return img, uc

    def test_no_handler_is_stocks_call(self):
        img, uc = self.go([])
        self.assertEqual(img.get(uc, 'writer_saw', 2), (111, 222))

    def test_a_handler_changes_what_is_streamed(self):
        img, uc = self.go(['a'])
        self.assertEqual((img.get(uc, 'a_buf'), img.get(uc, 'a_n')), (img.sym['rx'], 32))
        self.assertEqual(img.get(uc, 'writer_saw', 2), (0x1000, 0xfffffffb))

    def test_handlers_that_all_rest_are_left_out(self):
        img, uc = self.go(['dirty'], resting=1, blocks=3)           # the first run counts them
        self.assertEqual(img.get(uc, 'dirty_calls'), 1)
        img, uc = self.go(['dirty', 'a'], resting=1, blocks=3)      # one of two rests: both run
        self.assertEqual(img.get(uc, 'dirty_calls'), 3)

    def test_rest_and_back(self):
        img, uc = self.go(['a'])
        for on, want in ((1, 1), (1, 2), (0, 1)):
            uc.reg_write(R.UC_M68K_REG_A7, STACK)
            uc.mem_write(STACK, struct.pack('>II', img.sym['done'], on))
            img.run(uc, start='core_ob_send_rest')
            self.assertEqual(img.get(uc, 'core_ob_send_resting'), want)

    def test_handlers_run_in_order(self):
        img, uc = self.go(['a', 'b'])
        self.assertEqual(img.get(uc, 'b_saw'), 0x1000)
        self.assertEqual(img.get(uc, 'writer_saw', 2), (0x1020, 0xfffffffb))

    def test_a_handler_gets_a_clear_mac_unit_and_may_leave_it_dirty(self):
        img, uc = self.go(['dirty', 'a'])
        self.assertEqual(img.get(uc, 'dirty_calls'), 1)
        self.assertEqual(img.get(uc, 'dirty_mac', 8), CLEAR)


if __name__ == '__main__':
    unittest.main()
