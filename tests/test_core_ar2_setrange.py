# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's range for a value being set (core_param_range, mods/core-ar2/looks.c, 0.38): that of the sound it is set
in, not the selected track's. Built for the computer with tests/core_ar2_setrange_host.c.

    python tests/test_core_ar2_setrange.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as d:
        looks = open(os.path.join(HERE, '..', 'mods', 'core-ar2', 'looks.c')).read()
        part = looks[looks.index('volatile unsigned char core_range_plain;'):]
        with open(os.path.join(d, 'setrange_part.h'), 'w') as f:
            f.write(part[:part.index('\n}\n') + 3])
        exe = os.path.join(d, 'setrange')
        subprocess.run(['cc', '-std=gnu17', '-O1', '-Wall', '-I', d,
                        os.path.join(HERE, 'core_ar2_setrange_host.c'), '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end='')
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
