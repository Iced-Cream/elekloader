# SPDX-License-Identifier: GPL-2.0-or-later
"""core-ar2 0.38's keeping of another build's project on a boot without the +Drive's mods
(mods/core-ar2/foreign.c), built for the computer with tests/core_ar2_foreign_host.c.

    python tests/test_core_ar2_foreign.py

Needs a C compiler (cc)."""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    with tempfile.TemporaryDirectory() as work:
        exe = os.path.join(work, 'core_ar2_foreign_host')
        subprocess.run(['cc', '-O1', '-Wall', '-Werror', '-DCORE_HOST', '-o', exe,
                        os.path.join(HERE, 'core_ar2_foreign_host.c')], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
        print(r.stdout, end='')
        return 0 if r.returncode == 0 and r.stdout.strip().endswith('ok') else 1


if __name__ == '__main__':
    sys.exit(main())
