/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core-ar2 (unreleased): sample services (docs/ADAPTING.md, "Sample
 * services (core-ar2, Analog Rytm MKII)"; mods/core-ar2/samples.c,
 * samples.s). The core version that carries them is set when they go
 * upstream.
 *
 *   - the span: a track's sample start and end frame, in place of what
 *     stock works out from STA and END at a resolution of length/30720;
 *   - ev_sample_slot: a project sample slot was given another file, or
 *     cleared;
 *   - core_sample_slot_audio: where a project slot's audio is in sample
 *     RAM, its length in frames and its rate;
 *   - core_sample_write: audio in RAM written as a file under /recorded
 *     on the +Drive and loaded into the first free project slot;
 *     core_sample_write_as the same under a name of the mod's;
 *   - core_sample_slot_name: the name of a project slot's file;
 *   - core_sample_voice_pos: where a track's sample voice is playing;
 *   - core_sample_rate_set: a track's sample speed, in place of stock's
 *     pitch from TUN, FIN and the note;
 *   - core_sound_rows: rows mods add to the sound setup menu;
 *   - core_sample_marks: a mod's frames for the STA and END lines on the
 *     SMPL page's waveform (page 2).
 */
#ifndef ELEKLOADER_AR2_SAMPLES_H
#define ELEKLOADER_AR2_SAMPLES_H

#include <stdint.h>

/* ---- the span -------------------------------------------------------------
 * Stock's sample layer works out a playing voice's start and end frame each
 * 64-frame block from its track's STA and END. While a span is set for a
 * track, those two frames are the span's instead, exact to the frame:
 * playback starts at start (on the trig), and runs towards end; end below
 * start plays backwards, as END below STA does. Stock still clamps them to
 * the sample's length and keeps them at least 141 frames apart, and LOP
 * still loops inside them. A change takes effect at the voice's next block.
 *
 * track 0..11 (BD..CB). Any task, or the audio interrupt (ev_voice_start
 * suits a span per trig). One writer per track: a set from the audio
 * interrupt must not cut into a set from a task for the same track. The
 * span stays until it is cleared; a mod clears its tracks' spans when its
 * sounds stop needing them (another machine, another sample). */
int32_t core_sample_span_set(int32_t track, int32_t start, int32_t end);   /* 0, -1 refused */
void core_sample_span_clear(int32_t track);
/* the span set for track: 1 and *start, *end; 0 none */
int32_t core_sample_span_get(int32_t track, int32_t *start, int32_t *end);

/* Live changes while the track's voice plays (with LOP on, as a loop):
 *   - core_sample_span_set moves the span at once. Where the position is
 *     already past the new end (forward) or above the new top (backwards),
 *     core puts it on the loop point, so the voice loops at once.
 *   - core_sample_span_next arms a span for the voice's next loop point:
 *     where stock wraps, the voice goes on from the new span's start (its
 *     end, backwards) plus the overshoot. When the new start lies at least
 *     141 frames before the old end (forward), the splice is exact to the
 *     frame; else the rest of the splitting block (at most 64 frames times
 *     the step) is the old start's audio. With no span set yet it is a set.
 *     A set or a clear drops what is armed. Keep the direction: a span
 *     armed the other way round takes over but the voice keeps its
 *     direction until its next trig.
 *   - core_sample_span_pending: 1 while a span is armed.
 * The audio interrupt (a machine's engine, ev_voice_start), as one writer
 * per track. Static reading of stock's loop, not yet proven on a unit. */
int32_t core_sample_span_next(int32_t track, int32_t start, int32_t end);   /* 0, -1 refused */
int32_t core_sample_span_pending(int32_t track);

