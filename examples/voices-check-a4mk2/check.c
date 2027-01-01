/* SPDX-License-Identifier: GPL-2.0-or-later */
/* a4-voices-check: two engines for a4-voices and a watch over what a4-voices
 * does with them. The picker reads the NOISE page's S&H knob, its lock or its
 * sound lock in (32..95 the tone, 96.. the report), so stock's own controls
 * test sound locks and changes of owner.
 *
 * voices_check (exported) is read with a memory dump; tools/decode.py knows
 * the layout. The screen's last line shows the faults found, the voices'
 * owners, starts and ends. Audio interrupt, but for vc_draw. */
#include <stdint.h>
#include <analog-four-mk2/ui.h>
#include <analog-four-mk2/screen.h>
#include <analog-four-mk2/voices.h>

#define P_SNH 102
#define VOICES A4V_VOICES
#define FRAMES A4V_FRAMES
#define STRIDE (CORE_NOISE_VSTRIDE / 4)
#define VREG(base, stride, v) (*(const volatile uint32_t *)((base) + (stride) * (v)))
#define VCA(v) (*(const volatile uint16_t *)(0x80003d82u + 26 * (v)))
#define BLOCK (*(const volatile uint32_t *)0x41865518u)
#define AMP(v) VREG(0x80006f28u + 24 * (BLOCK & 7), 4, v)
#define REQUEST(t) ((const volatile uint32_t *)(0x428799a0u + 0x4c * (t)))

enum { K_REQUEST = 1, K_END, K_STATE, K_AMP, K_GLIDE, K_CALL };
#define LOG 256
#define CAPS 8

struct entry {
    uint32_t block;
    uint8_t kind, voice, track, x;
    uint32_t w[6];
};
struct voices_check {
    uint32_t magic;                     /* 0x41345643 "A4VC" */
    uint16_t version, log;
    uint32_t tone_id, report_id;
    uint32_t starts, ends, logged, captured;
    uint32_t tone_calls, report_calls;
    /* faults, all 0: sources unequal on a tone or silent voice; noise left on a report one; stock's
     * changed on a voice nobody owns; the EMAC's state changed; a call that breaks voices.h */
    uint32_t bad_equal, bad_clear, bad_stock, bad_emac, bad_call;
    uint32_t pad;
    struct { uint32_t step, voice; int32_t s[2 * FRAMES]; } cap[CAPS];  /* a tone note's first two blocks */
    struct entry e[LOG];
};
volatile struct voices_check voices_check;

extern const char __pool_a4v_engine_ids[];
#define TONE_ID ((uint32_t)&__pool_a4v_engine_ids[0])
#define REPORT_ID ((uint32_t)&__pool_a4v_engine_ids[1])

static uint32_t phase[VOICES], sum[VOICES], emac[7];
static int32_t level[VOICES];
static uint8_t shut[VOICES];            /* blocks a report voice has had its noise fade shut, to 3 */
static uint8_t fresh[VOICES], open[VOICES], glide[VOICES], capturing[VOICES], mine[VOICES], had[VOICES];

static volatile struct entry *entry(unsigned kind, unsigned v, unsigned t, unsigned x)
{
    volatile struct entry *e = &voices_check.e[voices_check.logged++ % LOG];
    e->block = BLOCK;
    e->kind = kind;
    e->voice = v;
    e->track = t;
    e->x = x;
    return e;
}

/* ---- the engines ---- */
static int32_t sine(uint32_t ph)        /* Q15, from a parabola */
{
    int32_t x = ph >> 16 & 0x7fff, y = (x * (32768 - x)) >> 13;
    y = y + ((((y * y) >> 15) - y) * 7373 >> 15);
    return ph >> 31 ? -y : y;
}

static void call(const struct a4v_play *p, unsigned engine)
{
    unsigned v = p->voice, i;
    volatile struct entry *e;
    int first = (p->flags & A4V_TAKEN) != 0;
    if (first == (had[v] == engine) || p->count > A4V_NOTES || ((p->flags & A4V_LEFT) && had[v] != engine))
        voices_check.bad_call++;
    had[v] = p->flags & A4V_LEFT ? 0 : engine;
    if (!(p->flags & (A4V_START | A4V_TRIGLESS | A4V_ENDED | A4V_TAKEN | A4V_LEFT)))
        return;
    e = entry(K_CALL, v, p->track, engine);
    e->w[0] = (uint32_t)p->flags << 24 | p->note << 16 | p->velocity << 8 | p->count;
    e->w[1] = e->w[2] = 0;
    for (i = 0; i < A4V_NOTES; i++) {
        e->w[1] = e->w[1] << 8 | p->notes[i];
        e->w[2] = e->w[2] << 8 | p->velocities[i];
    }
    e->w[3] = p->step1;
    e->w[4] = p->step2;
    e->w[5] = A4V_WORD(p, P_SNH);
}

