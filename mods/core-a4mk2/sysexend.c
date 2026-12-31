/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-a4mk2: a cancelled SYSEX SEND ends its SysEx. Every address is OS
 * 1.56's; mods/core-ar2/sysexend.c is the Rytm's.
 *
 * Stock sends a long SysEx 0x90 bytes a call (0x40068bd8) and looks at the
 * caller's cancel flag before each call. Cancelled between two calls it just
 * stops, without an F7, so the USB sender's framing state (0x4133db48) stays
 * 0xF0 until stock ends another SysEx on USB or USB is configured again.
 * Until then stock's sender drops its own notes, CCs and clock, and
 * core_midi_try_send holds back every mod's messages, then refuses them.
 *
 * The site is the call at 0x40067b9a, in the flush of the writer that every
 * dump goes through: core_sysex_long does what 0x40068bd8 does and gives a
 * message cut after its first bytes its F7, on the ports it was going to.
 * Only the SYSEX SEND menu passes a flag (0x41855834); a dump sent as a reply
 * passes none.
 */

#define APP (*(volatile unsigned *)0x418717c8)
#define GENERAL_SEND ((void (*)(int, const unsigned char *, int))0x400687aa)
#define CALL_MAX 0x90

/* (data, len, cancel flag or 0, dest), as 0x40068bd8: 1 sent, 0 cancelled or
 * no project model yet. The writer calls it with a part of the message
 * at a time, often a single call's worth, and stops at the first 0: so a
 * cancel seen after a part's last byte ends the message too, unless that was
 * its own F7. */
int core_sysex_long(const unsigned char *data, int len, const volatile char *cancel, int dest)
{
    const unsigned char end = 0xf7;
    int n, open = len > 0 && data[0] != 0xf0;       /* a later part: begun before */
    if (!APP)
        return 0;
    while (len > 0 && !(cancel && *cancel)) {
        n = len > CALL_MAX ? CALL_MAX : len;
        GENERAL_SEND(n, data, dest);
        data += n;
        len -= n;
        open = data[-1] != 0xf7;
    }
    if (!(cancel && *cancel))
        return 1;
    if (open)
        GENERAL_SEND(1, &end, dest);
    return 0;
}
