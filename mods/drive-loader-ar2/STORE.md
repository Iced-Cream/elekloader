# drive-loader-ar2: the store

From 0.17 the loader's files live in a store of its own in raw eMMC sectors, not on the +Drive's
sample file system (ekFS): `store.c`, layout in `fs.h`, drive-loader-a4mk2's store on the Rytm's
block driver (decided 2026-12-09, to free the +Drive for samples). Stock's code never addresses
these sectors (KB emmc-map):

| bytes (sectors) | what |
|---|---|
| `00600000..00608000` | kept clear: a refused sound upload overruns into it |
| `00608000` (`0x3040`) + 320 sectors | directory copy A: a header sector, then the entries (144 bytes each, up to 1,024) |
| `00630000` (`0x3180`) + 320 sectors | directory copy B |
| `00659000` (`0x32c8`) .. `0a23e000` (`0x511f0`) | files, each one run of sectors from a 4 KB boundary (about 156 MiB) |
| `0a23e000..0f400000` | core-ar2's cold blob areas |

- **Two copies.** A change writes the whole directory into the copy that isn't the newest, its
  entries first and its header (generation, CRC of the entries, its own CRC) last. A power cut
  mid-write leaves that copy invalid and the other stands; a torn newer copy falls back to the
  older one. A read that fails (not a copy that doesn't check) leaves the store unread, so no
  write goes over a directory that is there.
- **Write, then name.** A file is written into sectors no entry holds and becomes the file only when
  the directory names it, replacing an older one of that name. A failed or cut write loses only
  itself. The route's and the boot's `.tmp` and rename steps stay, and still work.
- **No header on the files.** ekFS needed 16 zero bytes in front of each file, because stock's
  SAMPLES browser lists every ekFS folder and LOAD TO PROJECT of a raw `.elemod` hangs 1.74.
  SAMPLES never sees the store, so the files are the data alone.
- **Not on the +Drive.** FORMAT +DRIVE and Transfer leave the store alone; TELOS's FORMAT
  empties `/mods` ([TELOS.md](TELOS.md)). A card with no store (new, or never used by the loader) reads as an
  empty one; the first change writes it.
- **Sector I/O** is the block driver core-ar2's extension uses (`0x40092436` read, `0x40092606`
  write), one sector a call through the store's own aligned buffer; the driver takes the card's
  mutex and waits on its interrupt, so the store runs from tasks only.

The calls keep the ekFS calls' names and meaning (`dl_fs_open`, `read`, `seek`, `write`, `close`,
`delete`, `rename`, `mkdir`, `rmdir`, `file_size`, `dl_list_dir`), so the route, the linker, the
page and TELOS kept their logic. `dl_list_dir`'s count no longer includes `.` and `..`.

## Moving off ekFS

The first boot of 0.17 (`migrate.c`, from `dl_boot`, after the [NO] key check and before the crash
guard) finds a 0.16 or older loader's ekFS `/mods` and moves it (decided 2026-12-09):

1. **Copy.** Every file that starts with the loader's 16 zero bytes is copied into the store at
   the same path, without them, and read back: same size, same CRC-32. Folders are made as found.
   All copies and the marker `/mods/.moved` go in as one batch: the directory names them in a
   single write at the end.
2. **Or nothing.** A copy, check or store write that fails drops the batch: the store is as it was,
   ekFS `/mods` is untouched, and the next boot tries again. `.status` names the file
   (`moved from ekFS: failed at ...`).
3. **Delete.** Then ekFS `/mods` is deleted, files first, each folder once empty. A file that isn't
   the loader's (no 16 zero bytes) is neither copied nor deleted, so it and its folders stay. While
   anything is left, each boot tries the deletes again (`.moved` says the copies are in, so nothing
   is copied over the store's newer files). Once ekFS `/mods` is gone, `.moved` goes too.

`.status`'s `files:` and `moved from ekFS:` lines give the store's generation and free room and the
move's result.