static void tone(const struct a4v_play *p, int32_t *out)
{
    unsigned v = p->voice, n;
    uint32_t ph = phase[v];
    int32_t to = p->velocity << 7;
    call(p, 1);
    voices_check.tone_calls++;
    if (p->flags & A4V_LEFT)
        return;
    if (!out) {
        voices_check.bad_call++;
        return;
    }
    if (p->flags & A4V_START) {
        ph = 0;
        capturing[v] = 1;
    }
    for (n = 0; n < FRAMES; n++) {
        level[v] += (to - level[v]) >> 3;
        *out++ = sine(ph) * level[v];
        ph += p->step1;
    }
    phase[v] = ph;
    __asm__ volatile ("move.l #0x123456,%%acc0\n\tmove.l #0,%%macsr" ::);   /* a4-voices puts them back */
}

static void report(const struct a4v_play *p, int32_t *out)
{
    call(p, 2);
    voices_check.report_calls++;
    if (out)
        voices_check.bad_call++;
}

const struct a4v_engine tone_engine = { (uint32_t)&__pool_a4v_engine_ids[0], A4V_ABI, 0, "TONE", tone };
const struct a4v_engine report_engine = { (uint32_t)&__pool_a4v_engine_ids[1], A4V_ABI, A4V_REPORT, "REPORT", report };

uint32_t vc_pick(int voice, int track, uint16_t *words)
{
    unsigned snh = VOICE_WORD(words, P_SNH, voice) >> 8;
    (void)track;
    return snh >= 96 ? REPORT_ID : snh >= 32 ? TONE_ID : 0;
}

/* ---- the watch ---- */
void vc_start(unsigned v, unsigned t)
{
    const volatile uint32_t *r = REQUEST(t);
    volatile struct entry *e;
    voices_check.starts++;
    if (v >= VOICES)
        return;
    e = entry(K_REQUEST, v, t, r[1]);           /* the notes asked for */
    e->w[0] = r[2] << 16 | (r[3] & 0xffff);     /* granted, type */
    e->w[1] = r[5];                             /* flags */
    e->w[2] = r[17];                            /* trig flags */
    e->w[3] = (r[6] & 0xff) << 24 | (r[7] & 0xff) << 16 | (r[8] & 0xff) << 8 | (r[9] & 0xff);
    e->w[4] = r[10];                            /* velocities */
    e->w[5] = r[11];
    fresh[v] = 1;
}

void vc_end(unsigned v)
{
    voices_check.ends++;
    if (v < VOICES)
        entry(K_END, v, 0xff, 0);
}

static void emac_state(uint32_t *s)
{
    __asm__ volatile ("move.l %%macsr,%%d0\n\tmove.l %%d0,(%0)\n\tmove.l #0,%%macsr\n\t"
                      "move.l %%acc0,%%d1\n\tmove.l %%d1,4(%0)\n\tmove.l %%acc1,%%d1\n\tmove.l %%d1,8(%0)\n\t"
                      "move.l %%acc2,%%d1\n\tmove.l %%d1,12(%0)\n\tmove.l %%acc3,%%d1\n\tmove.l %%d1,16(%0)\n\t"
                      "move.l %%accext01,%%d1\n\tmove.l %%d1,20(%0)\n\tmove.l %%accext23,%%d1\n\tmove.l %%d1,24(%0)\n\t"
                      "move.l %%d0,%%macsr" :: "a"(s) : "d0", "d1", "memory");
}

static uint32_t sum_of(const int32_t *b)
{
    uint32_t s = 0;
    unsigned n;
    for (n = 0; n < FRAMES; n++)
        s = (s << 1 | s >> 31) ^ b[n] ^ (b[n + 4 * STRIDE] << 3) ^ (b[n + 8 * STRIDE] << 7);
    return s;
}

void vc_before(int32_t *bufs, const int32_t *voice_track)
{
    unsigned v;
    (void)voice_track;
    if (voices_check.magic == 0) {
        voices_check.version = 1;
        voices_check.log = LOG;
        voices_check.tone_id = TONE_ID;
        voices_check.report_id = REPORT_ID;
        voices_check.magic = 0x41345643;
    }
    for (v = 0; v < VOICES; v++)
        if (!a4v_owner[v])
            sum[v] = sum_of(bufs + STRIDE * v);
    emac_state(emac);
}

