/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors. */
/* Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE). */
/* core-a4mk2 0.2, 0.3: parameter pages and parameter overrides (docs/ADAPTING.md,
 * "Parameter pages (core-a4mk2 0.2, Analog Four MKII)"): core-ar2 0.4's
 * (analog-rytm-mk2/pages.h) at the A4's routines. Core owns the entries of
 * stock's four page routines (page_info, page_get_value, param_apply_delta,
 * param_value_text) and asks the mods through two tables, contributed in
 * mod.json:
 *
 *     "contribute": [
 *       {"to": "core_pages", "order": 50, "data": "00000000",
 *        "relocs": [[0, "abs32", "sym:my_page", 0]]},
 *       {"to": "core_params", "order": 50, "data": "00000000",
 *        "relocs": [[0, "abs32", "sym:my_params", 0]]}]
 *
 * and in C:
 *
 *     const struct core_page my_page = {50, "MY PAGE", {449, 450}};
 *     const struct core_param my_params = {449, 450, my_get, my_delta, my_text};
 *
 * Entries are asked in table order (by "order"); the first that answers wins.
 * A page id must be one stock does not have (stock's are 0..47) and no other
 * mod uses. A function left 0 passes.
 *
 * From core-a4mk2 0.3 (core-ar2 0.6's) a page whose knobs change with the
 * sound (a knob that means nothing for the selected type left empty)
 * contributes to core_page_fns instead: page_info asks info(page) on each
 * call, before core_pages, and answers the entry it returns; 0 passes.
 *
 *     {"to": "core_page_fns", "order": 50, "data": "00000000",
 *      "relocs": [[0, "abs32", "sym:my_page_fn", 0]]}
 *
 *     static const struct core_page *my_info(int32_t page)
 *     { return selected_type() ? &my_page : &my_page_short; }
 *     const struct core_page_fn my_page_fn = {50, my_info};
 *
 * The knobs' draw, a knob's touch and a turn each look the knob's id up
 * through page_info afresh, so the knobs follow at the next redraw. The
 * page's view reads the name once, when core makes it at boot: keep the
 * same name in every entry info returns.
 *
 * What differs from the Rytm: a page has ten knobs (A..J), not eight, and
 * each A4 page is a view of its own. A page key steps through a list of
 * views for each track type, and core_view_pages adds one: core makes a
 * view for the page and appends it to that key's list, after stock's views:
 *
 *     {"to": "core_view_pages", "order": 30, "data": "00000000",
 *      "relocs": [[0, "abs32", "sym:my_view_page", 0]]}
 *
 *     const struct core_view_page my_view_page =
 *         {CORE_TRACK_SYNTH, CORE_KEY_AMP, 50, 0};
 *
 * The page key steps over the view while shown, if set, answers 0. At most
 * 16 views in a build. A project saved on a view a later build does not have
 * opens on MIXER (stock alone: PERFORMANCE).
 */
#ifndef ELEKLOADER_A4_PAGES_H
#define ELEKLOADER_A4_PAGES_H

#include <stdint.h>

/* page_info answers &page->name: the rest is stock's entry layout (0x2c bytes) */
struct core_page {
    int32_t page;
    const char *name;
    int32_t ids[10];        /* knobs A..J, 0 for none */
};

/* core-a4mk2 0.3: the entry page_info answers for page, asked on each call */
struct core_page_fn {
    int32_t page;
    const struct core_page *(*info)(int32_t page);   /* 0: pass */
};

/* param_value_text's own arguments */
struct core_text {
    void *obj;
    int32_t id;
    int32_t value;          /* 8.8 */
    char *buf;
};

#define CORE_TEXT_PASS 0    /* not this entry's: the next entry, then stock */
#define CORE_TEXT_DONE 1    /* buf is written */
#define CORE_TEXT_STOCK 2   /* stock formats t->id and t->value (changed or not) */

struct core_param {
    int32_t first, last;    /* the ids this entry answers for */
    /* 1 and *value (8.8) when it answers, 0 to pass */
    int (*get)(int32_t id, int32_t *value);
    /* delta in 8.8, func 1 while FUNC is held; 1 when it took the turn (core
     * redraws the view and stock makes no lock), 0 to pass */
    int (*delta)(void *view, int32_t id, int32_t delta, int32_t func);
    int (*text)(struct core_text *t);
};

