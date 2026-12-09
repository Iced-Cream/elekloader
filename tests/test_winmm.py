# SPDX-License-Identifier: GPL-2.0-or-later
"""elekloader/winmm.py with a fake winmm: the time limit on every call, what close and send give
back to winmm, and the exit code after a hung call (pytest, or run with python). Runs anywhere:
nothing here loads the real winmm."""
import ctypes
import os
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)

from elekloader import winmm   # noqa: E402

MHDR_DONE = winmm.MHDR_DONE


class FakeMM:
    """winmm with one port pair named 'Elektron Analog Four MKII'. hang = the call that never
    returns; fail = {call: result}; done_after_send = whether the driver marks a sent header done."""

    def __init__(self, hang=None, fail=None, done_after_send=True, done_after_reset=True):
        self.calls, self.hang, self.fail = [], hang, fail or {}
        self.done_after_send, self.done_after_reset = done_after_send, done_after_reset
        self.release = threading.Event()
        self.out_hdr = None

    def __getattr__(self, name):
        if not name.startswith('midi'):
            raise AttributeError(name)

        def call(*args):
            self.calls.append(name)
            if name == self.hang:
                self.release.wait()
            if name in ('midiInGetNumDevs', 'midiOutGetNumDevs'):
                return 1
            if name in ('midiInGetDevCapsW', 'midiOutGetDevCapsW'):
                args[1]._obj.szPname = 'Elektron Analog Four MKII'
                return 0
            if name in ('midiInOpen', 'midiOutOpen') and not self.fail.get(name):
                args[0]._obj.value = 0x1000 if name == 'midiInOpen' else 0x2000
            if name == 'midiOutLongMsg' and not self.fail.get(name):
                self.out_hdr = args[1]._obj
                if self.done_after_send:
                    self.out_hdr.dwFlags |= MHDR_DONE
            if name == 'midiOutReset' and self.out_hdr is not None and self.done_after_reset:
                self.out_hdr.dwFlags |= MHDR_DONE
            return self.fail.get(name, 0)
        return call


def fresh(timeout=0.3):
    """A new watchdog for each test (a stuck one refuses everything after)."""
    winmm.WATCHDOG = winmm.Watchdog(timeout)
    del winmm.OPEN[:]


def test_open_and_close_order():
    fresh()
    mm = FakeMM()
    p = winmm.WinmmPort('Analog Four', mm=mm)
    assert mm.calls.count('midiInPrepareHeader') == winmm.NBUF
    assert p in winmm.OPEN
    del mm.calls[:]
    p.close()
    assert mm.calls[:2] == ['midiInStop', 'midiInReset']
    assert mm.calls[-2:] == ['midiOutReset', 'midiOutClose'], mm.calls
    assert mm.calls.count('midiInUnprepareHeader') == winmm.NBUF
    assert p not in winmm.OPEN


def test_hung_open_is_stuck_in_twice_the_limit():
    fresh(0.2)
    mm = FakeMM(hang='midiInOpen')
    t = time.monotonic()
    try:
        winmm.WinmmPort('Analog Four', mm=mm)
        raise AssertionError('no Stuck')
    except winmm.Stuck as e:
        took = time.monotonic() - t
        assert e.call == 'midiInOpen' and 0.35 < took < 1.5, took
        assert 'did not return from midiInOpen' in str(e)
        assert isinstance(e, OSError)                 # modsgate's `except OSError` reports it
    n = len(mm.calls)
    try:
        winmm.names(mm)
        raise AssertionError('no Stuck')
    except winmm.Stuck as e2:
        assert 'still stuck' in str(e2)
    assert len(mm.calls) == n, 'a call after the hung one reached winmm'
    assert winmm.stuck() == 'midiInOpen'
    mm.release.set()


def test_hung_send_then_close_calls_nothing():
    fresh(0.2)
    mm = FakeMM(hang='midiOutLongMsg')
    p = winmm.WinmmPort('Analog Four', mm=mm)
    try:
        p.send(b'\xf0\x00\xf7')
        raise AssertionError('no Stuck')
    except winmm.Stuck:
        pass
    n = len(mm.calls)
    p.close()
    assert len(mm.calls) == n
    mm.release.set()


