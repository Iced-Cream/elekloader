/* SPDX-License-Identifier: GPL-2.0-or-later */
/* core-ar2's shared knob records (mods/core-ar2/machshare.c), run on the
 * computer: tests/test_core_ar2_machshare.py builds this with machshare.c
 * and knoborder.c and checks that it prints "ok". The records are a buffer
 * laid out as stock's; the ids are made up, the indices each TEST slot has
 * are the ones machines.h lists. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "analog-rytm-mk2/machines.h"

#define RECORD_SIZE 0x34
#define RECORD_COUNT 469

uint32_t core_knob_borrow(uint8_t *pages, uint8_t *records, int32_t s, uint32_t want, uint32_t taken,
                          uint32_t *lent);
int32_t core_share_take(uint8_t *pages, uint8_t *records, uint32_t share, uint32_t taken, uint32_t *lent,
                        const int32_t ref[8][2], int32_t ids[8]);
void core_share_row(int32_t *table, int32_t from, int32_t to);
void core_share_page(uint8_t *pages, int32_t from, int32_t to);
void core_share_open(uint8_t *records, const int32_t ids[8]);
void core_share_list(int32_t **out, const int32_t ids[8]);
void core_share_show(uint8_t *records, const int32_t ids[8], const struct core_machine *m, const int32_t lists[8]);

static int32_t records[RECORD_SIZE / 4 * RECORD_COUNT];
static int32_t pages[53 * 9];
static int fails;
#define CHECK(c, why) do { if (!(c)) { fails++; printf("FAIL %s (line %d)\n", why, __LINE__); } } while (0)
#define PAGE(m) (pages + 9 * (m) + 1)
#define SLOT(m) (1u << ((m) - 34))
#define W(id, o) records[RECORD_SIZE / 4 * (id) + (o) / 4]
#define EMPTY 468

static void tests(void)
{
    static const uint8_t has[9] = { 0xff, 0xcf, 0xff, 0x1f, 0x0f, 0x0f, 0x9f, 0xff, 0x8e };    /* 44..52, bit k: 9 + k */
    int32_t id = 400;
    memset(records, 0, sizeof records);
    for (int m = 44; m <= 52; m++) {
        int p = 0;
        pages[9 * m] = 1000 + m;                /* the page's name */
        for (int k = 0; k < 8; k++) {
            PAGE(m)[k] = EMPTY;
            if (has[m - 44] >> k & 1) {
                PAGE(m)[p++] = id;
                W(id, 0) = m;
                W(id, 4) = 9 + k;
                W(id, 0x18) = W(id, 0x1c) = -1;
                W(id++, 0x24) = 0;
            }
        }
    }
}

static uint32_t owned(int32_t m)
{
    uint32_t got = 0;
    for (int id = 400; id < EMPTY; id++)
        if (W(id, 0) == m && W(id, 4))
            got |= 1u << (W(id, 4) - 9);
    return got;
}

#define KN(n, d) {n, n, 0, 127, d, 0}
static const struct core_machine a = {47, 0, -1, 0xff, CORE_MACHINE_SHARE | CORE_MACHINE_DESTS, "A", "A",
    {KN("P8", 100), {"SRC", "SRC", 0, 127, 10, 1}, KN("P2", 2), KN("P3", 3), KN("P4", 4), KN("P5", 5), KN("P6", 6),
     KN("P7", 7)}, 0, 0};
static const struct core_machine b = {48, 0, -1, 0xff, CORE_MACHINE_SHARE, "B", "B",
    {KN("L", 90), KN("I", 80), {0, 0, 0, 0, 0, 0}, KN("G", 0), KN("H", 28), {"M", "M", 0, 1, 0, 0}, KN("T", 0),
     KN("D", 77)}, 0, 0};