/* the track types a key's list belongs to */
#define CORE_TRACK_ALL 0        /* the keys every track has: MIX, PERF, ARP, NOTE */
#define CORE_TRACK_SYNTH 1      /* tracks 1-4 */
#define CORE_TRACK_FX 2
#define CORE_TRACK_CV 3

/* the page keys' codes */
#define CORE_KEY_PERF 0x30
#define CORE_KEY_ARP 0x31
#define CORE_KEY_NOTE 0x32
#define CORE_KEY_OSC1 0x33
#define CORE_KEY_OSC2 0x34
#define CORE_KEY_FILTERS 0x35
#define CORE_KEY_AMP 0x36
#define CORE_KEY_ENV 0x37
#define CORE_KEY_LFO 0x38
#define CORE_KEY_MIX 0xb3

struct core_view_page {
    int32_t type;           /* CORE_TRACK_* */
    int32_t key;            /* CORE_KEY_*: one the track type's lists have (the FX track has no OSC2) */
    int32_t page;           /* a page id: a mod's own (core_pages), or a stock one */
    int32_t (*shown)(void *view);   /* 0: always; else non-0 while the key may step to it */
};

/* Knob ids by count (decided 2026-11-16): a mod that declares "knobs": n in
 * its mod.json gets n ids in a row from 0x200 up (0x4000 up from the +Drive),
 * past every other mod's; the linker defines __knobs, the mod's own, as the
 * first. CORE_KNOB(k) is knob k's id, 0..n-1, a constant in a const table
 * (an abs32 relocation):
 *
 *     CORE_KNOBS;
 *     const struct core_page my_page = {MY_PAGE, "MY PAGE", {CORE_KNOB(0), CORE_KNOB(1)}};
 *     const struct core_param my_params = {CORE_KNOB(0), CORE_KNOB(1), ...};
 *
 * The ids can differ from one build to the next with other mods, so keep a
 * knob's values by id - CORE_KNOB(0), never by the id. A mod may still pick
 * its own ids, 0x200..0x3fff. */
#define CORE_KNOBS extern char __knobs[]
#define CORE_KNOB(k) ((int32_t)__knobs + (k))

/* core-a4mk2 0.6: knob looks (core-ar2 0.13's). A mod's own id (above 0x126)
 * has no stock records, so stock draws its knob as record 0's dial on
 * record 0's range. An entry in core_knob_looks gives the ids the look of
 * any stock knob, or a UI record of the mod's own:
 *
 *     {"to": "core_knob_looks", "order": 50, "data": "00000000",
 *      "relocs": [[0, "abs32", "sym:my_looks", 0]]}
 *
 *     const struct core_knob_look my_looks = {449, 449, 23, 0, 0, 0};
 *
 * look is a stock id (1..0x126): the knob is drawn as that id's knob, its
 * graphic, the parts its flags draw, its turn's steps, its pop-ups, and its
 * range, which min and max replace when min < max (8.8, as the parameter
 * record's); then the graphic also spans min..max (core moves the value onto
 * look's range for it). ui, when not 0, answers an 84-byte UI record of the
 * mod's own for the id (stock's layout, as the Rytm's: flags +0, steps
 * +4..+0x10, delegates from +0x14), or 0 for look's; a mod builds one by
 * copying a stock record, core_knob_stock_ui(id), and changing fields, once
 * stock has built its records (any draw: not in ev_boot). A pointer it
 * returns is read from %a0 (asm: return it in %a0 and %d0). The label, the
 * name, the value and its text stay the mod's, and nothing else of look's
 * parameter (its sound slot, its lists, MIDI) comes along. An id an entry
 * doesn't cover draws as record 0; an entry's ids at or below 0x126 are
 * stock's own and keep their look. (mods/core-a4mk2/README.md, "Knob looks
 * (0.6)") */
struct core_knob_look {
    int32_t first, last;    /* the ids this entry answers for (above 0x126) */
    int32_t look;           /* the stock id whose knob these look like, 1..0x126 (0: record 0) */
    const void *(*ui)(int32_t id);  /* an 84-byte UI record of the mod's own, or 0 for look's */
    int32_t min, max;       /* min < max: the range (8.8) in place of look's, the graphic's too */
};

