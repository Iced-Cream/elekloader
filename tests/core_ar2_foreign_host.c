/* SPDX-License-Identifier: GPL-2.0-or-later */
/* mods/core-ar2/foreign.c on the computer (tests/test_core_ar2_foreign.py): a project another build's mods kept
 * data in, and its hidden machines through a save. */
#include <stdio.h>
#include <string.h>
#include "../mods/core-ar2/foreign.c"

#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static unsigned char a[0x1f9f32], b[0x1f9f32];
#define KIT(img, k) ((img) + KITS_AT + KIT_STORED * (k))
#define SND(kit, t) ((kit) + KIT_SOUNDS + SOUND_STORED * (t))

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
    printf("ok\n");
    return 0;
}
