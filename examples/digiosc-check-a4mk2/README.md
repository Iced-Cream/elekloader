# digiosc-check (Analog Four MKII, a4-digiosc 0.1)

A test for [a4-digiosc](../../mods/digiosc-a4mk2): a silent, report-only
oscillator, RPT on knob D of the NOISE page, with one value of each sort on
knobs F to J (0..127, a signed range, a four-place list, a switch and a range
that does not start at 0) and no use for FAD, so knob C is empty.

The screen's last line shows the faults (F, 0 when all is well), the four
voices' engine ids (V), the notes the report oscillator started (S) and the
changes of oscillator told (W). `digiosc_check` in memory keeps a log of the
calls with their values, the values of the last 512 blocks of held notes, the
changes told, and the first two blocks of each note another oscillator plays,
with the words it was played from. The struct in `check.c` is the format.

Not for making music with.

```bash
# needs m68k-linux-gnu binutils and gcc (or set ELEKLOADER_CROSS to another prefix)
for m in mods/core-a4mk2 mods/voices-a4mk2 mods/digiosc-a4mk2 examples/digiosc-check-a4mk2; do
    python -m elekloader.sdk.build $m --stock Analog-Four_MKII_OS1.56.syx --out out
done
python -m elekloader.patch --stock Analog-Four_MKII_OS1.56.syx --mod out/core-0.20.elemod \
    --mod out/a4-voices-0.1.elemod --mod out/a4-digiosc-0.1.elemod \
    --mod out/a4-digiosc-check-0.1.elemod --out dosc.syx --version DC56
```
