# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
# Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
"""midi-ar2's glide (mods/midi-ar2/own.c), built for the computer (tests/midi_ar2_own_host.c) and run a
block at a time in the audio interrupt's order: notes that come after a glide and during one.

    python tests/test_midi_ar2_own_host.py

Needs a C compiler (cc, or CC); skipped without one."""
import os
import shutil
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, 'midi_ar2_own_host.c')
INC = os.path.join(HERE, '..', 'elekloader', 'sdk', 'include')


class Skip(Exception):
    pass


def test_midi_ar2_own_host():
    cc = os.environ.get('CC') or shutil.which('cc') or shutil.which('gcc')
    if not cc:
        raise Skip('no C compiler (cc)')
    with tempfile.TemporaryDirectory() as tmp:
        exe = os.path.join(tmp, 'own')
        # the mod's 32-bit addresses are never followed here
        subprocess.run([cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-pointer-to-int-cast', '-Wno-int-to-pointer-cast',
                        '-O1', '-I', INC, '-o', exe, SRC], check=True)
        r = subprocess.run([exe], capture_output=True, text=True)
        print(r.stdout, end='')
        assert r.returncode == 0, r.stdout + r.stderr
        assert r.stdout.count('ok  ') == 17, r.stdout


if __name__ == '__main__':
    try:
        test_midi_ar2_own_host()
        print('1 passed')
    except Skip as e:
        print('SKIP    test_midi_ar2_own_host (%s)' % e)
