# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's core_param_word (mods/core-ar2/sound.c, 0.38): a value as last set, before the sound's word has it. Built
for the computer with tests/core_ar2_paramword_host.c.

    python tests/test_core_ar2_paramword.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'paramword')
        subprocess.run(['cc', '-std=gnu17', '-O1', '-Wall', '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
                        os.path.join(HERE, 'core_ar2_paramword_host.c'), '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end='')
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
