# SPDX-License-Identifier: GPL-2.0-or-later
"""TELOS's SysEx on the Rytm (drive-loader-ar2 0.13, telos.c; decided 2026-11-30): the other
boxes' commands, as TELOS's tools/telos.py sends them, mapped onto /mods. From 0.14 the list is the
hidden library (/mods/.lib, lib.h; decision 23); an upload is written straight to a reserved run of
the store's sectors, whatever the stage's size, and replaces the same-name entry, its
pointers kept, or makes a new entry with a pointer in transfers/; SET through the MODS page's
check, written to /mods/active only when the whole set loads; DELETE refused for a mod in the build
or in use, else the entry and every pointer to it go; FORMAT refused while mods run; RESTART as
APPLY & RESTART.
tests/drive_telos_host.c builds telos.c and store.c for the computer over a card in RAM, the
check stubbed.

    python tests/test_drive_telos.py

Needs a C compiler (cc)."""
import os
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
AR2 = os.path.join(os.path.dirname(HERE), 'mods', 'drive-loader-ar2')
DS_DATA, DS_END = 0x3040 + 2 * 320 + 8, 0x511f0      # fs.h: the store's data sectors
STAGE = 4096                                         # the host's stage

HDR = bytes((0xF0, 0x7D, 0x54, 0x4C))
INFO, ENTRY, BEGIN, DATA, END, SET, DELETE, RESTART, ABORT, FORMAT, READ = range(1, 12)
OK, BUSY, BAD, NO_STORE, EXISTS, DIR_FULL, NO_ROOM, ORDER, CRC, WRITE, NOT_FOUND, NO_UPLOAD = range(12)
NO_FIT, IN_USE, RUNNING = 12, 13, 14


def pack7(data):
    out = bytearray()
    for i in range(0, len(data), 7):
        g = data[i:i + 7]
        out.append(sum(0x40 >> j for j, b in enumerate(g) if b & 0x80))
        out += bytes(b & 0x7F for b in g)
    return bytes(out)


def unpack7(data):
    out = bytearray()
    for i in range(0, len(data), 8):
        hi = data[i]
        for j, b in enumerate(data[i + 1:i + 8]):
            out.append(b | (0x80 if hi & (0x40 >> j) else 0))
    return bytes(out)


def req(cmd, seq, body=b''):
    return 'sx ' + (HDR + bytes((cmd, seq)) + pack7(body) + b'\xf7').hex()


def name(s, n=32):
    b = s.encode()[:n - 1]
    return b + bytes(n - len(b))


def parse(line):
    raw = bytes.fromhex(line.split()[1])
    assert raw[:4] == HDR and raw[-1] == 0xF7 and raw[4] & 0x40, raw
    plain = unpack7(raw[6:-1])
    return raw[4] & 0x3F, raw[5], plain[0], plain[1:]


def mod(text):
    return text.replace(' ', '_')


class TelosTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.work = tempfile.TemporaryDirectory()
        cls.exe = os.path.join(cls.work.name, 'drive_telos_host')
        subprocess.run(['cc', '-O1', '-Wall', '-Wno-unused-function', '-Wno-format-truncation', '-DDL_HOST', '-DDL_PAYLOAD_SKIP',
                        '-I', AR2, '-o', cls.exe, os.path.join(HERE, 'drive_telos_host.c'), os.path.join(AR2, 'telos.c'), os.path.join(AR2, 'store.c'),
                        os.path.join(AR2, 'lib.c')],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.work.cleanup()

    def run_(self, *lines):
        r = subprocess.run([self.exe], capture_output=True, text=True, check=True, input='\n'.join(lines) + '\n')
        for bad in ('TOO LONG', 'NOSTAGE', 'PUT FAILED'):
            self.assertNotIn(bad, r.stdout)
        return r.stdout.splitlines()

    def replies(self, *lines):
        return [parse(o) for o in self.run_(*lines) if o.startswith(('OUT ', 'DIN '))]

    TREE = ['file .lib/a.elemod AAAA', 'file .lib/b.elemod BBBBBB', 'file .lib/c.elemod C',
            'file .lib/a-2.elemod DUP', 'file a.elemod LIB:', 'file drums/b.elemod LIB:',
            'file drums/kicks/c.elemod LIB:', 'file drums/a.elemod LIB:a-2.elemod', 'file x/notes.txt n',
            'file active .lib/a.elemod %08x|' % zlib.crc32(b'AAAA'),
            'file .lib/' + 'q' * 40 + '.elemod long', 'boot .lib/a.elemod 1 0', 'boot .lib/b.elemod 2 17']

    def listing(self, *extra):
        lines = list(self.TREE) + list(extra) + [req(INFO, 1), 'tick 30']
        out = self.replies(*lines)
        cmd, seq, st, body = out[0]
        n = struct.unpack_from('>H', body, 2)[0]
        for i in range(n):                       # one at a time, each answered at the next tick
            lines += [req(ENTRY, 2 + i, bytes((i,))), 'tick 1']
        return self.replies(*lines)

    def test_info_and_entries_list_the_tree_flat(self):
        out = self.listing()
        cmd, seq, st, body = out[0]
        self.assertEqual((cmd, seq, st), (INFO, 1, OK))
        proto, store, n, most, secs, free, largest = struct.unpack_from('>BBHHIII', body)
        self.assertEqual((proto, store, n, most), (2, 1, 4, 256))   # protocol 2: READ (0.21)
        # the store's data sectors, its free ones and its largest free run
        room = [o for o in self.run_(*self.TREE, 'room') if o.startswith('ROOM')][0].split()
        self.assertEqual((secs, free, largest), (DS_END - DS_DATA, int(room[2]) // 512, int(room[1]) // 512))
        self.assertLess(free, secs)
        self.assertEqual(body[18:21], b'0.5')
        ents = {}
        for cmd, seq, st, b in out[1:]:
            self.assertEqual((cmd, st), (ENTRY, OK))
            nm = b[12:44].rstrip(b'\0').decode()
            ents[nm] = (b[0], b[1], b[2], struct.unpack_from('>II', b, 4), b[44:60].rstrip(b'\0').decode())
        # the library's entries, each once: drums/a.elemod points to a-2.elemod; the long name, the
        # pointers and notes.txt not listed
        self.assertEqual(ents, {
            'a.elemod': (1, 1, 0, (4, zlib.crc32(b'AAAA')), 'a'),
            'b.elemod': (0, 2, 17, (6, 0), 'b'),
            'c.elemod': (0, 0, 0, (1, 0), 'c'),
            'a-2.elemod': (0, 0, 0, (3, 0), 'a-2'),
        })

    def read(self, nm, off=0, *extra):
        out = self.replies(*self.TREE, *extra, req(READ, 9, struct.pack('>I', off) + name(nm)), 'tick 30')
        cmd, seq, st, body = out[-1]
        self.assertEqual((cmd, seq), (READ, 9))
        if st != OK:
            return st, None, None
        total, at = struct.unpack_from('>II', body)
        self.assertEqual(at, off)
        return st, total, body[8:]

    def test_read_gives_the_build_status_files_and_entries(self):
        """READ (0.21, protocol 2): with no /mods route, TELOS is the only way to read them"""
        self.assertEqual(self.read('.build'), (OK, 16, b'ELKD\0\0\0\x01\0\0\0\x10\x01\x02\x03\x04'))
        self.assertEqual(self.read('.status'), (OK, 31, b'drive-loader route\nhost status\n'))
        st, total, data = self.read('active')
        self.assertEqual((st, data), (OK, ('.lib/a.elemod %08x\n' % zlib.crc32(b'AAAA')).encode()))   # the harness's | is a newline
        self.assertEqual(self.read('b.elemod'), (OK, 6, b'BBBBBB'))           # a listed entry: its library file
        self.assertEqual(self.read('b.elemod', 4), (OK, 6, b'BB'))
        self.assertEqual(self.read('b.elemod', 6), (OK, 6, b''))              # at the end: the size only
        self.assertEqual(self.read('.store', 0, 'file .store SSSS'), (OK, 4, b'SSSS'))
        self.assertEqual(self.read('.store')[0], NOT_FOUND)
        self.assertEqual(self.read('notes.txt')[0], NOT_FOUND)                # not a listed entry
        self.assertEqual(self.read('.lib')[0], NOT_FOUND)

    def test_read_takes_384_bytes_a_reply(self):
        big = 'file .lib/big.elemod ' + 'x' * 1300
        st, total, data = self.read('big.elemod', 0, big)
        self.assertEqual((st, total, len(data)), (OK, 1300, 384))
        st, total, data = self.read('big.elemod', 1152, big)
        self.assertEqual((st, total, len(data)), (OK, 1300, 148))

    def test_a_full_read_reply_fits_cores_512_byte_send(self):
        """core_midi_try_send refuses a message over 512 bytes: a full READ reply, packed, stays under"""
        big = 'file .lib/big.elemod ' + 'x' * 1300
        out = [o for o in self.run_(*self.TREE, big, req(READ, 9, struct.pack('>I', 0) + name('big.elemod')),
                                    'tick 30') if o.startswith('OUT ')]
        raw = bytes.fromhex(out[-1].split()[1])
        self.assertLessEqual(len(raw), 512)
        self.assertEqual(parse(out[-1])[2], OK)

    def test_reads_of_the_same_name_dont_wait_for_a_tick(self):
        """the UI task looks the name up; the MIDI task answers the rest of the file at once"""
        text = ''.join(chr(65 + i % 26) for i in range(1300))
        big = 'file .lib/big.elemod ' + text

        def rd(seq, nm, off=0):
            return req(READ, seq, struct.pack('>I', off) + name(nm))
        first = [*self.TREE, big, rd(1, 'big.elemod'), 'tick 30']
        rest = [rd(2 + i, 'big.elemod', off) for i, off in enumerate((384, 768, 1152, 1300))]
        out = self.replies(*first, *rest)
        self.assertEqual([(s, st) for _c, s, st, _b in out], [(i, OK) for i in range(1, 6)])
        self.assertEqual(b''.join(b[8:] for _c, _s, _st, b in out), text.encode())
        self.assertEqual({struct.unpack_from('>I', b)[0] for _c, _s, _st, b in out}, {1300})
        # .build too; .status is built for each read, and another name is looked up: a tick each
        out = self.replies(*self.TREE, rd(1, '.build'), 'tick 30', rd(2, '.build', 8))
        self.assertEqual((out[1][1:3], out[1][3][8:]), ((2, OK), b'\0\0\0\x10\x01\x02\x03\x04'))
        self.assertEqual(len(self.replies(*self.TREE, rd(1, '.status'), 'tick 30', rd(2, '.status'))), 1)
        self.assertEqual(len(self.replies(*first, rd(2, 'b.elemod'))), 1)
        # a name refused isn't kept, and a reply the sender can't take goes at a tick
        self.assertEqual(len(self.replies(*self.TREE, rd(1, 'no.elemod'), 'tick 30', rd(2, 'no.elemod'))), 1)
        self.assertEqual(len(self.replies(*first, 'sendfail 1', rest[0])), 1)
        self.assertEqual(len(self.replies(*first, 'sendfail 1', rest[0], 'tick 1')), 2)

    def test_a_change_has_the_name_looked_up_again(self):
        def rd(seq):
            return req(READ, seq, struct.pack('>I', 0) + name('c.elemod'))
        start = [*self.TREE, rd(1), 'tick 30']
        lines = start + self.upload('c.elemod', b'NEW!', seq=10)
        n = len(self.replies(*lines))
        self.assertEqual(len(self.replies(*lines, rd(2))), n)                 # not at once
        out = self.replies(*lines, rd(2), 'tick 30', rd(3))                   # looked up, then at once
        self.assertEqual([(s, st, b[8:]) for _c, s, st, b in out[-2:]], [(2, OK, b'NEW!'), (3, OK, b'NEW!')])
        out = self.replies(*start, req(DELETE, 2, name('c.elemod')), 'tick 30', rd(3), 'tick 30')
        self.assertEqual([(s, st) for _c, s, st, _b in out], [(1, OK), (2, OK), (3, NOT_FOUND)])

    def test_entry_past_the_end_and_a_bad_command(self):
        out = self.replies(*self.TREE, req(ENTRY, 5, b'\x09'), 'tick 30', req(0x22, 6))
        self.assertEqual([(c, s, st) for c, s, st, _b in out], [(ENTRY, 5, NOT_FOUND), (0x22, 6, BAD)])

    def test_a_request_while_one_is_carried_out_is_busy(self):
        out = self.replies(*self.TREE, req(INFO, 1), req(INFO, 2), 'tick 30', req(INFO, 3), 'tick 30')
        self.assertEqual([(c, s, st) for c, s, st, _b in out], [(INFO, 2, BUSY), (INFO, 1, OK), (INFO, 3, OK)])

    def test_not_telos_is_not_taken(self):
        out = self.run_('sx f000203c7d01f7')
        self.assertEqual(out, ['NOT TAKEN'])

    def upload(self, nm, data, on=0, seq=10, crc=None, chunk=512):
        c = zlib.crc32(data) if crc is None else crc
        lines = [req(BEGIN, seq, struct.pack('>IIB', len(data), c, on) + name(nm) + name(nm[:15], 16)), 'tick 30']
        for i, off in enumerate(range(0, len(data), chunk)):
            lines.append(req(DATA, seq + 1 + i, struct.pack('>I', off) + data[off:off + chunk]))
        lines += [req(END, (seq + 100) & 0x7F), 'tick 40']
        return lines

    def test_an_upload_goes_to_transfers_and_a_same_name_one_replaces_where_it_is(self):
        new = b'N' * 1300
        out = self.run_(*self.TREE, *self.upload('new.elemod', new), 'tree')
        r = [parse(o) for o in out if o.startswith('OUT ')]
        self.assertEqual([st for _c, _s, st, _b in r], [OK, OK, OK, OK, OK])
        self.assertEqual(struct.unpack('>I', r[1][3])[0], 512)        # DATA answers where it got to
        self.assertIn('.lib/new.elemod=1300', out[-1])               # the entry, and its pointer
        self.assertIn('transfers/new.elemod=4', out[-1])
        out = self.run_(*self.TREE, *self.upload('c.elemod', b'C2' * 10), 'tree')
        self.assertIn('.lib/c.elemod=20', out[-1])                   # the entry replaced, its pointer kept
        self.assertIn('drums/kicks/c.elemod=4', out[-1])
        self.assertNotIn('transfers', out[-1])                       # no second pointer
        out = self.run_(*self.TREE, 'file transfers/new.elemod LIB:a.elemod', *self.upload('new.elemod', b'N'), 'tree')
        self.assertIn('transfers/new-2.elemod=14', out[-1])          # the name taken there: -2, naming new
        self.assertIn('transfers/new.elemod=12', out[-1])            # the other one's, kept

    def test_an_upload_onto_an_empty_store_makes_its_folders(self):
        """The raw store (0.21) keeps no file without its folder, and a store a flash from stock
        started has no .lib or transfers: END makes them (emulator, 2026-12-17: the first PUT on
        P22S and P21S answered WRITE, "open failed: .lib/...")."""
        out = self.run_(*self.upload('new.elemod', b'N' * 700), 'tree')
        r = [parse(o) for o in out if o.startswith('OUT ')]
        self.assertEqual([st for _c, _s, st, _b in r], [OK, OK, OK, OK])
        self.assertIn('.lib/new.elemod=700', out[-1])
        self.assertIn('transfers/new.elemod=4', out[-1])

    def test_upload_order_crc_and_abort(self):
        data = b'Z' * 1100
        lines = self.TREE + [req(BEGIN, 1, struct.pack('>IIB', len(data), zlib.crc32(data), 0) + name('z.elemod')
                                 + name('z', 16)), 'tick 30',
                             req(DATA, 2, struct.pack('>I', 512) + data[512:1024]),       # out of order
                             req(DATA, 3, struct.pack('>I', 0) + data[:512]),
                             req(ABORT, 4), req(DATA, 5, struct.pack('>I', 512) + data[512:1024]),
                             'busy']
        out = self.run_(*lines)
        r = [parse(o) for o in out if o.startswith('OUT ')]
        self.assertEqual([st for _c, _s, st, _b in r], [OK, ORDER, OK, OK, NO_UPLOAD])
        self.assertEqual(out[-1], 'BUSY 0 0')                        # the stage was never taken
        out = self.replies(*self.TREE, *self.upload('z.elemod', data, crc=1234))
        self.assertEqual(out[-1][2], CRC)
        out = self.run_(*self.TREE, req(BEGIN, 1, struct.pack('>IIB', (DS_END - DS_DATA) * 512, 0, 0) + name('big.elemod')
                                        + name('b', 16)), 'tick 30',
                        req(BEGIN, 2, struct.pack('>IIB', 5, 0, 0) + name('../x.elemod') + name('b', 16)),
                        'tick 30', req(BEGIN, 3, struct.pack('>IIB', 5, 0, 0) + name('x.txt') + name('b', 16)),
                        'tick 30')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT ')], [NO_ROOM, BAD, BAD])

    def test_an_upload_left_gives_its_run_back(self):
        big = 64 << 20
        out = self.run_(*self.TREE, 'room', req(BEGIN, 1, struct.pack('>IIB', big, 0, 0) + name('z.elemod')
                                                + name('z', 16)), 'tick 30', 'room', 'tick 250', 'room')
        rooms = [int(o.split()[2]) for o in out if o.startswith('ROOM')]
        self.assertEqual(rooms[0] - rooms[1], big)                   # reserved while it lasts
        self.assertEqual(rooms[2], rooms[0])                         # 10 s without DATA: back

    def test_an_upload_larger_than_the_stage(self):
        """The file goes to the store as it comes, so the stage's size doesn't limit it (Sidecar's client with
        its services, 4,009,637 bytes, met NO_ROOM over a 3,878,912-byte stage)."""
        data = bytes(range(0x20, 0x7f)) * (3 * STAGE // 95) + b'tail'
        self.assertGreater(len(data), 2 * STAGE)
        out = self.run_(*self.TREE, *self.upload('big.elemod', data), 'cat .lib/big.elemod')
        self.assertEqual({parse(o)[2] for o in out if o.startswith('OUT')}, {OK})
        self.assertIn('NOTE saved .lib/big.elemod', out)
        self.assertEqual(out[-1], 'CAT ' + data.decode())

    def test_a_store_write_that_fails(self):
        data = b'W' * 700
        begin = req(BEGIN, 1, struct.pack('>IIB', len(data), zlib.crc32(data), 0) + name('w.elemod') + name('w', 16))
        first, last = req(DATA, 2, struct.pack('>I', 0) + data[:512]), req(DATA, 3, struct.pack('>I', 512) + data[512:])
        out = self.run_(*self.TREE, begin, 'tick 30', 'writefail 1', first, first, last, req(END, 4), 'tick 40', 'tree')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')], [OK, WRITE, OK, OK, OK])   # sent again
        self.assertIn('.lib/w.elemod=700', out[-1])
        out = self.run_(*self.TREE, 'room', begin, 'tick 30', first, last, 'writefail 99', req(END, 4), 'tick 40',
                        'writefail 0', 'tree', 'room')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')][-1], WRITE)
        self.assertNotIn('w.elemod', out[-2])
        self.assertEqual([o for o in out if o.startswith('ROOM')][0], out[-1])      # its run back

    def test_an_upload_over_a_file_waits_while_the_page_reads(self):
        """The commit frees the old file's run, which the next upload may take: not under a read. The host asks
        again on BUSY."""
        data = b'B2'
        lines = self.upload('b.elemod', data)
        end = [i for i, l in enumerate(lines) if l.startswith('sx ')][-1]
        out = self.run_(*self.TREE, *lines[:end], 'reading 1', lines[end], 'cat .lib/b.elemod', 'reading 0',
                        *lines[end:], 'cat .lib/b.elemod')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')], [OK, OK, BUSY, OK])
        cats = [o for o in out if o.startswith('CAT')]
        self.assertNotEqual(cats[0], 'CAT B2')
        self.assertEqual(cats[1], 'CAT B2')

    def test_a_route_upload_and_telos_keep_their_own_runs(self):
        """TELOS's reservation is a slot of its own (DS_RES_TELOS): the store's others don't drop it."""
        data = b'R' * 700
        lines = [req(BEGIN, 10, struct.pack('>IIB', len(data), zlib.crc32(data), 0) + name('r.elemod')
                     + name('r', 16)), 'tick 30', 'file other.elemod written meanwhile']
        lines += [req(DATA, 11, struct.pack('>I', 0) + data[:512]), req(DATA, 12, struct.pack('>I', 512) + data[512:]),
                  req(END, 13), 'tick 40', 'tree']
        out = self.run_(*self.TREE, *lines)
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')], [OK, OK, OK, OK])
        self.assertIn('.lib/r.elemod=700', out[-1])
        self.assertIn('other.elemod=', out[-1])

    def test_set_on_checks_the_whole_set_and_writes_active(self):
        out = self.run_(*self.TREE, req(SET, 1, b'\x01' + name('c.elemod')), 'tick 60', 'cat active')
        checks = [o for o in out if o.startswith('CHECK')]
        self.assertEqual(checks, ['CHECK 2 .lib/a.elemod .lib/c.elemod'])
        self.assertEqual(parse([o for o in out if o.startswith('OUT')][0])[2], OK)
        self.assertEqual(out[-1], 'CAT # chosen over TELOS|.lib/a.elemod %08x|.lib/c.elemod %08x|'
                         % (zlib.crc32(b'AAAA'), zlib.crc32(b'C')))

    def test_set_refused_names_the_refusal_and_writes_nothing(self):
        out = self.run_(*self.TREE, 'file .lib/c.elemod REFUSE', req(SET, 1, b'\x01' + name('c.elemod')),
                        'tick 60', 'cat active')
        cmd, seq, st, body = parse([o for o in out if o.startswith('OUT')][0])
        self.assertEqual((cmd, st), (SET, NO_FIT))
        code, _z, arg = struct.unpack_from('>BBH', body)
        self.assertEqual((code, arg, body[4:].rstrip(b'\0')), (17, 5, b'x'))
        self.assertEqual(out[-1], 'CAT .lib/a.elemod %08x|' % zlib.crc32(b'AAAA'))

    def test_set_off_leaves_the_file_out(self):
        out = self.run_(*self.TREE, req(SET, 1, b'\x00' + name('a.elemod')), 'tick 60', 'cat active')
        self.assertIn('CHECK 0', out)
        self.assertEqual(out[-1], 'CAT # chosen over TELOS|')

    def test_set_waits_for_the_pages_save(self):
        out = self.replies(*self.TREE, 'pagebusy 1', req(SET, 1, b'\x01' + name('c.elemod')), 'tick 60')
        self.assertEqual(out[0][2], BUSY)

    def test_an_end_whose_set_meets_a_busy_page_is_asked_again(self):
        """the file is saved by the first END, so the next ones are for its SET, not S_NO_UPLOAD"""
        lines = [*self.TREE, 'pagebusy 1', *self.upload('new.elemod', b'NEW', on=1)]
        n = len(self.replies(*lines))
        self.assertEqual(self.replies(*lines)[-1][:3], (END, 110, BUSY))
        out = self.run_(*lines, req(END, 1), 'tick 60', 'pagebusy 0', req(END, 2), 'tick 60', req(END, 3), 'tick 60',
                        'cat active')
        self.assertEqual([parse(o)[1:3] for o in out if o.startswith('OUT')][n:], [(1, BUSY), (2, OK), (3, NO_UPLOAD)])
        self.assertEqual(out[-1], 'CAT # chosen over TELOS|.lib/a.elemod %08x|.lib/new.elemod %08x|'
                         % (zlib.crc32(b'AAAA'), zlib.crc32(b'NEW')))
        # a file already in /mods/active: its line takes the new CRC
        out = self.run_(*self.TREE, 'pagebusy 1', *self.upload('a.elemod', b'NEW'), 'pagebusy 0', req(END, 1),
                        'tick 60', 'cat active')
        self.assertEqual(out[-1], 'CAT # chosen over TELOS|.lib/a.elemod %08x|' % zlib.crc32(b'NEW'))
        # another request in between: that END is over
        out = self.replies(*lines, 'pagebusy 0', req(INFO, 1), 'tick 30', req(END, 2), 'tick 60')
        self.assertEqual(out[-1][:3], (END, 2, NO_UPLOAD))

    def test_end_with_on_sets_it_and_answers_for_both(self):
        out = self.run_(*self.TREE, *self.upload('new.elemod', b'NEW', on=1), 'cat active')
        self.assertIn('CHECK 2 .lib/a.elemod .lib/new.elemod', out)
        self.assertEqual(parse([o for o in out if o.startswith('OUT')][-1])[:3:2], (END, OK))
        self.assertIn('.lib/new.elemod %08x' % zlib.crc32(b'NEW'), out[-1])

    def test_an_upload_over_a_file_in_the_build_gives_its_line_the_new_crc(self):
        out = self.run_(*self.TREE, *self.upload('a.elemod', b'A2'), 'cat active')
        self.assertIn('CHECK 1 .lib/a.elemod', out)
        self.assertEqual(out[-1], 'CAT # chosen over TELOS|.lib/a.elemod %08x|' % zlib.crc32(b'A2'))

    def test_an_upload_over_a_file_in_use_waits_as_new(self):
        out = self.run_(*self.TREE, 'held .lib/a.elemod', *self.upload('a.elemod', b'A2', on=1), 'tree', 'cat active')
        self.assertFalse([o for o in out if o.startswith('CHECK')])  # the next boot gives it the new CRC
        self.assertIn('.lib/a.elemod.new=2', out[-2])
        self.assertEqual(out[-1], 'CAT .lib/a.elemod %08x|' % zlib.crc32(b'AAAA'))

    def test_delete_refuses_the_build_and_in_use(self):
        out = self.run_(*self.TREE, 'held .lib/b.elemod', 'file .lib/c.elemod.new N', 'file loose/c.elemod LIB:',
                        req(DELETE, 1, name('a.elemod')), 'tick 30',
                        req(DELETE, 2, name('b.elemod')), 'tick 30', req(DELETE, 3, name('c.elemod')), 'tick 30',
                        req(DELETE, 4, name('nope.elemod')), 'tick 30', req(DELETE, 5, name('a-2.elemod')),
                        'tick 30', 'tree')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')], [IN_USE, IN_USE, OK, NOT_FOUND, OK])
        self.assertNotIn('c.elemod', out[-1])                        # the entry, its update and every pointer
        self.assertNotIn('a-2', out[-1])
        self.assertNotIn('drums/a.elemod', out[-1])                  # a-2's pointer, of another name
        self.assertIn(' a.elemod=4', out[-1])                        # a.elemod's own, kept

    def test_format_refused_while_mods_run_then_wipes_everything(self):
        out = self.replies(*self.TREE, req(FORMAT, 1), 'tick 30')
        self.assertEqual(out[0][2], RUNNING)
        tree = [l for l in self.TREE if not l.startswith('boot')] + ['file .store S', 'dir empty/deeper']
        tree += ['file f%02d.elemod x' % i for i in range(40)]
        out = self.run_(*tree, req(FORMAT, 1), 'tick 30', 'tree')
        self.assertEqual(parse([o for o in out if o.startswith('OUT')][0])[2], OK)
        self.assertEqual(out[-1], 'TREE')

    def test_restart_answers_first(self):
        out = self.run_(*self.TREE, req(RESTART, 1), 'tick 1', req(INFO, 2), 'tick 20')
        self.assertEqual([parse(o)[2] for o in out if o.startswith('OUT')], [OK, BUSY])
        self.assertEqual(out[-3:], ['KEEP', 'GUARD OFF', 'RESTART'])
        out = self.run_(*self.TREE, 'sendfail 3', req(RESTART, 1), 'tick 30')
        self.assertEqual(out[-4:], ['OUT ' + out[-4].split()[1], 'KEEP', 'GUARD OFF', 'RESTART'])

    def test_din_answers_on_din(self):
        out = self.run_(*self.TREE, 'din ' + req(INFO, 1)[3:], 'tick 30')
        self.assertTrue(out[-1].startswith('DIN '))

    def test_a_reply_waits_for_the_sender(self):
        out = self.run_(*self.TREE, 'sendfail 2', req(INFO, 1), 'tick 30')
        self.assertEqual(len([o for o in out if o.startswith('OUT')]), 1)


if __name__ == '__main__':
    unittest.main()