int main(void)
{
    const uint32_t share = SLOT(47) | SLOT(48) | SLOT(49) | SLOT(52);
    /* every TEST slot has an entry, as in Sidecar's client */
    const uint32_t all = 0x7fc00;
    int32_t ref[8][2], ids[8], lists[8], table[53 * 8];
    uint32_t lent = 0;
    for (int k = 0; k < 8; k++) {
        ref[k][0] = (16 + k) << 16 | 0xffff;
        ref[k][1] = 1 << 7 | k;
        lists[k] = 70 + k;
    }

    tests();
    CHECK(core_share_take((uint8_t *)pages, (uint8_t *)records, 0, all, &lent, (const int32_t (*)[2])ref, ids) == -1,
          "no sharer, no set");
    CHECK(!ids[0] && owned(47) == 0x1f && lent == 0, "and nothing moves");

    CHECK(core_share_take((uint8_t *)pages, (uint8_t *)records, share, all, &lent, (const int32_t (*)[2])ref, ids) == 47,
          "the first sharer has the set");
    CHECK(owned(47) == 0xff, "all eight indices");
    CHECK(owned(44) == 0xff && owned(45) == 0xcf && owned(46) == 0xff && owned(50) == 0x9f && owned(51) == 0xff,
          "none from an entry that doesn't share");
    for (int k = 0; k < 8; k++) {
        int p = k ? k - 1 : 7;                  /* LEV's index 9 on H */
        CHECK(ids[k] && W(ids[k], 0) == 47 && W(ids[k], 4) == 9 + k, "ids by sound index");
        CHECK(PAGE(47)[p] == ids[k], "the page in the public order");
        CHECK(W(ids[k], 0x18) == ref[p][0] && W(ids[k], 0x1c) == ref[p][1], "CC 16..23 and NRPN 1:0..7 on A..H");
    }

    /* the slots that don't share but lack records still get theirs from what is left, never from the set */
    {
        const uint32_t taken = (all & ~share) | SLOT(47);
        CHECK(core_knob_borrow((uint8_t *)pages, (uint8_t *)records, 45, 0xff, taken, &lent) == 0x30 && owned(45) == 0xff,
              "slot 45's 13 and 14");
        CHECK(core_knob_borrow((uint8_t *)pages, (uint8_t *)records, 50, 0xff, taken, &lent) == 0x60 && owned(50) == 0xff,
              "slot 50's 14 and 15");
        CHECK(owned(47) == 0xff, "the set is whole");
    }

    core_share_page((uint8_t *)pages, 47, 52);
    CHECK(!memcmp(PAGE(52), PAGE(47), 32) && pages[9 * 52] == 1052, "a sharer's page: the set's ids, its own name");
    for (int i = 0; i < 53 * 8; i++)
        table[i] = i;
    core_share_row(table, 47, 49);
    CHECK(!memcmp(table + 8 * 49, table + 8 * 47, 32) && table[8 * 48 + 7] == 8 * 48 + 7 && table[8 * 50] == 8 * 50,
          "one row of a table by machine");
    core_share_open((uint8_t *)records, ids);
    for (int k = 0; k < 8; k++)
        CHECK(W(ids[k], 0) == 54, "the set is every machine's");

    {
        int32_t got[8] = { 0 }, some[8], *out[3] = { got, got + 8, got + 8 };
        core_share_list(out, ids);
        CHECK(!memcmp(got, ids, 32) && out[0] == got && out[1] == got + 8 && out[2] == got + 8, "the set, listed");
        memcpy(some, ids, 32);
        some[2] = 0;
        core_share_list(out, some);
        CHECK(out[1] == got + 7 && got[2] == ids[3] && got[6] == ids[7], "a knob with no record is left out");
    }

    core_share_show((uint8_t *)records, ids, &a, lists);
    CHECK(W(ids[0], 0x10) == 100 << 8 && W(ids[1], 0x10) == 10 << 8 && W(ids[1], 0x14) == 1, "A's defaults and fine");
    CHECK(W(ids[7], 0x24) == 77, "A's knobs are in the lists");
    core_share_show((uint8_t *)records, ids, &b, lists);
    CHECK(W(ids[0], 0x10) == 90 << 8 && W(ids[1], 0x14) == 0 && W(ids[5], 0x0c) == 1 << 8, "B's ranges and defaults");
    CHECK(!W(ids[0], 0x24) && !W(ids[7], 0x24), "B has no CORE_MACHINE_DESTS");
    core_share_show((uint8_t *)records, ids, &a, lists);
    core_share_show((uint8_t *)records, ids, 0, lists);
    CHECK(!W(ids[3], 0x24) && W(ids[3], 0x10) == 3 << 8, "no sharer: out of the lists, the rest stays");
    CHECK(W(ids[3], 0) == 54 && W(ids[3], 4) == 12 && W(ids[3], 0x18) == ref[2][0], "owner, index and CC never move");

    printf(fails ? "%d failed\n" : "ok\n", fails);
    return fails != 0;
}
