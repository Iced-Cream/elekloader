# midi-ar2

Chords over MIDI for the Analog Rytm MKII (core-ar2 0.39, OS 1.74), phase 1 of a
polyphonic MIDI sequencer. Each step can hold a chord: a root and up to 7 more
notes, each -64..+63 semitones from it, with LEGATO, GLIDE, ARP RESTART and
PITCH SET flags. The step fields move with the step wherever stock moves it
(core's per-step fields).

- A sound track with TRK SEND MIDI on sends a step's whole chord on its
  channel to OUTPUT TO in place of stock's single note, with its own note-offs
  after the trig's length. The voice still plays the root. A step with no chord
  sends stock's note unchanged.
- PITCH SET takes the root from the chord data instead of the trig's note.
- An accent trig adds the track's accent level to the MIDI velocity (clamped
  to 127). Stock leaves accent out of SEND MIDI.
- GLIDE sends CC 65 (portamento) on before the step and off at the next step
  without GLIDE; GLIDE and LEGATO overlap the notes into the next step's.
- STOP ends every note it started.
- MIDI-machine tracks (midimachine-ar2) send their notes and CCs through the
  same sender.
- USB gets whole 3-byte messages; DIN uses running status.

With no SEND MIDI track and no MIDI-machine track, its hooks return at once.

SETTINGS > MIDI CHORD TEST writes a fixed set of test chords on the current
track's trigs of the current pattern (major triad, minor 7th, PITCH SET with
octaves, an 8-note chord with GLIDE), for the emulator checks. Chord entry by
pads and MIDI, the arpeggiator, the TRIG page's chord display and live
recording come in the next phase.

| | |
|---|---|
| needs | core-ar2 0.39: `ev_seq_step`, `ev_seq_tick`, `ev_transport`, `std_seq_midi`, `core_trig_step`, `core_step_delay`, `core_midi_try_send`, `core_midi_din_try_send`, per-step storage |
| events | `ev_tick` and `ev_settings` (order 60); `ev_seq_step`, `ev_seq_tick`, `ev_transport` and `std_seq_midi` (order 50) |
| exports | `midi_mm`, `midi_route`, `midi_send_msg`, `midi_channel`, `midi_stats` |
| storage | `midi_ca` and `midi_cb`, 28 bits a step each (the chord's 56 bits); `midi_fl`, 4 bits a step; `midi_arp`, 22 bytes a track (kept for the arpeggiator) |

A track whose channel another SEND MIDI track shares is left to stock (the
note record does not say which track it came from).
