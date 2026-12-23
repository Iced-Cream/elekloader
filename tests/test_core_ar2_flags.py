# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's knob flags (mods/core-ar2/flags.c), built for the computer with tests/core_ar2_flags_host.c: a mod's
own knob gets a list (core_knob_flags, 0.17), and a stock list knob loses it while a mod says so (core_knob_no_lists,
0.38).

    python tests/test_core_ar2_flags.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'flags')
        subprocess.run(['cc', '-std=gnu17', '-O1', '-Wall', '-Wno-int-to-pointer-cast',
                        os.path.join(HERE, 'core_ar2_flags_host.c'), '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end='')
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
