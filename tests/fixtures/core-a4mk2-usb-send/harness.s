| core-a4mk2's cancelled SYSEX SEND (sysexend.c, send.c), run in unicorn by
| tests/test_core_a4mk2_usb_send.py: the entry; the scene is in stock.c.
        .text
        .globl  _start, done
_start: jsr     scene
done:   bra.s   done
