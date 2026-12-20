# midimachine-ar2

MIDI, a machine for every track of the Analog Rytm MKII (core-ar2 0.38, OS
1.74). It is listed last in every track's machine list (FUNC + SRC). A track
running it makes no sound: core's trig-intake veto keeps its trigs from the
voice, so it never cuts its pair partner either.

- Its trigs go out as MIDI notes through midi-ar2 (chords, accent, glide,
  legato), on the track's channel.
- Its 16 knobs, 8 on SRC (C-A..C-H) and 8 on SMPL through a SMPL machine
  (CC9..CC16), send CCs when their value changes, so p-locks, slides and
  scenes reach the receiver. By default SRC A..H send CC 16..23 and SMPL A..H
  CC 24..31, two CCs a clock tick at most. Choosing the machine sends all 16.

It also loads from /mods through the Drive Loader.

| | |
|---|---|
| needs | core-ar2 0.38 (`core_trig_veto`, `core_track_words`), smpl-machines 0.7, midi-ar2 |
| events | `ev_tick` (order 50), `ev_seq_tick` (order 60) |
| contributes | the MIDI machine to `core_machines` (hidden slot 46) and its SMPL machine to `smpl_machines` (one id from its pool) |
| exports | `mm_stats` |
| storage | `mm_cc`, 7 bits x 16 a sound (each knob's CC number, kept as an offset from the default); `mm_out`, 8 bits a sound (ports and a channel override) |

There is no page for `mm_cc` and `mm_out` yet: they stay at their defaults.