/* the stock UI record of id (0..0x126; record 0 for any other id), to copy */
const void *core_knob_stock_ui(int32_t id);

/* core-a4mk2 0.18: stock knob faces (core-ar2 0.15's). A mod whose own voice
 * takes over stock parameters (machines on the OSC pages, say) keeps the
 * records, so the sound's words, its p-locks, slides, LFOs, MIDI and storage
 * stay stock's, and changes how the knob shows for the sound that runs it.
 * An entry in core_knob_faces answers for stock ids (1..0x126) or a mod's own
 * (0x200 up):
 *
 *     {"to": "core_knob_faces", "order": 50, "data": "00000000",
 *      "relocs": [[0, "abs32", "sym:my_faces", 0]]}
 *
 *     static const struct core_knob_face *my_face(int32_t id, void *sound);
 *     const struct core_knob_faces my_faces = {42, 49, my_face};
 *
 * face(id, sound) is asked whenever stock reads the knob's label or name, its
 * UI record or its range. sound is the live sound item (core_handle_fields'
 * kind) being shown or set: the edited set's, which can be another track's
 * (a CC on its channel, a knob turned with a track key held), else
 * the current track's. Unlike the Rytm's it is 0 only for an FX or CV
 * parameter, or when no synth sound is at hand: answer 0 then. It answers a
 * face, or 0 for stock's; the first entry to answer wins.
 *
 * label and name replace the record's (0: the record's); look, when not 0,
 * is the stock id whose UI record draws the knob, and ui, when not 0, an
 * 84-byte UI record of the mod's own (core_knob_looks' rules); min < max
 * replace the range and the default (8.8), which stock's setters clamp to: a
 * turn, a lock, CC and NRPN, RANDOMIZE, a page's paste and its undo, a
 * page's clear (the default). The graphic spans them as core_knob_looks' do.
 * A record without the fine flag keeps whole steps. The value's text stays
 * core_params' (a core_params entry may answer stock ids). Called often, in
 * the UI and MIDI tasks: answer from RAM.
 *
 * Not limited: a value already in the sound when its face changes, a lock
 * already in the pattern, a sound pasted or loaded whole (its machine comes
 * with it, in the mod's sound field) and what modulation adds. A mod reads
 * its words with a clamp of its own.
 *
 * The destination texts (the Dest knobs' value and lists, MODULATION SETUP)
 * show a faced stock id under its face's label and name, for the track they
 * target, asked with core_face_dst set to 1 for the call: a face that only
 * shows a state on the page (a mode's label, say) answers 0 then. A face
 * whose label is the record's own keeps stock's names there. The flag is one
 * for all tasks, so a CC can ask while a list is drawn: a face with a range
 * answers whatever the flag says. */
struct core_knob_face {
    const char *label;      /* up to 4 characters; 0: the record's */
    const char *name;       /* up to 32; 0: the record's */
    int32_t look;           /* a stock id (1..0x126) whose knob it looks like; 0: its own */
    const void *ui;         /* an 84-byte UI record of the mod's own; 0: look's */
    int32_t min, max, def;  /* min < max: the range and default (8.8); else the record's */
};

extern int32_t core_face_dst;   /* 1 while a destination text asks */

struct core_knob_faces {
    int32_t first, last;    /* the ids this entry answers for */
    const struct core_knob_face *(*face)(int32_t id, void *sound);
};

/* ---- core_param_guards (core-a4mk2 0.18, core-ar2 0.34's) -------------
 * An entry may refuse a set of a parameter of synth track 0..3's sound in
 * the current kit through stock's setters: a knob's turn, CC and NRPN,
 * RANDOMIZE, a page's paste, clear and undo. It answers 1 with *stored the
 * value the parameter holds (8.8), and stock stores, records and sends
 * nothing; 0 lets the set through. A lock made with a trig held and a whole
 * sound's paste or load don't go through the setters. Called in the UI and
 * MIDI tasks: answer from RAM.
 *     "contribute": [{"to": "core_param_guards", "order": 50, "data": "00000000",
 *                     "relocs": [[0, "abs32", "sym:my_guard", 0]]}] */
typedef int (*core_param_guard_t)(int32_t track, int32_t id, int32_t *stored);

#endif
