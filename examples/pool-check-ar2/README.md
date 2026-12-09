# pool-check (Analog Rytm MKII)

A test for +Drive id pools (docs/DRIVE.md, "Id pools on the +Drive"): one
silent SMPL machine, POOL CHK, that asks smpl-machines' pool
`smpl_machines` for one id, and one stored sound field, so the MODS page's
build list shows its star. Loaded from `/mods` on a build with
drive-loader-ar2 0.17, it gets the pool's highest id that no flashed
module holds; `/mods/.store` (format 5) keeps that id across boots and
FORGET DATA.
