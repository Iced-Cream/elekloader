/* smpl_apply and the gate's kept entries, on the host:
 *   cc -w -Ielekloader/sdk/include tests/smpl_apply_host.c \
 *      -Wl,--unresolved-symbols=ignore-all -o /tmp/t && /tmp/t
 * A stock machine's sound put on its track again leaves the gate asleep; a
 * choice, an SRC machine or a sound that changed wakes it, at once and with
 * no UI tick between. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
char __pool_smpl_machines[1];
#define GROUP(id) 0
#include "../mods/smpl-machines/smpl.c"

const struct smpl_knob_c smpl_knob_c;
char smpl_row_label_s[1], smpl_list_label_s[1];
static const struct smpl_machine m0 = {0, "M", "M", 0xff, SMPL_FREE};
const struct smpl_machine *const smpl_machines[] = {&m0, 0};
const struct smpl_group *const smpl_groups[] = {0};

/* a sound's choice, in its last byte here */
unsigned core_store_get(unsigned field, void *item, int index)
{
    return ((unsigned char *)item)[SOUND_SIZE - 1];
}

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

/* the gate's part: looks at track t, and lets it go when it is stock's */
static int look(unsigned t)
{
    int e = entry_now_block(t);
    if (!e)
        gate_tracks &= ~(1u << t);
    parked = 0xff;
    return e;
}

int main(void)
{
    static unsigned char kit[2][SOUND_SIZE];
    volatile int8_t *playing = (volatile int8_t *)0x8000ea00;
    if (mmap((void *)0x8000e000, 0x1000, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) != (void *)0x8000e000) {
        printf("no memory at 0x8000e000\n");
        return 2;
    }
    n_machines = count_machines();
    kit[0][SOUND_MACHINE] = kit[1][SOUND_MACHINE] = 5;
    playing[3] = 5;
#define APPLY(s) (parked = 0xff, smpl_apply(s, 3), parked == 0 && (gate_tracks >> 3 & 1))
    CHECK(APPLY(kit[0]) && look(3) == 0);           /* the first time */
    CHECK(!APPLY(kit[0]) && parked == 0xff);        /* again: nothing to do */
    CHECK(APPLY(kit[1]) && look(3) == 0);           /* another sound */
    CHECK(APPLY(kit[0]) && look(3) == 0);
    kit[0][SOUND_SIZE - 1] = CHOICE_FIRST;          /* the choice changed in place (a kit load), no tick */
    CHECK(APPLY(kit[0]) && look(3) == 1);
    CHECK(APPLY(kit[0]) && look(3) == 1);           /* a SMPL machine's: looked at every time */
    kit[0][SOUND_SIZE - 1] = CHOICE_DEFAULT;
    CHECK(APPLY(kit[0]) && look(3) == 0);
    kit[0][SOUND_MACHINE] = playing[3] = 6;         /* its SRC machine changed */
    CHECK(APPLY(kit[0]) && look(3) == 0);
    CHECK(!APPLY(kit[0]));
    enow_bump();                                    /* a choice made in the UI */
    CHECK(APPLY(kit[0]) && look(3) == 0);
    puts(fails ? "failed" : "ok");
    return fails != 0;
}