def test_prepare_failure_sends_nothing():
    fresh()
    mm = FakeMM(fail={'midiOutPrepareHeader': 7})
    p = winmm.WinmmPort('Analog Four', mm=mm)
    try:
        p.send(b'\xf0\x00\xf7')
        raise AssertionError('no OSError')
    except OSError as e:
        assert 'prepare' in str(e)
    assert 'midiOutLongMsg' not in mm.calls
    p.close()


def test_send_failure_unprepares():
    fresh()
    mm = FakeMM(fail={'midiOutLongMsg': 1})
    p = winmm.WinmmPort('Analog Four', mm=mm)
    try:
        p.send(b'\xf0\x00\xf7')
        raise AssertionError('no OSError')
    except OSError as e:
        assert 'winmm error 1' in str(e)
    assert mm.calls[-1] == 'midiOutUnprepareHeader'
    p.close()


def test_send_not_taken_resets_and_keeps_buffer():
    fresh()
    mm = FakeMM(done_after_send=False, done_after_reset=False)
    p = winmm.WinmmPort('Analog Four', mm=mm)
    winmm_time = winmm.time.monotonic
    start = winmm_time()
    winmm.time.monotonic = lambda: winmm_time() + (6 if winmm_time() - start > 0.05 else 0)
    try:
        p.send(b'\xf0\x00\xf7')
        raise AssertionError('no OSError')
    except OSError as e:
        assert 'did not take' in str(e)
    finally:
        winmm.time.monotonic = winmm_time
    assert mm.calls[-1] == 'midiOutReset'
    assert len(p.held) == 1, 'a buffer winmm still holds was let go'
    del mm.calls[:]
    p.close()
    i = mm.calls.index('midiOutReset')
    assert mm.calls[i:] == ['midiOutReset', 'midiOutUnprepareHeader', 'midiOutClose'], mm.calls


def test_send_ok():
    fresh()
    mm = FakeMM()
    p = winmm.WinmmPort('Analog Four', mm=mm)
    p.send(b'\xf0\x00\xf7')
    assert mm.calls[-3:] == ['midiOutPrepareHeader', 'midiOutLongMsg', 'midiOutUnprepareHeader']
    p.close()


CHILD = r'''
import sys, threading
sys.path.insert(0, %r)
sys.path.insert(0, %r)
from elekloader import winmm
from test_winmm import FakeMM
winmm.WATCHDOG = winmm.Watchdog(0.2)
mm = FakeMM(hang=%r)
p = winmm.WinmmPort('Analog Four', mm=mm)
p.send(b'\xf0\x00\xf7')
print('sent')
sys.exit(0)
'''


def child(hang):
    t = time.monotonic()
    r = subprocess.run([sys.executable, '-c', CHILD % (ROOT, HERE, hang)], capture_output=True,
                       text=True, timeout=30)
    return r, time.monotonic() - t


def test_process_exits_stuck_after_a_hung_call():
    r, took = child('midiOutLongMsg')
    assert r.returncode == winmm.STUCK_EXIT, (r.returncode, r.stdout, r.stderr)
    assert 'did not return from midiOutLongMsg' in r.stderr
    assert took < 10


def test_port_left_open_is_closed_at_exit():
    # the caller never closes (modsgate's _main): the exit closes it, and a close that hangs
    # ends the process with STUCK_EXIT instead of holding it
    r, took = child('midiOutClose')
    assert 'sent' in r.stdout
    assert r.returncode == winmm.STUCK_EXIT, (r.returncode, r.stdout, r.stderr)
    assert took < 10
    r, _took = child(None)
    assert r.returncode == 0, (r.returncode, r.stdout, r.stderr)


if __name__ == '__main__':
    for n, f in sorted(globals().items()):
        if n.startswith('test_'):
            f()
            print('ok', n)
