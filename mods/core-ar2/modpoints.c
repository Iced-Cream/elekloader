/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.37: three points where a mod changes what stock plays
 * (modpoints.s; analog-rytm-mk2/seq.h):
 *   - ev_trig_vel: f(track, vel) returns the velocity a sequencer trig
 *     plays, each handler given the one before's; in the sequencer clock's
 *     interrupt.
 *   - ev_param_block: f(pre) around stock's per-block LFO pass over the
 *     tracks' parameter words, in the audio interrupt: a mod that moves
 *     stock's own parameters for one block writes them in pre 0, after the
 *     LFO and before the voices read them.
 *   - ev_analog_frame: f(frame) before stock sends the analog voices'
 *     control frame (0x800063c0), once a block at the render's end, in the
 *     audio interrupt: a mod changes what the analog voices get this block
 *     (ev_voice_start/end say which track owns a voice).
 *   - ev_pitch_block (0.43): f() once a block after ev_param_block's pre 0,
 *     only while a handler asks for it: a mod opens the gate with
 *     core_pitch_open() and each handler answers 1 while it still needs the
 *     next block; when none does, core shuts it again.
 * core_track_words(t) is track t's (0..12, 12 the FX track) 42 parameter
 * words as the trigs left them, after the p-locks and before the LFO: what
 * ev_param_block's pre 1 sees, a send level among them. */
#include <stdint.h>

typedef int32_t (*ev_trig_vel_t)(int32_t track, int32_t vel);
extern const ev_trig_vel_t ev_trig_vel[];
typedef void (*ev_param_block_t)(uint32_t pre);
extern const ev_param_block_t ev_param_block[];

typedef void (*ev_analog_frame_t)(uint32_t *frame);
extern const ev_analog_frame_t ev_analog_frame[];

void core_analog_frame_tell(uint32_t *frame)
{
    const ev_analog_frame_t *f;
    for (f = ev_analog_frame; *f; f++)
        (*f)(frame);
}

int32_t core_trig_vel_tell(int32_t track, int32_t vel)
{
    const ev_trig_vel_t *f;
    for (f = ev_trig_vel; *f; f++)
        vel = (*f)(track, vel);
    return vel;
}

void core_param_block_tell(uint32_t pre)
{
    const ev_param_block_t *f;
    for (f = ev_param_block; *f; f++)
        (*f)(pre);
}

typedef int32_t (*ev_pitch_block_t)(void);
extern const ev_pitch_block_t ev_pitch_block[];
extern volatile uint8_t core_pitch_want;

void core_pitch_open(void)
{
    core_pitch_want = 1;
}

/* the audio interrupt, which nothing that opens the gate can break into: an
 * open comes before this reads the handlers' state or after the store */
void core_pitch_block_tell(void)
{
    const ev_pitch_block_t *f;
    int32_t on = 0;
    for (f = ev_pitch_block; *f; f++)
        on |= (*f)();
    if (!on)
        core_pitch_want = 0;
}

const volatile uint16_t *core_track_words(int32_t t)
{
    if ((uint32_t)t > 12)
        return 0;
    return (const volatile uint16_t *)(0x8000e5b0u + 84u * (uint32_t)t);
}
