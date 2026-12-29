| core_midi_try_send (moments.c), run in unicorn by
| tests/test_core_ar2_usb_send.py: the entry; the scene is in stock.c.
        .text
        .globl  _start, done
_start: jsr     scene
done:   bra.s   done
