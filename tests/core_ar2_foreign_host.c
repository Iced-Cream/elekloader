/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/foreign.c on the computer (tests/test_core_ar2_foreign.py): a project another build's mods kept
 * data in, and its hidden machines through a save. */
#include <stdio.h>
#include <string.h>
static unsigned char project[0xb4b27c - 0xa8cf18 + 128 * 152];
#define LIVE_KITS project
#define LIVE_POOL (project + 0xb4b27c - 0xa8cf18)
#include "../mods/core-ar2/foreign.c"

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static unsigned char a[0x1f9f32], b[0x1f9f32];
#define KIT(img, k) ((img) + KITS_AT + KIT_STORED * (k))
#define SND(kit, t) ((kit) + KIT_SOUNDS + SOUND_STORED * (t))

#define LIVE(k, t) (project + LIVE_KIT_SIZE * (k) + LIVE_KIT_SOUNDS + LIVE_SOUND_SIZE * (t))
#define LIVE_SAVED(k, t) (LIVE(k, t) + LIVE_KITS_SAVED)

/* what a save of a live sound leaves, stock's own save first */
static unsigned saved(const unsigned char *live)
{
    static unsigned char to[SOUND_STORED];
    to[SOUND_MACHINE] = live[LIVE_MACHINE];
    core_lost_saved(to, live);
    return to[SOUND_MACHINE];
}

/* a start without the mods: kit 5 has 44 on BD and 41 on SD, both DISABLE as it loads */
static int lost_machines(void)
{
    static unsigned char kit[KIT_STORED];
    int t;
    for (t = 0; t < 12; t++)
        SND(kit, t)[SOUND_MACHINE] = t;
    SND(kit, 0)[SOUND_MACHINE] = 44;
    SND(kit, 1)[SOUND_MACHINE] = 41;
    SND(kit, 2)[SOUND_MACHINE] = DISABLE;
    SND(kit, 11)[SOUND_MACHINE] = 52;
    for (t = 0; t < 12; t++)
        LIVE(5, t)[LIVE_MACHINE] = LIVE_SAVED(5, t)[LIVE_MACHINE] = t < 3 || t == 11 ? DISABLE : t;
    core_lost_kit_loaded(LIVE(5, 0) - LIVE_KIT_SOUNDS, kit);
    core_lost_kit_loaded(LIVE_SAVED(5, 0) - LIVE_KIT_SOUNDS, kit);
    CHECK(saved(LIVE(5, 0)) == 44 && saved(LIVE(5, 1)) == 41 && saved(LIVE(5, 11)) == 52);
    CHECK(saved(LIVE_SAVED(5, 0)) == 44 && saved(LIVE_SAVED(5, 11)) == 52);
    CHECK(saved(LIVE(5, 2)) == DISABLE && saved(LIVE(5, 3)) == 3);  /* the project's own DISABLE, a stock machine */
    CHECK(saved(LIVE(4, 0)) == 0 && saved(LIVE(6, 0)) == 0);

    core_lost_save_kit(5, 9, 0);                        /* SAVE KIT into kit 9, which stock then selects */
    memcpy(LIVE_SAVED(9, 0), LIVE(5, 0), 12 * LIVE_SOUND_SIZE);
    memcpy(LIVE(9, 0), LIVE(5, 0), 12 * LIVE_SOUND_SIZE);
    core_lost_save_kit(5, 9, 1);
    CHECK(saved(LIVE_SAVED(9, 0)) == 44 && saved(LIVE(9, 1)) == 41);
    LIVE(8, 0)[LIVE_MACHINE] = LIVE(8, 1)[LIVE_MACHINE] = DISABLE;
    LIVE(8, 0)[0] = LIVE(8, 1)[0] = 1;                  /* and into one whose edited copy stays its own */
    core_lost_save_kit(5, 8, 0);
    memcpy(LIVE_SAVED(8, 0), LIVE(5, 0), 12 * LIVE_SOUND_SIZE);
    core_lost_save_kit(5, 8, 1);
    CHECK(saved(LIVE_SAVED(8, 0)) == 44 && saved(LIVE(8, 0)) == DISABLE);
    core_lost_save_kit(-1, 5, 0);                       /* no kit to save: nothing */
    core_lost_save_kit(-1, 5, 1);

    core_lost_forget(LIVE(5, 0));                       /* the user picks DISABLE, */
    LIVE(5, 1)[LIVE_MACHINE] = 7;                       /* and another machine comes by a paste */
    CHECK(saved(LIVE(5, 0)) == DISABLE && saved(LIVE(5, 1)) == 7);
    LIVE(5, 1)[LIVE_MACHINE] = DISABLE;
    CHECK(saved(LIVE(5, 1)) == DISABLE);
    core_lost_reload(5);                                /* RELOAD KIT: the saved kit's again */
    CHECK(saved(LIVE(5, 0)) == 44 && saved(LIVE(5, 1)) == 41);

    LIVE(5, 0)[LIVE_MACHINE] = 44;                      /* a load with the mod there */
    core_lost_kit_loaded(LIVE(5, 0) - LIVE_KIT_SOUNDS, kit);
    CHECK(saved(LIVE(5, 0)) == 44);
    LIVE(5, 0)[LIVE_MACHINE] = DISABLE;
    CHECK(saved(LIVE(5, 0)) == DISABLE);

    LIVE_POOL[LIVE_SOUND_SIZE * 127 + LIVE_MACHINE] = DISABLE;
    core_lost_loaded(LIVE_POOL + LIVE_SOUND_SIZE * 127, 36);
    CHECK(saved(LIVE_POOL + LIVE_SOUND_SIZE * 127) == 36);
    CHECK(!note_of(LIVE_POOL + LIVE_SOUND_SIZE * 128) && !note_of(LIVE(5, 0) + 1) && !note_of(LIVE(5, 12)));
    core_lost_reset();
    CHECK(saved(LIVE_POOL + LIVE_SOUND_SIZE * 127) == DISABLE && saved(LIVE_SAVED(5, 0)) == DISABLE);
    return 0;
}

