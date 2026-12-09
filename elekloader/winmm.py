# SPDX-License-Identifier: GPL-2.0-or-later
"""A unit's USB MIDI ports through the Windows MIDI API (winmm, through ctypes: no packages), for
`elekloader mods` on Windows.

python-rtmidi (under mido) gives winmm four SysEx buffers of 1 KB, and a longer message does not
arrive: the Data router's read replies carry 8 KB chunks (datarpc.CHUNK), so a read of anything
over one small chunk never got its reply. This port gives winmm sixteen buffers of 64 KB, as
Transfer-sized messages need, and joins a message that spans buffers.

Every winmm call has a time limit. A winmm call goes to the Windows MIDI service, and when that
service is stuck (2026-12-09: every port on the PC hung after a unit restarted behind a USB hub)
the call never returns, and Python cannot interrupt a foreign call. So each call runs on one
worker thread and the caller waits for it: ELEKLOADER_WINMM_TIMEOUT seconds (10 by default),
twice that for an open. A call that runs over raises Stuck (an OSError), every later call fails
at once (it would only queue behind the hung one), and the process ends with exit code
STUCK_EXIT at its end without waiting on the hung call (exit_if_stuck, also run at exit)."""
import atexit
import collections
import ctypes
import os
import queue
import sys
import threading
import time
from ctypes import wintypes

MHDR_DONE = 0x1
CALLBACK_NULL = 0
NBUF, SIZE = 16, 65536
DEFAULT_TIMEOUT = 10.0
STUCK_EXIT = 4          # exit code of a process that ended because a MIDI call hung
ADVICE = ('close Transfer and other MIDI programs; if ports still hang, unplug the USB cable of the hub '
          'or mirror the unit is behind (replugging the unit itself does not clear it) and try again')


class Stuck(OSError):
    """A winmm call did not return in time."""

    def __init__(self, call, seconds, message):
        super().__init__(message)
        self.call, self.seconds = call, seconds


def timeout_from_env(name='ELEKLOADER_WINMM_TIMEOUT', default=DEFAULT_TIMEOUT):
    raw = os.environ.get(name, '').strip()
    if not raw:
        return default
    try:
        value = float(raw)
    except ValueError:
        raise SystemExit('%s must be a number of seconds, not %r' % (name, raw))
    if value <= 0:
        raise SystemExit('%s must be more than 0' % name)
    return value


class Watchdog:
    """call(name, fn, *args): fn(*args) on the worker thread, or Stuck after the time limit."""

    def __init__(self, timeout=DEFAULT_TIMEOUT):
        self.timeout = timeout
        self.stuck = None           # the call that did not return
        self._jobs = queue.Queue()
        self._worker = None
        self._lock = threading.Lock()

    def _run(self):
        while True:
            fn, args, box, done = self._jobs.get()
            try:
                box.append((True, fn(*args)))
            except BaseException as e:      # noqa: BLE001 - handed back to the caller
                box.append((False, e))
            done.set()

    def call(self, name, fn, *args, timeout=None):
        limit = self.timeout if timeout is None else timeout
        with self._lock:
            if self.stuck:
                raise Stuck(self.stuck, 0.0, '%s not called: %s is still stuck' % (name, self.stuck))
            if self._worker is None:
                self._worker = threading.Thread(target=self._run, name='winmm-watchdog', daemon=True)
                self._worker.start()
            box, done = [], threading.Event()
            self._jobs.put((fn, args, box, done))
            if not done.wait(limit):
                self.stuck = name
                raise Stuck(name, limit, 'Windows MIDI did not return from %s in %g s: the MIDI '
                            'service looks stuck; %s' % (name, limit, ADVICE))
        ok, value = box[0]
        if ok:
            return value
        raise value


WATCHDOG = Watchdog(timeout_from_env())
OPEN = []                   # ports not closed yet: closed at exit


def stuck():
    """The winmm call that hung in this process, or None."""
    return WATCHDOG.stuck


def hard_exit(code):
    """End the process at once, without the interpreter's shutdown or the DLLs' unload code,
    either of which can wait on the stuck call."""
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.flush()
        except Exception:               # noqa: BLE001
            pass
    if sys.platform == 'win32':
        k32 = ctypes.WinDLL('kernel32')
        k32.GetCurrentProcess.restype = ctypes.c_void_p
        k32.TerminateProcess.argtypes = [ctypes.c_void_p, ctypes.c_uint]
        k32.TerminateProcess(k32.GetCurrentProcess(), code)
    os._exit(code)


