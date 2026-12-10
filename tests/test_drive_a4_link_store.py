# SPDX-License-Identifier: GPL-2.0-or-later
"""Extension storage through the A4's whole boot link (core-a4mk2 0.16, drive-loader-a4mk2 0.6): the A4
Drive Loader's linker (mods/drive-loader-a4mk2/dlink.c, dstore.c) built for the computer and run on a
made-up Analog Four MKII build of the A4 loader's kind whose core keeps extension storage, step by step
with /mods/.store carried from one boot to the next, against the twin (elekloader/drive.py): the same
verdicts, area bytes, tables, core_store_gens, core_ext_layout, grown extension RAM and .store bytes
(format 7: codes per track kind beside the extension scopes), and the MODS page's check of each set.

    python tests/test_drive_a4_link_store.py

Needs a C compiler (cc). test_drive_link_store.py is the Rytm's."""
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)
sys.path.insert(0, HERE)

from elekloader import drive, drive_store as ds, link                       # noqa: E402
from test_link_refusals import Bench                                         # noqa: E402
import test_drive as TD                                                      # noqa: E402
from test_drive_abs16 import A4, build_host                                  # noqa: E402
from test_drive_link_store import boot, twin, compare, storage_mod           # noqa: E402


class Built:
    """The A4 loader's kind of flashed build (staged at the top, payload skip, abs16, +Drive collections),
    keeping +Drive storage and, with ext, extension storage."""

    def __init__(self, B, ext=True):
        mods = TD.flashed(B, store=True, stage_top=True, payload_skip=True, abs16=True, collections=True, ext=ext)
        out = link.link([link.Mod2(d, d['id']) for d in mods], B.img)
        self.B, self.out = B, out
        self.build = drive.load_build(out.image)
        ddr_base, run_end = out.layout['ddr']
        o = out.layout['run_load'] - B.dev.main_load
        self.ram_base = ddr_base
        self.ram = bytes(out.image[o:o + run_end - ddr_base])
        self.desc_at = out.map['core_desc']


def main():
    work = tempfile.mkdtemp()
    exe = build_host(work, A4, 'drive_a4_link_host')
    fails = []

    def check(name, ok, detail=''):
        print('%s %s%s' % ('ok  ' if ok else 'FAIL', name, '' if ok else ': %s' % (detail,)))
        if not ok:
            fails.append(name)

    with Bench('analog-four-mk2') as B:
        F = Built(B)
        check('the made-up A4 build keeps extension storage', F.build.ext is not None
              and F.build.base.ext is not None and F.build.base.kinds)
        xa = storage_mod(B, {'id': 'xa', 'storage': [
            {'sym': 'xa_blob', 'scope': 'sound', 'bytes': 300},
            {'sym': 'xa_arr', 'scope': 'track', 'bits': 7, 'count': 64},
            {'sym': 'xa_p', 'scope': 'sound', 'bits': 4}]})
        xb = storage_mod(B, {'id': 'xb', 'storage': [
            {'sym': 'xb_out', 'scope': 'pattern', 'bits': 12, 'inline': False, 'init': 5},
            {'sym': 'xb_s', 'scope': 'sound', 'bits': 4, 'lock': True, 'inline': False},
            {'sym': 'xb_cv', 'scope': 'kit', 'bits': 8, 'lock': True, 'track': 'cv', 'inline': False},
            {'sym': 'xb_in', 'scope': 'global', 'bits': 3, 'inline': True}]})
        xbig = storage_mod(B, {'id': 'xz', 'storage': [{'sym': 'xz_b', 'scope': 'project', 'bytes': 1 << 21}]})
        prev = None
        for name, chosen in (('extension fields placed, the RAM grown', [xa, xb]),
                             ('xa out: its extension fields park', [xb]),
                             ('xa back to its places', [xa, xb]),
                             ('a 2 MiB project blob on top', [xa, xb, xbig]),
                             ('nothing chosen: every field parks', [])):
            sm, ram, st = boot(exe, F, chosen, prev, work)
            r = twin(F, chosen, prev)
            bad = compare(F, sm, ram, st, r)
            check(name + ': C and twin agree', not bad, '; '.join(bad))
            cm, _r, _s = boot(exe, F, chosen, prev, work, check=True)
            got = [(x['code'], x['detail']) for x in cm['status']]
            check(name + ': the MODS page check agrees with the boot',
                  got == [(c.code, drive._cut(c.detail, drive.DETAIL).decode('utf-8', 'replace'))
                          for c in r.choices], got)
            if st is not None:
                fmt = int.from_bytes(st[4:6], 'big')
                check(name + ': .store is format 7', fmt == ds.FORMAT_EXT_KINDS, fmt)
            if name.startswith('extension fields'):
                p = r.placed
                check('extension fields: outside their items, table entries for the blob and the array',
                      p.ext_ram > 0 and len(p.field_entries) == 2, (p.ext_ram, len(p.field_entries)))
                kinds = {c['sym']: c['kind'] for c in p.state['codes']}
                check('extension fields: lock codes per track kind', kinds == {'xb_s': 'synth', 'xb_cv': 'cv'},
                      kinds)
            print('    %s: ext_ram %d, loads %s' % (name, r.placed.ext_ram if r.placed else -1,
                                                    [c.id for c in r.live]))
            prev = st
    if fails:
        print('%d failed' % len(fails))
        return 1
    print('all passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
