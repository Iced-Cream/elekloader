# +Drive storage

How the Drive Loader keeps +Drive mods' storage fields, and the `/mods/.store` file
(docs/DRIVE.md has the rest of the boot link).

A +Drive mod's storage fields go in the same bytes as the flashed build's,
so saves, write-through, SysEx and library sounds carry them as they carry
flashed fields. The loader places them at boot; `elekloader/drive_store.py`
is that allocator on the computer, and `js/src/drivestore.ts` its port (the
same placements, `.store` bytes and notes: `js/test/drivestore.test.ts`).
The loader (`mods/drive-loader-ar2/dstore.c`) is its port to C, checked
against the same vectors (`tests/test_drive_store_host.py`, which also runs
random sets against `drive_store.py`), and `elekloader link --device-layout
--store FILE` runs it inside the boot link's twin (`store.bin`,
`store_gens.bin` and the five tables; `tests/test_drive_link_store.py`
compares the C link and the twin through a run of boots). A build keeps
+Drive storage when its descriptor has the six scopes, the five tables and
core 0.14's `core_store_gens`; elsewhere pass 1 refuses `storage` as before. A field the core can't keep (a
`"track"`, a `"mod"` kit field, FORMAT.md's "Mod storage" rules) is a `format`
refusal; a room refusal (`store`) has the detail `WHAT NEED HAVE`: a scope,
`codes` or a table (`core_lock_codes`, `core_field_inits`, `core_handles`),
what the set needs and what there is.
A `.store` past the loader's own room (64 KB, 512 fields or parked fields,
256 of each code and CC list) reads as none, as a bad one does.

