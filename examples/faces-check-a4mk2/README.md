# faces-check (Analog Four MKII)

A test for [core-a4mk2](../../mods/core-a4mk2) 0.18's knob faces, parameter
guards and SOUND SETUP value rows (docs/ADAPTING.md, "Knob faces (core-a4mk2
0.18, Analog Four MKII)").

A CHECK MACH row in SOUND SETUP (FUNC + OSC1) sets OFF, ONE or TWO for the
track's sound. ONE changes the knobs of both OSC pages, TWO those of OSC 1;
the table at the top of `faces.c` has their names and ranges. The oscillators
stay stock's and play the same words, so a faced knob (WAV as DEC, say) still
changes the sound, and can send stock a value above its own maximum.

What it records, in its exported `fc_seen`, is in the same comment.

```bash
# needs m68k-linux-gnu binutils and gcc (or set ELEKLOADER_CROSS to another prefix)
python -m elekloader.sdk.build mods/core-a4mk2 --stock Analog-Four_MKII_OS1.56.syx
python -m elekloader.sdk.build examples/faces-check-a4mk2 --stock Analog-Four_MKII_OS1.56.syx
python -m elekloader.patch --stock Analog-Four_MKII_OS1.56.syx \
    --mod mods/core-a4mk2/out/core-0.18.elemod --mod examples/faces-check-a4mk2/out/faces-check-0.1.elemod \
    --out a4-faces.syx --version FC56
```

Checked in rytm-emu's A4 build, not on a unit. Flashed: labels, looks, ranges
and texts on the OSC pages, p-locks, CCs and NRPNs to tracks not selected, a
refused set, RANDOMIZE, page paste, its undo and clear, a turn with a track
key held (it sets all four tracks), the Dest lists and MODULATION SETUP. From
the +Drive: the row, both OSC pages, a p-lock, NRPNs to tracks not selected, a
refused set and the Dest list. CREATE NEW gives stock's defaults.

The same `.elemod` loads from the +Drive (drive-loader-a4mk2 0.16).
