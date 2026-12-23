# drive-loader: TELOS over SysEx

The Analog Rytm MKII Drive Loader's TELOS transfer (`telos.c`), from 0.21 the only way in from a computer (no `/mods` route); the store, boot link and page are in
[README.md](README.md) and [PAGE.md](PAGE.md).

`telos.c` answers TELOS's SysEx transfer (telos's `upload.c`, `tools/telos.py`) on `ev_sysex_in`,
so the computer manages the Rytm's `/mods` as it does the other boxes' mods. Requests are
`F0 7D 54 4C <cmd> <seq> <body> F7`, replies `<cmd | 0x40> <seq> <status> <body>`, bodies in
Elektron's 7-bit groups; the commands' bodies are at the top of `telos.c`.

The unit shows the computer a flat list: the hidden library's entries ([LIBRARY.md](LIBRARY.md)),
by file name, so each name lists once; a name over 31 bytes isn't listed, and at most 256 entries
list (`TL_MAX`: ENTRY's index is one byte); the rest stay on the unit unlisted, and an upload
of a new name then gets `S_DIR_FULL`. An upload goes to the
entry of its name, committed as the route's were (over `<name>.new` while the entry is in use). A
new entry gets a pointer in `/mods/transfers/` (made when missing; `<name>-2` to `-99` when that
name is another entry's there); a re-upload keeps its pointers and adds none (decided 2026-11-30).

| command | here |
|---|---|
| INFO | protocol 2 from 0.21 (READ), 1 before; `sectors`, `free` and `largest` are the store's ([STORE.md](STORE.md)): its data sectors, the free ones, and its largest free run (the largest upload the unit takes), in 512-byte sectors |
| ENTRY | flags bit 0: in `/mods/active`; the last boot's state and code; the CRC is `/mods/active`'s for a file in it, else 0 |
| BEGIN, DATA, END, ABORT | BEGIN reserves a run of the store for the upload (`DS_RES_TELOS`), `S_NO_ROOM` (6) when no free run is that long; DATA writes each 512-byte chunk straight to its sector, so neither the stage nor RAM limits a file's size; END checks the CRC and makes the run the file, or `<name>.new` while the file is in use. The run is the upload's until END or ABORT, or 10 s without DATA. An END that replaces a file while the page reads one gets `S_BUSY`, the upload kept, as the commit frees the old file's run. END with `on`, or for a file in `/mods/active`, also runs SET on; when the page is busy then, END answers `S_BUSY` with the file saved, and the next END runs the SET alone (another request in between drops it, and END then answers `S_NO_UPLOAD`) |
| SET | the MODS page's check (`dl_check`) on `/mods/active` with the file added or left out; `/mods/active` is written only when every mod in it loads, else `S_NO_FIT` (12) with the first refusal: u8 code, u8 0, u16 arg, 32 bytes detail (docs/FORMAT.md, "+Drive refusal codes") |
| DELETE | `S_IN_USE` (13) while the entry is in `/mods/active` or in use; else every pointer to it, the entry and its `.new` go; its saved data stays parked |
| FORMAT | `S_RUNNING` (14) while any +Drive mod runs; else everything under `/mods` goes, the library too |
| RESTART | the reply, then APPLY & RESTART's restart (the working project kept) |
| READ (0.21, protocol 2) | `u32 offset, name[32]` -> `u32 total, u32 offset`, then up to 384 bytes from the offset (so a reply, packed, stays under the core's 512-byte SysEx send): `.build` (the build descriptor), `.status` (the loader's status text), `.store`, `.units`, `active`, or a listed entry's name (its library file). `S_NOT_FOUND` (10) for any other name or one that isn't there, `S_NO_ROOM` (6) when `.status` has no memory |

DATA, END and ABORT run in the MIDI task under `dl_lock`; the rest runs a step a tick in the UI
task (`dl_telos_tick`, from `dl_tick`), which answers when done, so a listing takes a tick an
entry. READ starts in the UI task, which looks the name up; the MIDI task then answers further READs
of that name at once, so a file doesn't take a tick for each 384 bytes. Another name, `.status`
(built for each read), or any change under `/mods` since goes to the UI task again. One request at a time: another meanwhile gets `S_BUSY`. While SET's check runs the
page's checks wait (`dl_telos_busy`); while the page saves, SET, DELETE, FORMAT and RESTART get
`S_BUSY`; a SET that writes `/mods/active` bumps `dl_active_gen` and the page reads it again.
