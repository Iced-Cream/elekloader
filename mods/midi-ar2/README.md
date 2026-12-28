# midi-ar2

Chords, pitch, glide, legato and an arp for the Analog Rytm MKII (core-ar2
0.46, OS 1.74), over MIDI and on the tracks' own voices. Each step can hold a
chord: a root and up to 7 more notes, each -64..+63 semitones from it, with
LEGATO, GLIDE, ARP RESTART and PITCH SET flags. The step fields move with the
step wherever stock moves it (core's per-step fields).

With none of it in use nothing changes, and its hooks return at once.

## On the track's voice

- PITCH SET plays the step's absolute note, brought by octaves within the
  voice's range, -24..+24 semitones (MIDI notes 12..60).
- GLIDE, a submenu of the sound setup menu (FUNC+MUTE > SOUND SETTINGS),
  kept with the sound: TIME (OFF, 1..127: up to about 2 s, growing with the
  square of the value), TYPE (PORTA smooth, GLISS by semitones), MODE (ALL
  notes, or LEGATO steps only). A step's GLIDE flag glides into it whatever
  MODE says, once TIME is set. With MODE ALL notes from the pads and MIDI in
  glide too.
  The pitch moves every audio block (0.67 ms) while it moves fast, and every
  2nd or 4th block while a step stays within 25 cents: each step makes the
  machine work out its oscillators again, which is most of a glide's CPU cost.
- A LEGATO step takes its pitch, p-locks and length without a retrigger, if
  the track's note still sounds as the step before it plays: with HLD AUTO
  the note is then held up to the step. A note that ended before gives a
  normal trig, as on the A4. Retrigs of a LEGATO step do trigger.
- A LEGATO note more than 5 semitones from the one before gets there in 8 ms
  rather than at once, with GLIDE off too: the voice plays on through the
  change, and a wide jump inside one block can be heard as a click.
- Every machine and the sample layer follow the track's pitch word, as far
  as each follows a trig's note.

## The arp

ARP in the TRACK menu (FUNC+CHRO), for each track of each pattern, after the
A4's. The set is the step's notes and NOTE 2..4; a run lasts the trig's LEN
and holds its p-locks and sound lock.

| row | values |
|---|---|
| MODE | OFF, THR (as entered), UP, DWN, CYC (up and down), SHF (shuffled, each note once a cycle), RND, PLY (the step's own notes together), CYD (down and up) |
| SPEED | 1/24 quarters a note: 6 is a 1/16, 12 a 1/8 |
| RANGE | 1..8 octaves, one more each cycle |
| LEGATO | the notes overlap; the voice plays on without a retrigger |
| NOTE LENGTH | as the TRIG page's LEN |
| NOTE 2..4 | OFF, -64..+63 from the step's note |
| ARP SETUP | LENGTH 1..16 and a transposition for each step of the arp |

A trig that comes while the run before still goes takes its place in the
cycle over, unless it has ARP RESTART. A voice plays one note at a time: with
PLY it plays the root, and MIDI gets the whole chord.

## Over MIDI

- A sound track with TRK SEND MIDI on sends a step's whole chord, or its arp,
  on its channel to OUTPUT TO in place of stock's single note, with its own
  note-offs. A step with no chord sends stock's note unchanged.
- An accent trig adds the track's accent level to the MIDI velocity (clamped
  to 127). Stock leaves accent out of SEND MIDI.
- GLIDE sends CC 65 (portamento) on before the step and off at the next step
  without GLIDE; GLIDE and LEGATO overlap the notes into the next step's.
- STOP ends every note it started.
- MIDI-machine tracks (midimachine-ar2) send their notes, arps and CCs
  through the same sender.
- USB gets whole 3-byte messages; DIN uses running status.
- A sound track's notes leave from stock's note-out task, as stock's own SEND
  MIDI notes do (0.2.5; before, from the audio interrupt, where one send took
  12 to 24 % of an audio block and could make it late). The audio interrupt
  only notes that a note is due, about 0.5 % of a block. When another task
  is sending over USB at that moment the notes wait in core's ring, up to one
  sequencer tick (0.2.6; 0.2.5 lost them).

A track whose channel another SEND MIDI track shares is left to stock (the
note record does not say which track it came from).

## Step data

No page enters chords or step flags yet. Two SETTINGS rows write them on the
current track's trigs of the current pattern, by the trig's order: MIDI CHORD
TEST (major triad, minor 7th, PITCH SET with octaves, 8 notes with GLIDE) and
MIDI STEP TEST (nothing, LEGATO, GLIDE, PITCH SET with LEGATO and GLIDE).

## CPU

In the emulator, playing: no measurable cost with no track gliding, 0.8
points with one voice gliding, 1.3 with eight.

| | |
|---|---|
| needs | core-ar2 0.46: `core_midi_try_send` that queues from a task, `ev_play`, `core_play_trig`, `core_trig_queued`, `core_track_play`, `core_seq_time`, `ev_pitch_block`, `core_trig_flags`; menu rows and per-step storage |
| events | `ev_play` (order 50); `ev_tick`, `ev_settings` and `ev_kit` (order 60); `ev_seq_step`, `ev_seq_tick`, `ev_transport`, `std_seq_midi`, `std_voice_start` and `ev_pitch_block` (order 50) |
| exports | `midi_mm`, `midi_route`, `midi_send_msg`, `midi_channel`, `midi_stats` |
| storage | `midi_ca` and `midi_cb`, 28 bits a step each (the chord's 56 bits); `midi_fl`, 4 bits a step; `midi_arp`, 22 bytes a track; `midi_glide`, 9 bits a sound |
| tests | `tests/test_midi_ar2_arp_host.py` (the arp, on the computer), `tests/test_midi_ar2_own_host.py` (the glide) |
