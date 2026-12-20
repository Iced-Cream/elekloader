# midimachine-ar2

MIDI, a machine for every track of the Analog Rytm MKII (core-ar2 0.38, OS
1.74). It sits just before DISABLE in every track's machine list (FUNC + SRC;
core-ar2 0.38 keeps DISABLE last). A track
running it makes no sound: core's trig-intake veto keeps its trigs from the
voice, so it never cuts its pair partner either.

- Its trigs go out as MIDI notes through midi-ar2 (chords, accent, glide,
  legato), on the track's channel.
- SRC A..H (C-A..C-H) are 8 CC values, sent when they change, so p-locks,
  slides and scenes reach the receiver.
- SMPL A..H (#A..#H, a SMPL machine) are the CC number each SRC knob sends,
  0..127, CC 16..23 by default, as a Digitone's destination select. They are
  the sound's own SMPL words (C smpl-knob-c's own value), so they store
  with the sound. They can be p-locked, but a locked number sends only when
  it holds for the settle below, so a lock on a short step may send nothing.
  Incoming CCs 24-31 on the track's channel move them, as for any SMPL page. A new number sends the knob's value on it once it has held for
  about 0.2 s (300 audio blocks), so a turn across numbers sends
  only on the one it stops at (120..127 are channel mode messages).
- No CCs while the track's sound runs another machine (a list preview
  passing over MIDI, a change away), whose SMPL words are not CC numbers.
- Two CCs a clock tick at most. Choosing the machine sends all 8.

It also loads from /mods through the Drive Loader.

| | |
|---|---|
| needs | core-ar2 0.38 (`core_trig_veto`, `core_track_words`, DISABLE last), smpl-machines 0.7, smpl-knob-c 0.1 (knob C's own value, not SMP's sample slot), midi-ar2 |
| events | `ev_tick` (order 50), `ev_seq_tick` (order 60) |
| contributes | the MIDI machine to `core_machines` (hidden slot 46) and its SMPL machine to `smpl_machines` (one id from its pool) |
| exports | `mm_stats` |
| storage | `mm_out`, 8 bits a sound (ports and a channel override); the CC numbers are the SMPL words (0.1's `mm_cc` is gone) |

There is no page for `mm_out` yet: it stays at its default.