It reads only what the unit can read: each scope's room, used bits and
generation (the descriptor's storage record), the layout ID and ancestors
(`core_store_ids`), the codes, CCs and inits the build gives its own
fields (`core_lock_codes`, `core_lock_ccs`, `core_field_inits`), and
whether the core exports `core_lfo_dsts`. The
descriptor alone (`/mods/.build`) is enough for `fit`, not for placing.

- **Pool**: a scope's bits from the build's used bits to its room. Fields
  go in from the room's top down, in (mod id, symbol) order (UTF-8 bytes),
  so a later flashed build that grows from its used bits meets them late.
- **Kept**: a field keeps its bits while its mod declares it with the same
  scope, width and init.
- **Parked**: a field no chosen mod declares keeps its bits and values; the
  core counts it as owned, and it gets its place back when its mod
  returns. `forget` (FORGET DATA on the MODS page: mods/drive-loader-ar2/PAGE.md,
  "Saved data") drops a parked mod's fields, codes and CCs; their bits are given out again only by a repack.
- **Repack**: when a scope's never-used bits (below its low mark) run out,
  or the flashed build repacked the scope, grew into a field or has less
  room, the scope gets a new generation, its parked fields are dropped and
  its fields are packed again from the top. Items saved before load the
  scope at defaults, flashed fields too. A flashed repack alone gives the
  scope the build's generation.
- **Codes**: from the range's top down (127, 126, ...), past the build's
  highest code; kept while the field keeps its place, kept for a parked
  field, and the one freed longest ago is given out once the codes above
  the build's are gone. A code the build has taken since is given up. On
  the Analog Four MKII all of this is per track kind (0x70..0x7f each): a
  sound field's code is the synth tracks', a kit field's the FX track's, or
  the CV track's with `"track": "cv"`; a code freed in one kind is given out
  again only in that kind, and a field whose kind changes takes a new code.
- **CCs**: from the device's pool, from its end, past the build's own; a
  kit field skips those stock maps on the FX channel (on the A4, those the
  FX or CV tables map). A full `core_lock_ccs` leaves a field on its NRPN
  only.
- **LFO destinations**: an `"lfo"` field is an LFO destination only where
  the core keeps the LFO's code in its own field of that scope
  (`core_lfo_dst` sound, `core_fx_lfo_dst` kit, 7 bits each). A build
  places one only for a flashed `"lfo"` field, so with a core that keeps
  them live (core-ar2 0.14's `core_lfo_dsts`) the allocator places the
  core's field as one more field of the core's id, only while a chosen mod
  has an `"lfo"` field of that scope and the build places none, and the
  loader writes its descriptor into `core_lfo_dsts`. It counts in the room,
  parks and comes back like a mod's field. The A4 has none of this: its
  LFOs take `"mod"` fields, so the link refuses `"lfo"`, and a kit field
  may be `"mod"`.
- **Room**: `fit` refuses the last mod in id order while a scope, the free
  codes (on the A4 each kind's: `codes-synth`, `codes-fx`, `codes-cv`), or
  `core_lock_codes`', `core_field_inits`' or `core_handles`' spare entries
  are short, and checks again.
- **Layout ID**: the flashed ID while `.store` holds nothing and no
  generation moved; otherwise the first 4 bytes of a SHA-256 of `ELKDRIVE`,
  the flashed ID, each scope's generation, every field (parked too: u8
  scope, u8 bits, u16 offset, u32 init, then the mod id and symbol, each a
  u8 length and its bytes, by scope then offset) and every code and freed
  code (u8 code, the two names, by code; on the A4 by kind then code, each
  after its kind's number), 0 read as 1. A park moves no bit,
  so it keeps the ID. The ancestors are the last 15 live IDs, then the
  flashed ID and its ancestors, at most 15.

**A later build** keeps the +Drive's codes, CCs and pool ids free when it is given the
unit's `.store` (`elekloader mods get .store`, then `elekloader.patch
--drive-store .store`, with `--drive-units .units` when the loader's are split:
[PROJECTS.md](../mods/drive-loader-ar2/PROJECTS.md), [the A4's](../mods/drive-loader-a4mk2/PROJECTS.md)). The lockfile keeps
what it read under `"drive"` (each scope's low mark, the codes and CCs the
+Drive's fields and parked fields hold; on the A4 the codes per track kind,
and a field skips only its own kind's; and `"pool_ids"`, `{pool: [id]}`,
the ids the +Drive's mods hold and freed), so later builds keep them free too
until another `.store` replaces it (`--drive-store none` drops it). A new
flashed code, CC or pool id skips the +Drive's, and a freed one is given out again
only when it is not one of them; only when nothing else is left does the
build take one, with a note, and the loader gives the +Drive field or mod another.
Bits can't be kept so, as the loader reads the used bits as one mark: a build that grows past a scope's low mark, or repacks a scope the
+Drive keeps bits in, is placed as before, and a note names the scope the
loader repacks at its next boot.

**/mods/.store** (format 1, big-endian, records 4-aligned; format 2 or 3 on
the A4), rewritten only when its bytes change; a missing, short or bad file
(magic, format, size, CRC) reads as none, a fresh placement:

| offset | |
|---|---|
| +0x00 | `DLST`, u16 format, u16 0, u32 size, u32 CRC-32 of the file with this word 0 |
| +0x10 | u32 the flashed layout ID it was written for, u32 the live layout ID |
| +0x18 | u8 next code, u8 ID count, u16 counts: fields, parked fields, codes, freed codes, CCs, freed CCs; u16 0 |
| +0x28 | per scope (sound, kit, global, track, pattern, project): u8 flashed generation, u8 live generation, u16 0, u32 low mark |
| then | the IDs, u32 each, newest first |
| then | fields (by scope, offset), then parked fields (oldest first): u8 scope, u8 bits, u16 offset, u32 init, u8 and u8 the names' lengths, u16 0, the names, zeros to 4 |
| then | codes (by code), freed codes (oldest first), CCs (by CC), freed CCs: u8 code or CC, u8 and u8 the names' lengths, u8 0, the names, zeros to 4 |

Format 2 (the A4, codes per track kind) is format 1 with: +0x18 the synth
tracks' next code, +0x26 the FX track's and +0x27 the CV track's (format 1's
u16 0); each code and freed code record's last header byte its kind (1 synth,
2 FX, 3 CV); codes by kind, then code.

Format 3 (the A4 with +Drive knob ids, written only when there are any) is
format 2 with, after the CC records: u16 runs, u16 freed runs, u32 the next
knob id, then each run and freed run (oldest first): u32 first id, u16
count, u8 the mod's name length, u8 0, the name, zeros to 4. Not part of the
layout ID.

Format 4 (the Rytm with +Drive knob ids, drive-loader-ar2 0.8; written only
when there are any) is format 1 with the same runs after the CC records. A
loader before 0.8 reads a format 4 file as none: going back to one after a
boot that gave knob ids places +Drive storage afresh.

Formats 6 (the A4, drive-loader-a4mk2 0.5) and 5 (the Rytm, 0.17), with +Drive pool
ids, written only when there are any, are formats 3 and 4 with the runs'
part always there and, after it: u16 ids, u16 freed ids, then each id (by
pool, then id) and each freed id (freed longest ago first): u16 id, u16 the
mod's index of it, u8 the pool's name length, u8 the mod's name length,
u16 0, the two names, zeros to 4. Not part of the layout ID. An older
loader reads them as none.

`js/tools/drivestore_vectors.py` writes the runs in
`js/test/drivestore-vectors.json` and, for the A4,
`js/test/drivestore-a4-vectors.json` (placements, notes and `.store`
bytes); each loader's host test replays its file
(tests/test_drive_store_host.py, tests/test_drive_a4_dstore_host.py).
