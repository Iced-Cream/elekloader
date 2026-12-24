# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's shared knob records (mods/core-ar2/machshare.c, CORE_MACHINE_SHARE), built for the
computer with tests/core_ar2_machshare_host.c: the set is the first sharer's records and what it
lacks from the other sharers', an entry that doesn't share keeps its own and can still borrow
from what is left, and the set takes one machine's ranges, names and lists at a time.

    python tests/test_core_ar2_machshare.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = [os.path.join(ROOT, 'mods', 'core-ar2', f) for f in ('machshare.c', 'knoborder.c')]
INC = os.path.join(ROOT, 'elekloader', 'sdk', 'include')


def main():
    with tempfile.TemporaryDirectory() as work:
        exe = os.path.join(work, 'core_ar2_machshare_host')
        subprocess.run(['cc', '-O1', '-Wall', '-Werror', '-DCORE_HOST', '-I', INC, '-o', exe,
                        os.path.join(HERE, 'core_ar2_machshare_host.c')] + SRC, check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
        print(r.stdout, end='')
        return 0 if r.returncode == 0 and r.stdout.strip().endswith('ok') else 1


if __name__ == '__main__':
    sys.exit(main())