def exit_if_stuck(code):
    """For a main(): `code`, or hard_exit(STUCK_EXIT) after a hung call."""
    if WATCHDOG.stuck:
        hard_exit(STUCK_EXIT)
    return code


@atexit.register
def _at_exit():
    # ports a caller left open are closed here (with the time limit), and a process whose MIDI
    # hung ends now rather than in the interpreter's or winmm's unload code
    for port in list(OPEN):
        try:
            port.close()
        except Exception:               # noqa: BLE001
            pass
    exit_if_stuck(0)


def _call(name, fn, *args, timeout=None):
    return WATCHDOG.call(name, fn, *args, timeout=timeout)


def _open_timeout():
    return 2 * WATCHDOG.timeout


class MIDIHDR(ctypes.Structure):
    pass


MIDIHDR._fields_ = [('lpData', ctypes.c_void_p), ('dwBufferLength', wintypes.DWORD),
                    ('dwBytesRecorded', wintypes.DWORD), ('dwUser', ctypes.c_void_p),
                    ('dwFlags', wintypes.DWORD), ('lpNext', ctypes.POINTER(MIDIHDR)),
                    ('reserved', ctypes.c_void_p), ('dwOffset', wintypes.DWORD),
                    ('dwReserved', ctypes.c_void_p * 8)]


class _InCaps(ctypes.Structure):
    _fields_ = [('wMid', wintypes.WORD), ('wPid', wintypes.WORD), ('vDriverVersion', wintypes.UINT),
                ('szPname', wintypes.WCHAR * 32), ('dwSupport', wintypes.DWORD)]


class _OutCaps(ctypes.Structure):
    _fields_ = [('wMid', wintypes.WORD), ('wPid', wintypes.WORD), ('vDriverVersion', wintypes.UINT),
                ('szPname', wintypes.WCHAR * 32), ('wTechnology', wintypes.WORD), ('wVoices', wintypes.WORD),
                ('wNotes', wintypes.WORD), ('wChannelMask', wintypes.WORD), ('dwSupport', wintypes.DWORD)]


def _names(mm, count, caps_fn, caps):
    out = []
    for i in range(_call(count, getattr(mm, count))):
        c = caps()
        _call(caps_fn, getattr(mm, caps_fn), i, ctypes.byref(c), ctypes.sizeof(c))
        out.append(c.szPname)
    return out


def names(mm=None):
    """-> (input names, output names)."""
    mm = mm or ctypes.WinDLL('winmm')
    return (_names(mm, 'midiInGetNumDevs', 'midiInGetDevCapsW', _InCaps),
            _names(mm, 'midiOutGetNumDevs', 'midiOutGetDevCapsW', _OutCaps))


