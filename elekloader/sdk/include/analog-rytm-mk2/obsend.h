/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.38: ev_ob_send, the Overbridge stream to the computer just before
 * stock writes it (docs/ADAPTING.md, `ev_ob_send`; mods/core-ar2/
 * modpoints.s).
 *
 *   "subscribe": [{"event": "ev_ob_send", "fn": "my_ob", "order": 50}],
 *   "resources": {"core": "0.38"}
 *
 * Stock streams its receive buffer as it is: n frames (32 a block) of
 * CORE_OB_WORDS signed 32-bit words, the main mix, the eight voices and the
 * audio input. A handler writes into that buffer once an audio block. This
 * block's delay and reverb have run, and the sampler and the meters have read
 * the buffer, so only the stream changes: sampling and the analog input path
 * keep the input. Lowest order first; every handler sees what the earlier ones
 * left.
 *
 * Audio interrupt: short, nothing that blocks, little stack. A handler may use
 * the MAC unit: it starts with MACSR 0xa0 (fractional, saturating) and the
 * accumulators clear, and core puts the whole unit back as it was. A +Drive
 * mod's handler joins at its link.
 *
 * A handler that has nothing to do for a while, such as one behind a setting
 * that is off, says so with core_ob_send_rest(1), and core_ob_send_rest(0)
 * before it has work again: strictly in turn, from any context. While every
 * handler rests, none is called and the MAC unit isn't put aside. A resting
 * handler can still be called, so it goes on checking for itself. */
#ifndef ELEKLOADER_AR2_OBSEND_H
#define ELEKLOADER_AR2_OBSEND_H

#include <stdint.h>

#define CORE_OB_WORDS 12        /* a frame's words */
#define CORE_OB_MAIN_L 0
#define CORE_OB_MAIN_R 1
#define CORE_OB_VOICE 2         /* + the voice, 0..7 */
#define CORE_OB_IN_L 10         /* AUDIO IN */
#define CORE_OB_IN_R 11
typedef void core_ob_send_fn(int32_t *frames, int32_t n);
void core_ob_send_rest(int on);

#endif
