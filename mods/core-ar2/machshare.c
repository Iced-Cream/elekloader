/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-ar2 0.NN: machines that share one set of knob records (machines.h,
 * CORE_MACHINE_SHARE). The TEST slots 44..52 have 53 records for the 72
 * knobs of nine machines, so they can't all have eight of their own.
 *
 * What stock does with a record's owner (+0x00), OS 1.74: the sound setter
 * and the drain that writes the kit's word (0x4003364a) take a record for
 * a track when its owner is the track's machine, or 53 and up, a parameter
 * of every machine (0x40006f18). Which record a sound index 9..16 is comes
 * from a table by machine (0x40007028: 0x413db5fc, eight ids a machine),
 * and a CC or NRPN in goes through two more (0x413dd3b4, 0x413dcd14), all
 * three filled from the owners once at boot.
 *
 * So the set gets one owner of 52 or less, the first sharer, until those
 * tables are built (0x40006cd8, by ev_boot_drive). Then the other sharers'
 * rows become copies of its row, and the set's owner becomes 54, the sample
 * page's: a knob, a CC, a p-lock or core_param_set then reaches any track on
 * any sharer, whichever track is selected. What a record can hold only once
 * (range, default, names, the lists it is in) is the selected track's
 * machine's (core_share_show, on ev_tick and before stock's machine setter),
 * and machines.c answers for another sound's by a face. lock.c offers the
 * set only to sounds on a sharer.
 *
 * Plain C with no addresses, so the host test builds it
 * (tests/test_core_ar2_machshare.py). */
#include <stdint.h>
#include "analog-rytm-mk2/machines.h"

#define RECORD_SIZE 0x34
#define RECORD_COUNT 469
#define SLOT_FIRST 34
#define SLOT_LAST 52
#define PAGE_SIZE 0x24                  /* an SRC page entry: name, ids on A..H */
#define EVERY_MACHINE 54
#define L(p, o) (*(volatile int32_t *)((p) + (o)))

int core_knob_order(int32_t *ids, const uint8_t *records, int32_t s);   /* knoborder.c */
int core_knob_midi(const int32_t *ids, uint8_t *records, int32_t s, const int32_t ref[8][2]);
uint32_t core_knob_borrow(uint8_t *pages, uint8_t *records, int32_t s, uint32_t want, uint32_t taken,
                          uint32_t *lent);

int32_t core_share_take(uint8_t *pages, uint8_t *records, uint32_t share, uint32_t taken, uint32_t *lent,
                        const int32_t ref[8][2], int32_t ids[8]);
void core_share_row(int32_t *table, int32_t from, int32_t to);
void core_share_page(uint8_t *pages, int32_t from, int32_t to);
void core_share_open(uint8_t *records, const int32_t ids[8]);
void core_share_list(int32_t **out, const int32_t ids[8]);
void core_share_show(uint8_t *records, const int32_t ids[8], const struct core_machine *m, const int32_t lists[8]);

/* The set: the first sharer's own records, and what it lacks from the
 * other sharers and the TEST slots no entry fills. share, taken: bit n,
 * slot 34 + n shares, has an entry. Its page is put in the public order and
 * its records take the CCs and NRPNs of their knobs. ids[k] is the record at
 * sound index 9 + k, 0 for none. Returns the first sharer, -1 for none. */
int32_t core_share_take(uint8_t *pages, uint8_t *records, uint32_t share, uint32_t taken, uint32_t *lent,
                        const int32_t ref[8][2], int32_t ids[8])
{
    int32_t s, k, id;
    for (k = 0; k < 8; k++)
        ids[k] = 0;
    for (s = SLOT_FIRST; s <= SLOT_LAST && !(share >> (s - SLOT_FIRST) & 1); s++)
        ;
    if (s > SLOT_LAST)
        return -1;
    core_knob_borrow(pages, records, s, 0xff, (taken & ~share) | 1u << (s - SLOT_FIRST), lent);
    core_knob_order((int32_t *)(pages + PAGE_SIZE * s + 4), records, s);
    for (id = 1; id < RECORD_COUNT; id++) {
        uint8_t *r = records + RECORD_SIZE * id;
        k = L(r, 0x04) - 9;
        if (L(r, 0x00) != s || k < 0 || k > 7 || ids[k])
            continue;
        ids[k] = id;
        L(r, 0x18) = ref[k][0];         /* a TEST record has none */
        L(r, 0x1c) = ref[k][1];
    }
    core_knob_midi((const int32_t *)(pages + PAGE_SIZE * s + 4), records, s, ref);
    return s;
}

/* a machine's row of a table with eight longs a machine */
void core_share_row(int32_t *table, int32_t from, int32_t to)
{
    int k;
    for (k = 0; k < 8; k++)
        table[8 * to + k] = table[8 * from + k];
}

/* the ids on A..H; the page's name stays */
void core_share_page(uint8_t *pages, int32_t from, int32_t to)
{
    int k;
    for (k = 0; k < 8; k++)
        L(pages + PAGE_SIZE * to, 4 + 4 * k) = L(pages + PAGE_SIZE * from, 4 + 4 * k);
}

void core_share_open(uint8_t *records, const int32_t ids[8])
{
    int k;
    for (k = 0; k < 8; k++)
        if (ids[k])
            L(records + RECORD_SIZE * ids[k], 0x00) = EVERY_MACHINE;
}

/* ids, 0 for none, over those in out: begin, end */
void core_share_list(int32_t **out, const int32_t ids[8])
{
    int32_t *id = out[0];
    int k;
    for (k = 0; k < 8 && id < out[1]; k++)
        if (ids[k])
            *id++ = ids[k];
    out[1] = id;
}

/* The records as m's. lists[k]: the +0x24 word of the lists a machine's
 * knob is in, which it gets with CORE_MACHINE_DESTS. m 0: the selected
 * track is on none of the sharers, so the set is in none of its lists. */
void core_share_show(uint8_t *records, const int32_t ids[8], const struct core_machine *m, const int32_t lists[8])
{
    int k;
    for (k = 0; k < 8; k++) {
        const struct core_machine_knob *n = m ? &m->knobs[k] : 0;
        uint8_t *r = records + RECORD_SIZE * ids[k];
        if (!ids[k])
            continue;
        L(r, 0x24) = n && n->name && (m->flags & CORE_MACHINE_DESTS) ? lists[k] : 0;
        if (!n || !n->name)
            continue;
        L(r, 0x08) = n->min << 8;
        L(r, 0x0c) = n->max << 8;
        L(r, 0x10) = n->def << 8;
        L(r, 0x14) = n->centred;
#ifndef CORE_HOST                       /* pointers are 32 bits on the Rytm only */
        L(r, 0x28) = (int32_t)n->name;
        if (m->name)
            L(r, 0x2c) = (int32_t)m->name;
        L(r, 0x30) = (int32_t)n->label;
#endif
    }
}