class WinmmPort:
    """send(bytes) and receive(timeout) -> one whole SysEx message (F0 to F7) or None, as
    datarpc.Client wants. `mm` is winmm (tests give a fake)."""

    def __init__(self, name=None, mm=None):
        self.mm = mm = mm or ctypes.WinDLL('winmm')
        self.hin, self.hout = wintypes.HANDLE(), wintypes.HANDLE()
        self.bufs = collections.deque()         # in the order winmm fills them
        self.held = []                          # sent buffers winmm did not give back: kept alive
        self.pending, self.msgs = bytearray(), collections.deque()
        ins, outs = names(mm)
        want = (name or 'Rytm').lower()
        i = next((k for k, n in enumerate(ins) if want in n.lower()), None)
        o = next((k for k, n in enumerate(outs) if want in n.lower()), None)
        if i is None or o is None:
            raise OSError('no MIDI port named like %r (inputs: %s)' % (name or 'Rytm', ', '.join(ins) or 'none'))
        OPEN.append(self)
        try:
            if _call('midiInOpen', mm.midiInOpen, ctypes.byref(self.hin), i, 0, 0, CALLBACK_NULL,
                     timeout=_open_timeout()):
                raise OSError('could not open MIDI input %r (is another program using it?)' % ins[i])
            if _call('midiOutOpen', mm.midiOutOpen, ctypes.byref(self.hout), o, 0, 0, CALLBACK_NULL,
                     timeout=_open_timeout()):
                raise OSError('could not open MIDI output %r' % outs[o])
            for _ in range(NBUF):
                mem = ctypes.create_string_buffer(SIZE)
                h = MIDIHDR(lpData=ctypes.cast(mem, ctypes.c_void_p), dwBufferLength=SIZE)
                if _call('midiInPrepareHeader', mm.midiInPrepareHeader, self.hin, ctypes.byref(h),
                         ctypes.sizeof(h)):
                    raise OSError('could not prepare a MIDI input buffer')
                self.bufs.append((h, mem))
                if _call('midiInAddBuffer', mm.midiInAddBuffer, self.hin, ctypes.byref(h), ctypes.sizeof(h)):
                    raise OSError('could not give winmm a MIDI input buffer')
            if _call('midiInStart', mm.midiInStart, self.hin):
                raise OSError('could not start MIDI input %r' % ins[i])
        except BaseException:
            self.close()
            raise
        time.sleep(0.1)     # a message sent within ~50 ms of the start can be lost (loopMIDI, measured)

    def send(self, raw):
        mm, hout = self.mm, self.hout
        mem = ctypes.create_string_buffer(bytes(raw), len(raw))
        h = MIDIHDR(lpData=ctypes.cast(mem, ctypes.c_void_p), dwBufferLength=len(raw))
        rc = _call('midiOutPrepareHeader', mm.midiOutPrepareHeader, hout, ctypes.byref(h), ctypes.sizeof(h))
        if rc:
            raise OSError('could not prepare a MIDI message (winmm error %d)' % rc)
        rc = _call('midiOutLongMsg', mm.midiOutLongMsg, hout, ctypes.byref(h), ctypes.sizeof(h))
        if rc:
            # not queued: the header can be unprepared and the buffer let go
            _call('midiOutUnprepareHeader', mm.midiOutUnprepareHeader, hout, ctypes.byref(h), ctypes.sizeof(h))
            raise OSError('could not send to the MIDI port (winmm error %d)' % rc)
        end = time.monotonic() + 5
        while not h.dwFlags & MHDR_DONE:
            if time.monotonic() > end:
                # winmm still holds the buffer: midiOutReset gives it back; until it is back it
                # must stay alive and prepared
                _call('midiOutReset', mm.midiOutReset, hout)
                if h.dwFlags & MHDR_DONE:
                    _call('midiOutUnprepareHeader', mm.midiOutUnprepareHeader, hout, ctypes.byref(h),
                          ctypes.sizeof(h))
                else:
                    self.held.append((h, mem))
                raise OSError('the MIDI port did not take a message in 5 s')
            time.sleep(0.001)
        _call('midiOutUnprepareHeader', mm.midiOutUnprepareHeader, hout, ctypes.byref(h), ctypes.sizeof(h))

    def _drain(self):
        while self.bufs and self.bufs[0][0].dwFlags & MHDR_DONE:
            h, mem = self.bufs.popleft()
            self.pending += mem.raw[:h.dwBytesRecorded]
            h.dwBytesRecorded = 0
            h.dwFlags &= ~MHDR_DONE
            self.bufs.append((h, mem))
            _call('midiInAddBuffer', self.mm.midiInAddBuffer, self.hin, ctypes.byref(h), ctypes.sizeof(h))
        while True:                             # whole messages out of what came
            start = self.pending.find(0xF0)
            if start < 0:
                self.pending.clear()
                return
            end = self.pending.find(0xF7, start)
            if end < 0:
                del self.pending[:start]
                return
            self.msgs.append(bytes(self.pending[start:end + 1]))
            del self.pending[:end + 1]

    def receive(self, timeout):
        end = time.monotonic() + timeout
        while True:
            self._drain()
            if self.msgs:
                return self.msgs.popleft()
            if time.monotonic() >= end:
                return None
            time.sleep(0.002)

    def close(self):
        """Gives the ports back. After a hung call nothing more is called (it would only hang
        behind it): the handles go with the process (exit_if_stuck)."""
        if self in OPEN:
            OPEN.remove(self)
        hin, hout, self.hin, self.hout = self.hin, self.hout, wintypes.HANDLE(), wintypes.HANDLE()
        if WATCHDOG.stuck:
            return
        mm = self.mm
        if hin:
            _call('midiInStop', mm.midiInStop, hin)
            _call('midiInReset', mm.midiInReset, hin)            # gives every input buffer back
            for h, _mem in self.bufs:
                _call('midiInUnprepareHeader', mm.midiInUnprepareHeader, hin, ctypes.byref(h), ctypes.sizeof(h))
            _call('midiInClose', mm.midiInClose, hin)
        if hout:
            _call('midiOutReset', mm.midiOutReset, hout)          # gives any SysEx still queued back
            for h, _mem in self.held:
                _call('midiOutUnprepareHeader', mm.midiOutUnprepareHeader, hout, ctypes.byref(h),
                      ctypes.sizeof(h))
            self.held = []
            _call('midiOutClose', mm.midiOutClose, hout)
