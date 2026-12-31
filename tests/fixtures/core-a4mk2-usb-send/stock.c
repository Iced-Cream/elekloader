/* Stock's side of USB MIDI out for tests/test_core_a4mk2_usb_send.py: a
 * stand-in for the sender (the test points 0x40003578 at stock_send) that
 * keeps the framing state as stock does, a 32-bit word that is 0xF0 while a
 * SysEx is open, and skips data bytes and an F7 while it is not; the mutex's
 * try-lock and give; the general send; and SYSEX SEND's writer. */
#define SYSEX_OPEN (*(volatile unsigned *)0x4133db48)
#define OWNER (*(volatile unsigned *)0x4287c6a8)

int core_midi_try_send(int len, const unsigned char *msg);
int core_sysex_long(const unsigned char *data, int len, const volatile char *cancel, int dest);

unsigned char host[2048];               /* what the computer gets */
int host_len;
unsigned char reply[1024], msg[16];
int reply_len, msg_len;
int flush, cores;                       /* bytes a flush of the writer; core's routine or stock's */
char stop;                              /* the menu's cancel flag, set while call number stop_in is sent */
int calls, stop_in, dests, sent, answer;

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

/* the general send (0x400687aa): the sender under its mutex */
void stock_general(int len, const unsigned char *p, int dest)
{
    if (++calls == stop_in)
        stop = 1;
    dests |= 1 << dest;
    OWNER = 1;
    stock_send(len, p);
    OWNER = 0;
}

/* stock's own long send (0x40068bd8), whose place core_sysex_long takes */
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

/* a message sent as SYSEX SEND's writer sends it, a flush at a time until one
 * answers 0, then a mod's message from an interrupt */
void scene(void)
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