int main(void)
{
    CHECK(!core_foreign_image(a));                      /* stock's */
    SND(KIT(a, 5), 3)[SOUND_MACHINE] = DISABLE;
    CHECK(!core_foreign_image(a));
    SND(KIT(a, 5), 3)[SOUND_MACHINE] = 44;              /* a hidden machine */
    CHECK(core_foreign_image(a));
    SND(KIT(a, 5), 0)[SOUND_ID + 3] = 1;                /* a kit core storage saved */
    CHECK(!core_foreign_image(a));
    KIT(a, 127)[KIT_SPARE + 7] = 9;                     /* a send FX's P5 alone */
    CHECK(core_foreign_image(a));
    KIT(a, 127)[KIT_SPARE + 7] = 0;
    (a + WORKING_KIT)[KIT_SPARE] = 9;
    CHECK(core_foreign_image(a));

    SND(KIT(b, 5), 3)[SOUND_MACHINE] = DISABLE;         /* a save of the live kit: the machine stays */
    SND(KIT(b, 5), 4)[SOUND_MACHINE] = 12;              /* one the user picked over it doesn't go back */
    SND(KIT(a, 5), 4)[SOUND_MACHINE] = 51;
    SND(KIT(a, 5), 6)[SOUND_MACHINE] = 3;
    SND(KIT(b, 5), 6)[SOUND_MACHINE] = DISABLE;         /* a DISABLE over a stock machine is the user's */
    core_foreign_kits(b, a, 0);
    CHECK(SND(KIT(b, 5), 3)[SOUND_MACHINE] == 44 && SND(KIT(b, 5), 4)[SOUND_MACHINE] == 12);
    CHECK(SND(KIT(b, 5), 6)[SOUND_MACHINE] == DISABLE);
    core_foreign_kits(b, a, 1);                         /* a load: the stored copy is the loaded project's */
    CHECK(SND(KIT(b, 5), 4)[SOUND_MACHINE] == 51 && SND(KIT(b, 5), 6)[SOUND_MACHINE] == 3);
    if (lost_machines())
        return 1;
    printf("ok\n");
    return 0;
}
