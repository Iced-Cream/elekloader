# voices-check (Analog Four MKII, a4-voices 0.1)

A test for [a4-voices](../../mods/voices-a4mk2) with one engine of each
sort: a sine at OSC1's pitch, and a report-only one that logs what the
voice plays. The picker reads the NOISE page's SNH knob, so locks and
sound locks change the engine: 0..31 stock's noise, 32..95 the sine,
96..127 the report.

It watches a4-voices as it runs. The screen's last line shows the faults
found (F, 0 when all is well), the four voices' engines (`T` the sine, `R`
the report, `-` stock) and the notes started and ended. `voices_check` in
memory has the counts per fault, the first two blocks of the last notes and
a log of 256 entries; `tools/decode.py` prints a dump of it.

SNH is stock's knob too, so this is a test, not for a project you keep.

```bash
# needs m68k-linux-gnu binutils and gcc (or set ELEKLOADER_CROSS to another prefix)
for m in mods/core-a4mk2 mods/voices-a4mk2 examples/voices-check-a4mk2; do
    python -m elekloader.sdk.build $m --stock Analog-Four_MKII_OS1.56.syx --out out
done
python -m elekloader.patch --stock Analog-Four_MKII_OS1.56.syx --mod out/core-0.17.elemod \
    --mod out/a4-voices-0.1.elemod --mod out/a4-voices-check-0.1.elemod --out a4v.syx --version VC56
```
