| SPDX-License-Identifier: GPL-2.0-or-later
| Copyright (C) 2026 irpina, Iced-Cream and the elekloader contributors.
| Part of elekloader, https://github.com/elekloader/elekloader (see NOTICE).
| core-ar2 0.35: the audio interrupt's hot data, in one place.
|
| Every word core's block-path sites read or write in each audio block with
| nothing wanted (no skip, no mute, no hold, no ev_fx_sends handler), in five
| 16-byte lines from a 16-byte boundary, so that the interrupt's off path
| touches five data lines of core's in a block and no others (the D-cache's
| lines are 16 bytes). The code that reads them is in .text.core_hot (each
| file's block-path entries, line-aligned), which the SDK's link puts after
| the rest of core's code, in the order of mod.json's sources.
|
| Only the definitions moved here; each routine reads the same names with the
| same instructions. The names that were local to one file are hidden, so they
| are not exported.
|
| Outside this block on the off path: the event tables ev_render_in,
| ev_render_out, ev_sample_intake and ev_fx_sends, which the linker places.

        .section .bss.core_hot, "aw", @nobits
        .balign 16

| line 0, core_skip_line (0.34; sample.s, idle.s): every byte the voice and
| sample sites test first; the pad bytes stay 0, because h1 ORs the first
| three longs and the voice site tests the fourth whole
        .globl  core_skip_line, core_sample_mute, core_sample_skip_want
        .globl  core_voice_skip_want, core_voice_due, core_voice_dirty
core_skip_line:
core_sample_mute:
        .space  8
core_sample_skip_want:
        .space  1
        .space  3
core_voice_skip_want:                   | idle.s tests this long
        .space  1
core_voice_due:                         | idle.c: slots skipped since their last SYN trig
        .space  1
core_voice_dirty:                       | idle.s: core_voice_state may be nonzero
        .space  1
        .space  1

| line 1: the other switches the sites test with nothing wanted
        .globl  core_fx_skip_want, core_reverb_clear_want, core_delay_clear_want
        .globl  core_route_bypass
        .globl  core_sample_skip_now, usb_in_held, core_voice_snapped
        .hidden core_sample_skip_now, usb_in_held, core_voice_snapped
core_sample_skip_now:                   | sample.s: h2, 8 a block
        .space  1
core_fx_skip_want:                      | fx.s: the send site (2 a block), the delay and reverb sites
        .space  1
core_reverb_clear_want:                 | fx.s: the reverb site, after core_fx_skip_want
        .space  1
core_delay_clear_want:                  | fx.c
        .space  1
usb_in_held:                            | usbin.s: the USB input step + 1, 0 while nobody holds it
        .space  4
core_route_bypass:                      | routehold.s
        .space  4
core_voice_snapped:                     | idle.c: core_voice_boot's snapshot is taken
        .space  1
        .space  3

| line 2: the load (load.s), read and written at the first and the last
| handler of every block, and core_block (core_usb_stream_site reads it)
        .globl  core_audio_load, core_block, load_t0, load_period
        .hidden load_t0, load_period
core_audio_load:
        .space  4
core_block:
        .space  4
load_t0:
        .space  4
load_period:
        .space  4

| line 3: the routing holds' masks (routehold.s), ORed in every block, and
| the stream note, written in every block an Overbridge host sends
        .globl  route_out_main, route_out_fx, core_usb_stream_block
        .hidden route_out_main, route_out_fx
route_out_main:
        .space  4
route_out_fx:
        .space  4
core_usb_stream_block:
        .space  4
        .space  4

| line 4: core_lfo_apply's mod code per track (lock.s writes one byte for
| each of the 13 tracks' LFO passes; lock.c and smooth.c read it)
        .globl  core_lfo_code
core_lfo_code:
        .space  13
        .space  3
