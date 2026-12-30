# SPDX-License-Identifier: GPL-2.0-or-later
"""a4-voices-check: a dump of voices_check in words.

    python decode.py DUMP [SINCE]     the counts, the captured notes and the log from entry SINCE on
"""
import math
import struct
import sys

FLAGS = ['START', 'TRIGLESS', 'RETRIG', 'ENDED', 'GATE', 'LEAD', 'TAKEN', 'LEFT']
HEAD = '>IHH14I'
FRAMES, CAPS = 32, 8


def hz(step):
    return step * 48000 / 2 ** 32


def note_of(step):
    return 69 + 12 * math.log2(hz(step) / 440) if step else -1


def sine_error(step, s):
    """how far the samples are from a sine at step whose level only rises (0 = none), as a share of the peak"""
    peak, worst = max(map(abs, s)) or 1, 0
    for n, x in enumerate(s):
        ph = (n * step) % 2 ** 32 / 2 ** 32
        want = math.sin(2 * math.pi * ph)
        if abs(want) > 0.05 and x * want < 0:
            worst = max(worst, abs(x) / peak)
    return worst


def main(argv):
    b = open(argv[0], 'rb').read()
    since = int(argv[1]) if len(argv) > 1 else 0
    h = struct.unpack_from(HEAD, b)
    if h[0] != 0x41345643 or h[1] != 1:
        raise SystemExit('%s: not a voices_check dump' % argv[0])
    log, tone, rep, starts, ends, logged, captured, tcalls, rcalls = h[2:11]
    bad = dict(zip(('equal', 'clear', 'stock', 'emac', 'call'), h[11:16]))
    print('ids: tone %d report %d; starts %d ends %d; calls: tone %d report %d; logged %d' % (
        tone, rep, starts, ends, tcalls, rcalls, logged))
    print('faults: %s' % ', '.join('%s %d' % x for x in bad.items()))
    at = struct.calcsize(HEAD)
    for i in range(CAPS):
        step, v = struct.unpack_from('>II', b, at)
        s = struct.unpack_from('>%di' % (2 * FRAMES), b, at + 8)
        at += 8 + 8 * FRAMES
        if i < captured:
            print('note %d: voice %d, %.2f Hz (note %.2f), peak %.3f of full, wrong sign %.3f, first %s' % (
                i, v, hz(step), note_of(step), max(map(abs, s)) / 0x3fffffff, sine_error(step, s), s[:3]))
    first = max(since, logged - log)
    for n in range(first, logged):
        blk, kind, v, t, x, *w = struct.unpack_from('>IBBBB6I', b, at + 32 * (n % log))
        k = '%4d block %08x v%d ' % (n, blk, v)
        if kind == 1:
            print(k + 't%d REQUEST notes %d of %s, granted %d type %d flags %08x trig %08x vel %08x %08x' % (
                t, x, list(struct.pack('>I', w[3])), w[0] >> 16, w[0] & 0xffff, w[1], w[2], w[4], w[5]))
        elif kind == 2:
            print(k + 'END')
        elif kind in (3, 4):
            print(k + 't%d %s amp %s level %08x vca %04x note %.3f / %.3f vel %d osc1 %08x (%.2f) owner %d' % (
                t, 'STATE' if kind == 3 else 'AMP  ', 'open' if x else 'shut', w[3], w[2] >> 16, w[0] / 65536, w[1] / 65536,
                (w[2] & 0xffff) >> 8, w[4], note_of((w[4] & 0x3fffff) << 9), w[5]))
        elif kind == 5:
            print(k + 't%d GLIDE %s %.3f / %.3f osc1 (%.2f)' % (t, 'on' if x else 'off', w[0] / 65536, w[1] / 65536,
                                                              note_of((w[4] & 0x3fffff) << 9)))
        else:
            f = w[0] >> 24
            c = w[0] & 0xff
            print(k + 't%d CALL %s [%s] note %d vel %d; track holds %s vel %s; osc1 %.2f osc2 %.2f s&h %d' % (
                t, {1: 'tone', 2: 'report'}[x], ' '.join(n for i, n in enumerate(FLAGS) if f >> i & 1), w[0] >> 16 & 0xff,
                w[0] >> 8 & 0xff, list(struct.pack('>I', w[1]))[:c], list(struct.pack('>I', w[2]))[:c],
                note_of(w[3]), note_of(w[4]), w[5] >> 8))
    return 1 if any(bad.values()) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
