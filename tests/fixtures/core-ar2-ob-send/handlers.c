/* handlers for the harness: a overwrites frame 0's AUDIO IN words and notes
 * what it was given, b notes what a left and changes it */
#include <stdint.h>
#include "analog-rytm-mk2/obsend.h"

volatile int32_t *a_buf;
volatile int32_t a_n, b_saw;

void a(int32_t *frames, int32_t n)
{
    a_buf = frames;
    a_n = n;
    frames[CORE_OB_IN_L] = 0x1000;
    frames[CORE_OB_IN_R] = -5;
}

void b(int32_t *frames, int32_t n)
{
    (void)n;
    b_saw = frames[CORE_OB_IN_L];
    frames[CORE_OB_IN_L] += 0x20;
}

core_ob_send_fn a, b;           /* the header's prototype is theirs */
