/* Stock's side of USB MIDI out for tests/test_core_ar2_usb_send.py: a
 * stand-in for the sender (the test points 0x400029e0 at stock_send) that
 * keeps the framing state as stock does, a 32-bit word that is 0xF0 while a
 * SysEx is open, and skips data bytes and an F7 while it is not; the mutex's try-lock
 * and give; and a long reply sent as stock sends one, 0x90 bytes a call with
 * the mutex given between two calls. */
#define SYSEX_OPEN (*(volatile unsigned *)0x413db244)
#define OWNER (*(volatile unsigned *)0x42f67a28)

int core_midi_try_send(int len, const unsigned char *msg);
void core_midi_irq_drain(void);

unsigned char host[2048];               /* what the computer gets */
int host_len;
unsigned char reply[1024], msg[16];
int reply_len, msg_len;                 /* msg goes out after reply byte cut_at */
int cut_at, from_irq, answer;

void stock_send(int len, const unsigned char *p)
{
    while (len-- > 0) {
        unsigned char b = *p++;
        if (SYSEX_OPEN != 0xf0 && b == 0xf0)
            SYSEX_OPEN = 0xf0;
        else if (SYSEX_OPEN != 0xf0 && (b < 0x80 || b == 0xf7))
            continue;
        host[host_len++] = b;
        if (b == 0xf7)
            SYSEX_OPEN = 0;
    }
}

int stock_try_lock(void *m)
{
    (void)m;
    if (OWNER)
        return 0;
    OWNER = 1;
    return 1;
}

void stock_give(void *m)
{
    (void)m;
    OWNER = 0;
}

/* the general send (0x400857ca): the sender under its mutex; SYSEX SEND's NO
 * comes while call number stop_in is sent */
char stop;
int calls, stop_in, dests;

void stock_general(int len, const unsigned char *p, int dest)
{
    if (++calls == stop_in)
        stop = 1;
    dests |= 1 << dest;
    OWNER = 1;
    stock_send(len, p);
    OWNER = 0;
}

/* stock's own long send (0x40085a18), whose place core_sysex_long takes */
static int stock_long(const unsigned char *p, int len, const volatile char *cancel, int dest)
{
    int n;
    while (len > 0 && !*cancel) {
        n = len > 0x90 ? 0x90 : len;
        stock_general(n, p, dest);
        p += n;
        len -= n;
    }
    return !*cancel;
}

static void level(int n)
{
    unsigned short sr = (unsigned short)(0x2000 | n << 8);
    __asm__ volatile("move.w %0,%%sr" : : "d"(sr) : "memory");
}

int core_sysex_long(const unsigned char *data, int len, const volatile char *cancel, int dest);
int flush, cores, sent;                 /* SYSEX SEND: bytes a flush of the writer, core's routine or stock's */

/* a message sent as SYSEX SEND's writer sends it, a flush at a time until one
 * answers 0, then a mod's message from an interrupt */
static void sysex_send(void)
{
    int at, n;
    for (at = 0, sent = 1; at < reply_len && sent; at += n) {
        n = reply_len - at > flush ? flush : reply_len - at;
        sent = (cores ? core_sysex_long : stock_long)(reply + at, n, &stop, 2);
    }
    level(3);
    answer = core_midi_try_send(msg_len, msg);
    level(0);
}

void scene(void)
{
    int at = 0, n;
    if (flush) {
        sysex_send();
        return;
    }
    while (at < reply_len) {
        n = reply_len - at > 0x90 ? 0x90 : reply_len - at;
        OWNER = 1;
        stock_send(n, reply + at);
        OWNER = 0;
        at += n;
        if (at == cut_at) {
            level(from_irq ? 3 : 0);
            answer = core_midi_try_send(msg_len, msg);
            level(0);
        }
    }
    level(3);                           /* the next sequencer tick */
    core_midi_irq_drain();
    level(0);
}

/* what else moments.c names; the scene reaches none of it */
#define NONE(name) void name(void) {}
NONE(core_ext_paste) NONE(core_kit_push_body) NONE(core_kit_reload_all_body)
NONE(core_lost_forget) NONE(core_lost_reload) NONE(core_lost_save_kit)
NONE(core_kit_reload_body) NONE(core_kit_save_body) NONE(core_kit_select_body)
NONE(core_machine_share_set) NONE(core_machine_share_tick) NONE(core_rows_now_reset)
NONE(core_slot_clear_body) NONE(core_slot_copy_body) NONE(core_slot_delete_body)
NONE(core_slot_paste_body) NONE(core_step_pattern_now)
volatile unsigned core_ext_rx_n;
const unsigned ev_kit[1], ev_live_rec[1], ev_machine_set[1], ev_project_slot[1], ev_sysex_in[1];