/* ---- ev_sample_slot -------------------------------------------------------
 * ev_sample_slot(slot, how): project sample slot 1..127 holds another file
 * (CORE_SAMPLE_ASSIGNED) or none (CORE_SAMPLE_CLEARED). It comes from stock's
 * slot assign and slot clear, which every path goes through: the SAMPLES
 * menu, a sound or kit load, the recorder's assign, Transfer, UNLOAD and the
 * purge, and core_sample_write. Loading the same file into the slot again is
 * no change. A project load brings its own slots with it and sends none
 * (ev_project tells it). Delivered in the UI task, at ev_tick; several
 * changes of one slot in a tick are one event with how as it is now. */
#define CORE_SAMPLE_ASSIGNED 1
#define CORE_SAMPLE_CLEARED  2
typedef void (*ev_sample_slot_t)(int32_t slot, int32_t how);

/* the 16-byte file reference project slot 1..127 holds (stock's, all
 * zeros for none) into out: 1, 0 none, -1 no project or a bad slot */
int32_t core_sample_slot_ref(int32_t slot, uint8_t out[16]);

/* the file name of project slot 1..127's file, the last part of its path in
 * full (not cut to 16 as the slot lists show it), into out with a NUL, cut
 * to max - 1: its length; -1 an empty slot, a bad slot or no project. A
 * file renamed or moved on the +Drive since the load gives its name now; a
 * file deleted since gives the name it was loaded with (16 at most). UI
 * task. */
int32_t core_sample_slot_name(int32_t slot, char *out, int32_t max);

/* ---- core_sample_voice_pos -------------------------------------------------
 * Where track 0..11's sample voice is playing: 1 and *frame (may be 0) the
 * frame index into the slot it plays, absolute (the frames
 * core_sample_span_set takes), counting down in reverse; 0 the voice isn't
 * playing or isn't the track's own now; -1 a bad track. Stock's SMPL page
 * reads its playhead the same way. Any task. */
int32_t core_sample_voice_pos(int32_t track, uint32_t *frame);

/* ---- core_sample_slot_audio -----------------------------------------------
 * The audio project slot 1..127 plays: its 16-bit mono frames in sample RAM,
 * how many, and their rate (Hz), as the sample layer has them now. 1 and
 * *out filled; 0 the slot is empty (stock points it at a short silent
 * dummy); -1 a bad slot. Any context, the audio interrupt too: the three
 * words are read with interrupts masked. A compaction or another load
 * moves or replaces the audio, so read it again each time (each trig, each
 * job chunk) rather than keeping data across ticks. */
struct core_sample_audio {
    const int16_t *data;
    uint32_t frames;
    uint32_t rate;
};
int32_t core_sample_slot_audio(int32_t slot, struct core_sample_audio *out);

/* ---- core_sample_write ----------------------------------------------------
 * Writes frames 16-bit mono frames at data (sample RAM, a slot's own audio
 * included) with their rate as a new file /recorded/<prefix>NNNN, the first
 * NNNN (0000..9999) not taken, as the recorder's SAVE writes its files; then
 * checks that it fits in sample memory and loads it into the first free
 * project slot, as the recorder's assign does. prefix: 1..6 of A-Z 0-9 - _.
 * It runs as a job on stock's background worker, after any job queued
 * before it, so the UI keeps drawing; show your own wait box. data must stay
 * as it is until done runs.
 *
 * UI task. 0 queued, then done(ctx, result) in the UI task at ev_tick;
 * -1 refused at once: another write is running, or an argument is wrong.
 * result: the slot 1..127, or one of these (the file is deleted again):
 *   CORE_SAMPLE_NO_NAME   every NNNN taken, or /recorded can't be made
 *   CORE_SAMPLE_NO_FILE   the file isn't there after the write
 *   CORE_SAMPLE_COMPACT   it fits only after the memory is compacted
 *                         (stock's SAMPLES menu asks to compact then)
 *   CORE_SAMPLE_FULL      it doesn't fit in sample memory
 *   CORE_SAMPLE_NO_SLOT   no project slot is free
 *   CORE_SAMPLE_LOAD      a slot took it but the load failed; the slot is
 *                         cleared again */
