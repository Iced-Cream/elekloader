# store-check (Analog Four MKII)

A test for [core-a4mk2](../../mods/core-a4mk2)'s mod storage: the Analog Rytm MKII's
[store-check](../store-check-ar2) with the A4's objects. It declares a field
in every scope and does nothing until asked:

| field | scope | bits |
|---|---|---|
| `sc_track` | pattern track | 16 |
| `sc_pattern` | pattern | 32 |
| `sc_sound` | sound | 32: inline with core-a4mk2 0.13 and older, in the sound's extension record with 0.14 (whose record handle takes 11 of the sound's 32 bits) |
| `sc_kit_a`, `sc_kit_b` | kit | 32 each |
| `sc_global_a`, `sc_global_b` | global slot | 32 and 8 |
| `sc_project_a`, `sc_project_b` | project | 32 and 7 |
| `sc_array` | project, extension | 300 elements of 20 bits (`"count"`), across two sector payloads |
| `sc_blob` | project, extension | 1,000 bytes (`"bytes"`), across sectors |
| `sc_wide` | project, extension | 32, pinned at bit 70,000 (past the descriptor's 16-bit offset) |
| `sc_salt` | project | 32: the salt of the cold markers (1.4) |
| `sc_cold` | project, cold | 500,000 bytes (`"cold": true`): 1,000 data sectors, the most a project cold blob may hold (1.4) |
| `sc_cold_g` | global slot, cold | 32,000 bytes each: 64 data sectors, the most a global cold blob may hold (1.4) |

From 1.4 it needs core-a4mk2 0.18 (`resources.core`): the cold blobs are
[store-check-ar2](../store-check-ar2) 1.5's, at the same sizes, with the
same markers.

Selecting STORE CHECK in the settings menu (the GLOBAL key) writes a marker
into every field of every item, through `core_store_set`: the 6 tracks and
the pattern of each of the 128 patterns (not the working copy at the live
project +0x10, as on the Rytm), the 4 sounds of every kit in both of the
A4's kit arrays (the kits as edited and as last saved), every pool sound,
those kits, the four global slots and the project. Each marker depends on
the item and the field, and is never 0.

From 1.4 STORE CHECK also picks a new salt (never 0), keeps it in `sc_salt`
and writes a 64-byte salted marker at the start of cold data sectors 0, 64,
128 .. 960 and 999 of the project's blob and 0, 32 and 63 of each global
slot's: 29 sectors. A new salt each time means markers an earlier STORE
CHECK left (an older save's area) no longer read back. Two more rows sit
below it:

- **COLD FILL** writes the same salted marker into every cold data sector
  (the project's 0..999 and each global slot's 0..63: all 1,256), so every
  sector a full save writes is not all zeros, and the 29 checked ones still
  read back. When it ends the square at x 125..127 flips.
- **COLD CLEAR** zeroes the cold areas of slots 121-128 and both working
  areas (`core_ext_cold_clear` 120..129), for a test's cleanup; the UI waits
  while it runs. When it ends the square flips, and a block at x 61..63,
  y 61..63 shows that an area could not be cleared.

Cold reads and writes go to the eMMC and wait for it, so each runs from the
UI task (the SETTINGS rows and `ev_tick`), never from an interrupt.

Seven columns at the top left of the screen then count the markers
`core_store_get` no longer reads back, left to right: pattern tracks,
patterns, kit sounds, pool sounds, kits, globals, project. Each grows a pixel
per bad marker, up to 16; globals have 8 markers and the project 2. To their
right, a bar two pixels longer for each `ev_project` event, a dot when the
last one was a load, and one dot for each scope it dropped (global, track,
pattern, project). A 3x3 square at the right end changes each time all
eight columns have been counted (every 32 UI ticks: one column every fourth
tick, so a frame costs no more than stock's; the screen is redrawn only when
something it shows changes) while the mod runs. From 1.4 there are nine
columns (every 36 UI ticks), and a bar at x 56..59, y 48..63 shows that
the core dropped an extension write (`core_ext_dropped`).

Right of the project events, under the screen's top edge where it covers
no stock prompt, it reads the extension as
[store-check-ar2](../store-check-ar2) does (core-a4mk2 0.14 or later; with
an older core it stays empty). Its y counts up from the bottom row,
as the columns' does:

| where (x, y) | what |
|---|---|
| 64..103, 55..56 | junk: a bar 2 pixels for each item the core's last scan saw naming no extension record (garbage, or a kit, sound or pattern pasted from another project), up to 20 (`core_ext_junk`; 26 up to 1.3) |
| 64..99, 47..49 | (1.4) the data sectors the last cold save copied (`core_ext_cold_copied`), 12 bits, most significant left, a 2x3 block a set bit; up to 1.3 the current kit's record handle |
| 64..95, 51..53 | (1.4) the last cold save's time in ms (`core_ext_cold_ms`), 16 bits, a 2x3 block a set bit; up to 1.3 the working pattern's record handle |
| 104..106, 54..63 | (1.4) the cold column: a pixel for each cold marker that no longer reads back, up to 10, growing down from the top row |
| 104..106, 47..49 | (1.4) every cold marker read as zeros (a project with no cold data: another slot's, stock's) |
| 108, 113 at 55..57 | (1.4) the last cold load, as the extension's below (`core_ext_cold_last`) |
| 113, 51..53 | (1.4) the last cold load found a bad sector (`core_ext_cold_bad`) |
| 108, 113 at 47..49 | the last load: left block, records loaded; right block, none (no extension, or another project's stamp); both, failed (`core_ext_last`) |
| 108, 51..53 | the last load found a bad sector (`core_ext_bad`) |
| 118..123, 48..63 | the extension column: a pixel for each array element, blob byte or wide field whose marker reads back wrong, up to 16, growing down from the top row |

It names the live objects and two firmware routines itself (core exports
none), at their 1.56 addresses.

Checked in an emulator (20 Oct 2026) and on a unit (21 Oct 2026, SC56): see
core-a4mk2's README. 1.4 is not yet checked in an emulator or on a unit.

Not carried over from store-check-ar2 1.5: its second sound field
(`sc_sound_b`) and its markers that depend on the field's width and a salt
of their own instead of the field's descriptor (store-check-ar2 1.3); the
A4's markers stay 1.3's, so projects 1.3 saved still read back.

```bash
# needs m68k-linux-gnu binutils and gcc (or set ELEKLOADER_CROSS to another prefix)
python -m elekloader.sdk.build mods/core-a4mk2 --stock Analog-Four_MKII_OS1.56.syx
python -m elekloader.sdk.build examples/store-check-a4mk2 --stock Analog-Four_MKII_OS1.56.syx
python -m elekloader.patch --stock Analog-Four_MKII_OS1.56.syx \
    --mod mods/core-a4mk2/out/core-0.18.elemod --mod examples/store-check-a4mk2/out/store-check-1.4.elemod \
    --out a4-store.syx --version SC56 --lockfile a4-store.lock.json
```

Keep `a4-store.lock.json`: a later build made with it reads the projects
this one saved.
