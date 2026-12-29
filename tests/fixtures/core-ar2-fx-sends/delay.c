/* SPDX-License-Identifier: GPL-2.0-or-later */
/* fx.c's delay rule against a stand-in for stock's delay: a line of LINE
 * blocks that plays what went in once more, and a state word that still moves
 * for some blocks after the last input. Each block checks what a skip needs. */
#include <stdint.h>

#define BUS ((volatile uint32_t *)0x80007a44)
#define OUT ((volatile uint32_t *)0x80007c44)
#define STAGING ((volatile uint32_t *)0x80001000)
#define PARAM (*(volatile uint16_t *)0x8000fbaa)
#define STATE (*(volatile uint32_t *)0x8000dff0)
#define LINE 16384

volatile uint8_t core_fx_skip_want, core_reverb_clear_want, core_delay_clear_want;
volatile uint32_t core_fx_skip_hold;
extern void core_fx_delay(void);
volatile uint8_t core_fx_delay_busy;
extern void model_delay(void);
volatile uint32_t core_block;
uint32_t calls, bad, first_skip, last_sound, moves, was_param;
static uint8_t line[LINE];

void model_delay(void)
{
    uint32_t in = BUS[5], at = core_block % LINE, echo = line[at];
    calls++;
    if (in)
        moves = 40;
    if (moves)
        moves--, STATE++;
    was_param = PARAM;
    OUT[63] = echo;
    STAGING[63] = in ? 2 : echo > 1 ? 1 : 0;       /* an echo of the input, then silence */
    line[at] = (uint8_t)STAGING[63];
    if (STAGING[63] || echo)
        last_sound = core_block;
}

/* n blocks, the first `on` of them with input */
void blocks(uint32_t n, uint32_t on)
{
    uint32_t i, was;
    for (i = 0; i < n; i++) {
        core_block++;
        BUS[5] = i < on;
        was = calls;
        if (core_fx_delay_busy) {                   /* as fx.s's site does */
            core_fx_delay_busy--;
            model_delay();
        } else
            core_fx_delay();
        if (calls != was)
            continue;
        if (!first_skip)
            first_skip = core_block;
        if (BUS[5] || moves || was_param != PARAM || core_block - last_sound <= LINE)
            bad++;
    }
}

volatile uint32_t arg_n, arg_on, delay_done;
void delay_start(void)
{
    *(volatile uint32_t *)0x8000ddb0 = (uint32_t)STAGING;
    core_fx_skip_want = 1;
    blocks(arg_n, arg_on);
    for (;;)
        delay_done = 1;
}
