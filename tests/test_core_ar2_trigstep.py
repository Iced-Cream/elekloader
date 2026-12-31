# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's core_trig_step (mods/core-ar2/seq.c): the pattern a trig is in after a pattern change, and
none for a pad's play after a trig. Built for the computer with tests/core_ar2_trigstep_host.c.

    python tests/test_core_ar2_trigstep.py

Needs a C compiler (cc) on Linux."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'trigstep')
        subprocess.run(['cc', '-std=gnu17', '-O1', '-Wall', '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
                        os.path.join(HERE, 'core_ar2_trigstep_host.c'), '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end='')
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