#define CORE_SAMPLE_NO_NAME  (-2)
#define CORE_SAMPLE_NO_FILE  (-3)
#define CORE_SAMPLE_COMPACT  (-4)
#define CORE_SAMPLE_FULL     (-5)
#define CORE_SAMPLE_NO_SLOT  (-6)
#define CORE_SAMPLE_LOAD     (-7)
typedef void (*core_sample_done_t)(void *ctx, int32_t result);
int32_t core_sample_write(const char *prefix, const int16_t *data, uint32_t frames,
                          uint32_t rate, core_sample_done_t done, void *ctx);

/* As core_sample_write, but the file is /recorded/<name> exactly, as
 * SAMPLING's SAVE names it from its FILE NAME screen (core_text_prompt). A
 * file of that name is replaced without a question, as SAVE replaces it;
 * the slots that hold the old file keep its audio until the project is
 * loaded again, and then find it missing. The new audio is written beside
 * it first and put in its place only once it fits, so a CORE_SAMPLE_NO_SLOT,
 * _COMPACT or _FULL result leaves the old file as it was. name: 1..60
 * printable ASCII characters, no '/', not "." or "..". -1 refused, also
 * while another write (either kind) runs; results as core_sample_write's,
 * CORE_SAMPLE_NO_NAME aside. */
#define CORE_SAMPLE_NAME_MAX 60
int32_t core_sample_write_as(const char *name, const int16_t *data, uint32_t frames,
                             uint32_t rate, core_sample_done_t done, void *ctx);

/* ---- core_sample_rate_set (unreleased) --------------------------------------
 * The sample layer's speed for track 0..11, from the next audio block on
 * and every block after, until it is set back to CORE_RATE_STOCK:
 *   CORE_RATE_STOCK  stock's (TUN, FIN, the note, their modulation); value
 *                    unused
 *   CORE_RATE_RATIO  value is the speed as a ratio of the slot's own rate,
 *                    Q16 (65536 plays at the sample's speed)
 *   CORE_RATE_PITCH  value is a pitch in 16.16 semitones as stock's sum of
 *                    the note, TUN and FIN: 0x180000 the sample's speed,
 *                    0..0x300000 (+-24 semitones, clamped there), through
 *                    stock's pitch table; no note or modulation is added
 * Both set the step; the slot's rate stays in it, as in stock's. The step
 * is capped at stock's own top (4x for a 48 kHz slot): the block's fetch
 * holds no more. 0, -1 a bad track, mode or ratio. Any context. */
#define CORE_RATE_STOCK 0
#define CORE_RATE_RATIO 1
#define CORE_RATE_PITCH 2
int32_t core_sample_rate_set(int32_t track, int32_t mode, int32_t value);

/* ---- core_sample_feed_set (unreleased) --------------------------------------
 * A track's sample voice plays audio the mod makes, in place of stock's
 * resample of the slot, and stock does the rest as for its own: the 2:1
 * filter, BR, LEV (its ramp, the fade at a non-looping end, the drop to 0
 * before a retrig), then the analog voice (amp envelope, filter, overdrive,
 * pan). Stock still trigs, stops, loops and moves the voice's position
 * through the span at its step (core_sample_span_set, core_sample_rate_set),
 * so a feeder reading around that position follows all of it.
 *
 * The feeder runs in the audio interrupt, in the sample layer, once a block
 * for the track's voice while it plays (not in the block a stop or the end
 * silences it). It writes rs[0..63]: this block's values at twice the
 * output rate (96 kHz for a 48 kHz slot's unity), Q1.31, mono: a 16-bit
 * frame f is f << 16, and stock's own values are already there (unless
 * CORE_FEED_NO_RESAMPLE). No MAC
 * (plain C is fine); keep it short: every voice's feeder shares the block.
 * fn 0 clears. 0, -1 a bad track. Any context; one feeder a track. */
