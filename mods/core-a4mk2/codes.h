/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
 * Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-a4mk2: the lock codes of mod parameters, per track kind (lock.c).
 *
 * 0x70..0x7f are above stock's columns. 0x65..0x6f (0.19) are columns stock
 * has and gives no parameter of any kind: its unpack puts their rows in its
 * own lock store, so core_rows_load (rows.c) takes them out again. dests.s
 * and rows.s compare with FIRST_CODE too: they change with it. */
#ifndef CORE_CODES_H
#define CORE_CODES_H

#define FIRST_CODE 0x65
#define LAST_CODE 0x7f
#define CODES (LAST_CODE - FIRST_CODE + 1)      /* 27 of each kind */
#define STOCK_COLUMNS 0x70                      /* stock's unpack takes columns 0..0x6f */

#endif
