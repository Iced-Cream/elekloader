# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2's sounds without a sample reference (mods/core-ar2/smplref.c, core_sound_no_samples, 0.38), built for the
computer with tests/core_ar2_smplref_host.c.

    python tests/test_core_ar2_smplref.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'smplref')
        subprocess.run(['cc', '-std=gnu17', '-O1', '-Wall',
                        os.path.join(HERE, 'core_ar2_smplref_host.c'), '-o', exe], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout, end='')
    return r.returncode


if __name__ == '__main__':
    sys.exit(main())
