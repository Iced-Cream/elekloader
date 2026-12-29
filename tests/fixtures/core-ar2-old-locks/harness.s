| SPDX-License-Identifier: GPL-2.0-or-later
| tests/test_core_ar2_old_locks.py: one call of C's go(), then `done`
        .text
        .globl  _start, done
_start: jsr     go
done:   bra.s   done

| what else rows.c calls: go() needs none of them to do anything
        .globl  core_ext_copied
core_ext_copied:
        .globl  core_lock_item
core_lock_item:
        .globl  core_lock_set_param
core_lock_set_param:
        .globl  core_project_edited
core_project_edited:
        .globl  core_scale_custom
core_scale_custom:
        .globl  core_scale_show
core_scale_show:
        .globl  core_scale_turn
core_scale_turn:
        .globl  core_scale_unshow
core_scale_unshow:
        .globl  core_seq_edge
core_seq_edge:
        .globl  core_steps_any
core_steps_any:
        .globl  core_steps_copy
core_steps_copy:
        .globl  core_steps_list
core_steps_list:
        .globl  core_steps_live
core_steps_live:
        .globl  core_steps_paste
core_steps_paste:
        .globl  core_steps_reload
core_steps_reload:
        .globl  core_steps_src
core_steps_src:
        .globl  core_stepx_copy
core_stepx_copy:
        .globl  core_stepx_drop
core_stepx_drop:
        .globl  core_stepx_list
core_stepx_list:
        .globl  core_stepx_paste
core_stepx_paste:
        .globl  core_store_get
core_store_get:
        moveq   #0,%d0
        rts

        .data
        .globl  core_param_locks
core_param_locks:
        .long   0