void vc_after(int32_t *bufs, const int32_t *voice_track)
{
    uint32_t now[7];
    unsigned v, n;
    emac_state(now);
    for (n = 0; n < 7; n++)
        if (now[n] != emac[n]) {
            voices_check.bad_emac++;
            break;
        }
    for (v = 0; v < VOICES; v++) {
        const int32_t *b = bufs + STRIDE * v;
        uint32_t id = a4v_owner[v], a = VREG(0x80003d1cu, 8, v), g = VREG(0x80003d20u, 8, v), amp = AMP(v);
        volatile struct entry *e;
        unsigned is_open = amp != 0;
        mine[v] = id == TONE_ID;
        if (id != REPORT_ID)
            shut[v] = 0;
        if (!id) {
            if (sum[v] != sum_of(b))
                voices_check.bad_stock++;
        } else if (id == REPORT_ID) {   /* the generator's output, the last block's here */
            const volatile int32_t *o = (const volatile int32_t *)(0x8000385cu + 0x80 * v);
            unsigned loud = 0;
            for (n = 0; n < FRAMES; n++)
                loud |= o[n] > 255 || o[n] < -256;      /* below the codec's 24 bits */
            if (shut[v] == 3)
                voices_check.bad_clear += loud;
            else
                shut[v]++;
        } else {
            int32_t differ = 0;
            for (n = 0; n < FRAMES; n++)
                differ |= (b[n] ^ b[n + 4 * STRIDE]) | (b[n] ^ b[n + 8 * STRIDE]);
            if (differ)
                voices_check.bad_equal++;
        }
        if (capturing[v] && mine[v]) {
            volatile int32_t *s;
            if (capturing[v] == 1)
                voices_check.captured++;
            s = voices_check.cap[(voices_check.captured - 1) % CAPS].s + (capturing[v] == 2 ? FRAMES : 0);
            for (n = 0; n < FRAMES; n++)
                s[n] = b[n];
            voices_check.cap[(voices_check.captured - 1) % CAPS].step = (VREG(0x80006a2cu, 8, v) & 0x3fffff) << 9;
            voices_check.cap[(voices_check.captured - 1) % CAPS].voice = v;
            capturing[v] = capturing[v] == 1 ? 2 : 0;
        }
        if (fresh[v] || is_open != open[v]) {   /* a start's first block; the amp opens or closes */
            e = entry(fresh[v] ? K_STATE : K_AMP, v, voice_track[v], is_open);
            e->w[0] = a;
            e->w[1] = g;
            e->w[2] = (uint32_t)VCA(v) << 16 | *(const volatile uint16_t *)(0x4287c4e8u + 2 * v);
            e->w[3] = amp;
            e->w[4] = VREG(0x80006a2cu, 8, v);
            e->w[5] = id;
            fresh[v] = 0;
            open[v] = is_open;
        }
        if ((a != g) != glide[v]) {             /* a slide starts or ends */
            glide[v] = a != g;
            e = entry(K_GLIDE, v, voice_track[v], glide[v]);
            e->w[0] = a;
            e->w[1] = g;
            e->w[2] = e->w[3] = e->w[5] = 0;
            e->w[4] = VREG(0x80006a2cu, 8, v);
        }
    }
}

/* ---- the screen's last line (UI task) ---- */
static char *put(char *s, char c, uint32_t n)
{
    char d[10];
    int k = 0;
    *s++ = c;
    do
        d[k++] = '0' + n % 10;
    while (n /= 10);
    while (k)
        *s++ = d[--k];
    *s++ = ' ';
    return s;
}

void vc_draw(void *bmp)
{
    char text[64], *s = text;
    unsigned v;
    s = put(s, 'F', voices_check.bad_equal + voices_check.bad_clear + voices_check.bad_stock +
                    voices_check.bad_emac + voices_check.bad_call);
    *s++ = 'V';
    for (v = 0; v < VOICES; v++)
        *s++ = !a4v_owner[v] ? '-' : a4v_owner[v] == TONE_ID ? 'T' : a4v_owner[v] == REPORT_ID ? 'R' : '?';
    *s++ = ' ';
    s = put(s, 'S', voices_check.starts);
    s = put(s, 'E', voices_check.ends);
    *s = 0;
    core_text_draw(bmp, 0, 0, 0, CORE_ALIGN_LEFT, text);
}
