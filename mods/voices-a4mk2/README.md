# voices-a4mk2 (a4-voices)

Digital voices for the Analog Four MKII (core-a4mk2 0.8 or later, OS 1.56).
A mod adds an engine: code that renders 32 samples a block for a synth
voice. The samples take the place of the voice's noise, so they go through
stock's noise level and then the voice's own filters, overdrive and amp, as
the noise does. Several mods can add engines; a voice runs one at a time.
An engine can also be report-only: it renders nothing and is told what the
voice plays, for a mod whose sound is made elsewhere.

On its own it changes nothing the unit does. The API is
[analog-four-mk2/voices.h](../../elekloader/sdk/include/analog-four-mk2/voices.h);
[examples/voices-check-a4mk2](../../examples/voices-check-a4mk2) has one
engine of each sort.

| | |
|---|---|
| needs | core-a4mk2 0.8 or later (`ev_voice_params`, `ev_noise_fade`, `ev_noise_mix`, `std_voice_start`, `std_voice_end`) |
| sites | none |
| declares | `a4v_engines` (`struct a4v_engine`), `a4v_pickers` (`a4v_picker_fn`), the id pool `a4v_engine_ids`, ids 1..31 |
| exports | `a4v_meter` (blocks, ticks and the longest call per engine), `a4v_owner` (each voice's engine id) |
| storage | none: which engine a sound runs is the picker's mod's to keep |
| RAM | 2.5 KB code and data, 0.2 KB `.bss` |

**One block.** All in the audio interrupt, in this order:

1. `std_voice_end` and `std_voice_start`: the note list of each track.
2. `ev_voice_params`: the voices' words are final (locks, slides, LFOs and
   envelopes in). The pickers are asked for each synth voice, and the answer
   holds for the block.
3. `ev_noise_fade`: an owned voice's noise fade is held open, so FAD does
   nothing to an engine and is free for a mod to use. A report-only
   engine's voice has it shut: stock's gain runs to 0 within that block, so
   no stock noise, and the voice's filters and amp go on without it.
4. `ev_noise_mix`: the engines render. The samples go into all three of the
   noise's sources; stock crossfades those by COL with weights that sum to
   1, so COL does nothing to an engine either.

A voice nobody owns is not touched.

**Which notes.** `p->note` is the voice's own. `p->notes` is what the track
holds, the whole chord too on a track that is not polyphonic, where stock
plays only its first note. A note leaves the list when its voice ends it.
A trigless trig starts nothing: the voice's note goes on, with
`A4V_TRIGLESS` set in that block.
`p->fresh` has a bit for each voice whose report-only engine gets a start, a
trigless trig or a taken voice in this block, so engines can share out work.
`p->quiet` is 1 while no note is held and the amp is shut, so a report-only
engine, which is called then too, can leave work out.
Take the pitch from `p->step1` (OSC1's: tune, slide, bend, vibrato and the
modulations are in); the note itself does not glide.

**Silent voices.** An engine that renders is not called while no note is
held and the voice's amp is shut: the test is the level the amp got in the
block, before `core_dry_mute`, so a voice muted to its sends alone still
plays. `A4V_ALWAYS` turns the skip off; a report-only engine is always
called.

**Not in here.** Muting the oscillators for a voice that replaces them is
the picker's to do (it may write its voice's words). The noise level (LEV)
applies to an engine as to the noise. Keys held on a track that is not
polyphonic: the list has the one that plays. The FX and CV tracks have no
engines.
