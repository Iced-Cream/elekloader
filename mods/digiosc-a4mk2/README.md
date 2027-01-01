# digiosc-a4mk2 (a4-digiosc)

A digital oscillator in place of the noise, per sound, for the Analog Four
MKII (core-a4mk2 0.18 or later with a4-voices, OS 1.56). It plays beside the
analog oscillators and goes through the noise level, the filters, the
overdrive and the amp as the noise does. Other mods add the oscillators;
on its own, with none there, it changes nothing on the unit.

On the NOISE page (OSC1 pressed twice):

| knob | stock noise (NOIS) | with an oscillator |
|---|---|---|
| A, B, C | S&H, COL, FAD | the oscillator's three main values: stock's own values, 0..127, under its names |
| D | the choice: NOIS, then each oscillator there is | the same, by the oscillator's name |
| E | LEV | LEV |
| F to J | empty | up to five extra values, each with its own range and text |

The API is [analog-four-mk2/digiosc.h](../../elekloader/sdk/include/analog-four-mk2/digiosc.h);
[examples/digiosc-check-a4mk2](../../examples/digiosc-check-a4mk2) is a small client.

| | |
|---|---|
| needs | core-a4mk2 0.18 (knob faces), a4-voices 0.1 |
| sites | none |
| declares | `dosc_oscs` (`struct dosc_osc`), `dosc_watch` (`dosc_watch_fn`) |
| exports | `dosc_values` (audio: the extras a voice plays with), `dosc_read` (the same, one voice a block), `dosc_of_sound`, `dosc_sound_value` (UI) |
| storage | the choice, 5 bits of the sound; five extras of 7 bits in the sound's extension record |
| lock codes | 6 synth codes in all, however many oscillators there are |

**The choice** is the oscillator's engine id. It takes p-locks and sound
locks, not LFOs. Turning D shows NOIS and then the oscillators in the order
of their table, three counts a place. Picking one gives the extras its
defaults; while D only passes by, the values of the ones it leaves are
kept, until the kit or project changes. With a trig held, D steps through
the ids, so an id nothing has shows `---`; such a lock plays stock's noise.
A sound whose oscillator is not in the build plays the noise too, shows
`---` and keeps its value.

**The extras** are p-locked, modulated and set over MIDI (a CC and an NRPN
each) as 0..127, spread over the knob's range: an LFO covers a 13-place
list as it covers a dial. So a held trig's turn on a short list takes
several counts a place (about 10 for 13 places). Setting the choice over
MIDI does not give the extras their defaults.

**CC and NRPN numbers are the build's.** Flashed, the lockfile lists them.
Loaded from the +Drive, the Drive Loader gives others: codes from 127 down
(the oscillator, then the five values) and CCs from the end of the device's
pool (alone on the +Drive: 101, 100, 97, 96 and 63).

**Page copy, paste, clear and RANDOMIZE** on the NOISE page act on S&H,
COL, FAD and LEV only: core does not reach a mod's knobs there. Copying the
sound or the kit takes the oscillator and its extras along.

**Reading the extras costs time**: all five take 2.8 % of an audio block a
voice on a unit (core 0.21, 31 Dec 2026), 3.7 % with an LFO on one. The
emulator says 0.81 % and 0.97 %: don't plan a load from its figure.
`dosc_values` runs only when an engine calls it, so an engine without extras
pays nothing. One that only reports uses `dosc_read`: one voice a block
reads, whatever the engines ask, so the cost in a block does not grow with
the voices. A voice with a fresh note goes first; when others started in the
same block its values come 1 to 3 blocks (2 ms at most) after the note, and
the answer says so. With no note waiting each voice reads every fourth block,
and one that is quiet (no note held, amp shut) not at all: what was turned
meanwhile comes with its next note.
A report-only voice's call is then 0.37 % of a block on average on a unit
(core 0.22, 1 Jan 2027), 4.1 % at most, in a block that reads. Four of them
playing add 4.6 points of CPU over stock noise.

**Engine ids come from the build.** A sound keeps the number, so a build
with other oscillators needs the earlier build's lockfile. The Drive Loader
keeps a +Drive mod's ids in `/mods/.store`, whatever else comes or goes. An
oscillator moved between the flashed image and the +Drive can change its id:
its sounds then need picking again. Knob D's marker stands at the id, so
it can jump about while D goes through the list.

**`dosc_watch`** tells a mod in the UI tick that a track's sound changed
its oscillator, for one that sends the change on. A p-lock is not told
there: the report-only engine is, by its calls.