struct core_sample_feed {
    const int16_t *data;    /* the slot's audio, 16-bit mono (uncached DDR) */
    uint32_t frames;        /* its length */
    int32_t pos;            /* the voice's position at the block's start, a frame of data */
    int32_t advance;        /* frames the position moves this block (< 0 reversed) */
    uint32_t pitch;         /* stock's step for TUN, FIN, the note and their modulation, a
                             * sub-step's frames in 4.28 (0x08000000 unity at 48 kHz),
                             * before a core_sample_rate_set rate takes its place */
    uint8_t reverse;        /* the span plays backwards */
    uint8_t first;          /* the note's first block (stock set it up from a trig) */
    uint8_t slot;           /* the voice slot 0..7 */
    /* (with CORE_FEED_NO_RESAMPLE) the slot's fetch this block, in SRAM:
     * 144 frames from frame buf_frame (a multiple of 8) when it was
     * redirected (core_sample_fetch_set), buf_frame -1 otherwise */
    const int16_t *buf;
    int32_t buf_frame;
};
typedef void (*core_sample_feeder)(int32_t track, int32_t *rs, const struct core_sample_feed *f);
/* flags: CORE_FEED_NO_RESAMPLE  stock's resample of the slot is left out
 * (its position still moves as it would), so rs holds nothing of stock's
 * and the feeder must write all 64 */
#define CORE_FEED_NO_RESAMPLE 1
int32_t core_sample_feed_set(int32_t track, core_sample_feeder fn, uint32_t flags);

/* (unreleased) The block's DMA fetch for the track's slot, which stock's
 * resample would read, brought from frame (rounded down to a multiple of 8,
 * 144 frames) instead of from the voice's position, while the track has a
 * feeder with CORE_FEED_NO_RESAMPLE and its voice plays; -1 stock's. Set it
 * before the block's sample layer (a SMPL machine's engine) for the frames
 * the feeder will want; they come back in core_sample_feed's buf. Keep
 * frame + 144 within the slot's frames. Stock's position, loops and end
 * are unchanged. Audio interrupt. */
void core_sample_fetch_set(int32_t track, int32_t frame);

/* ---- core_sound_rows ------------------------------------------------------
 * A core_sound_rows entry is a function core calls as the sound setup menu
 * is built (at boot), after its MACHINE row, in the entries' order: it
 * returns a row to add, a 0x54-byte item made with stock's item
 * constructor (0x40072fbc, as smpl-machines' SMPL MACH row is), or 0 for
 * none. A mod with two rows gives two entries. */
typedef void *(*core_sound_row_t)(void *view);

/* ---- core_sample_marks ----------------------------------------------------
 * Page 2 of the SMPL page draws the waveform of the sound's slot with
 * stock's three lines over it, each XORed: STA and END dotted, the
 * playhead solid (the voice's position, while it plays). A
 * core_sample_marks entry is a function core calls as page 2 is drawn: it
 * answers 1 and sets *start and *end to frames of the slot and *frames to
 * its length, and stock's STA and END lines are drawn there for that draw
 * (end == start: no END line; start < 0: neither), or 0 to pass. The first
 * entry that answers 1 wins. Stock's playhead is not changed: it follows
 * the voice, and so a core_sample_span_set span. Page 2 is redrawn when
 * stock's own columns change (STA, END, the playhead) or the slot does, so
 * marks that follow those knobs redraw with them. */
typedef int32_t (*core_sample_marks_t)(void *view, int32_t *start, int32_t *end, int32_t *frames);

/* ---- core_sample_overdraw -------------------------------------------------
 * A core_sample_overdraw entry is a function core calls right after page 2
 * of the SMPL page is drawn, inside the view's own draw, with its bitmap
 * (the one ev_draw gets, so core_fill and the screen calls work on it):
 * what it draws sits under any popup or overlay drawn after the view (the
 * TEMPO popup, menus), as stock's page content does. ev_draw would draw
 * over them. */
typedef void (*core_sample_overdraw_t)(void *view, void *gfx);

#endif
