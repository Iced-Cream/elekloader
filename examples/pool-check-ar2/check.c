/* SPDX-License-Identifier: GPL-2.0-or-later */
/* pool-check: the smallest +Drive user of an id pool. One silent SMPL
 * machine (no engine) whose id comes from smpl-machines' pool on the
 * +Drive, from the pool's top down, and one stored field, so the MODS
 * page's build list shows its star. */
#include <stdint.h>
#include "analog-rytm-mk2/smpl.h"
#include "analog-rytm-mk2/store.h"

SMPL_MACHINES;

#define KNOBS {{"TUN", 0, 0, 0, 0, 0, 0}, {"FIN", 0, 0, 0, 0, 0, 0}, {"SMP", 0, 0, 0, 0, 0, 0}, \
               {"BR", 0, 0, 0, 0, 0, 0}, {"STA", 0, 0, 0, 0, 0, 0}, {"END", 0, 0, 0, 0, 0, 0}, \
               {"LOP", 0, 0, 0, 0, 0, 0}, {"LEV", 0, 0, 0, 0, 0, 0}}

const struct smpl_machine pc_machine =
    {SMPL_MACHINE(0), "POOL CHK", "POOL", 0xff, SMPL_FREE, SMPL_WAVEFORM, 0, 0, KNOBS, 0};

STORE_FIELD(pc_value);      /* the stored field (sound scope, 8 bits); never read or written */
