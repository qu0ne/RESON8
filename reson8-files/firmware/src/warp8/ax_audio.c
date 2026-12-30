/* SPDX-License-Identifier: GPL-3.0-only
 * AXIOM for the M-VAVE FM-1. Copyright (C) 2026 Stephen. The I2S part follows Kitten Rack's audio.c (GPL-3.0).
 * ax_audio.c: the I2S output and the audio ISR, which renders AXIOM (ax_core.c ax_render), feeds the USB audio tap
 * and keeps the overload guard: two blocks in a row near the half buffer's length allow
 * one ringing voice fewer (w8_core.c voice_guard fades the quietest tail), and a quarter of a second with some room gives one back. */
#define HALF_FRAMES 128u                         /* 2.9 ms at 44.118 kHz */
#define HALF_WORDS (HALF_FRAMES * 2u)
#define FS 44118u

static int32_t abuf[2u * HALF_WORDS] __attribute__((aligned(4)));
static volatile uint8_t eng_run;
static volatile uint32_t master_q12 = 2048;      /* the MASTER pot, 0..4088 (Q12), square law */
static volatile uint32_t eng_us_last, eng_us_max;
static int32_t eng_l[HALF_FRAMES], eng_r[HALF_FRAMES];
#if FELUCCA_UAC
static int32_t ubuf[2u * HALF_FRAMES];           /* USB gets the mix before the MASTER pot, at full level: the pot sets what you hear, not what you record */
#endif
static void ax_render(int32_t *outl, int32_t *outr, uint32_t n);   /* ax_core.c */
#if FELUCCA_UAC
static void uac_render_start(void);
static void uac_tap(const int32_t *out, uint32_t n);
static void uac_tap8(uint32_t n);                 /* usb.c: the eight tracks, from trk_blk */
#endif
#define OVL_TICKS ((HALF_FRAMES * 1000000u / FS) * 85u / 100u * FM1_TICKS_PER_US)
#define LOW_TICKS ((HALF_FRAMES * 1000000u / FS) * 78u / 100u * FM1_TICKS_PER_US)
static uint8_t ovl_bits;
static uint32_t low_halves;

void fm1_alnk0_irq(void)                        /* via isr_alnk0 (hal/fm1_isr.S) */
{
    uint8_t p = fm1_audio_pending();
    fm1_audio_ack_aux(p);
    if (p & FM1_AUDIO_HALF) {
        uint32_t half = fm1_audio_free_half(), i, t0 = fm1_ticks(), all;
        int32_t *o = &abuf[half * HALF_WORDS];
#if FELUCCA_UAC
        uac_render_start();
#endif
        if (eng_run) {
            int32_t m = (int32_t)master_q12, e;
            while ((e = fm1_input_key_peek()) >= 0) { fm1_input_key_pop(); live_key((uint32_t)(e & 0x7F), (e & 0x80) != 0); }       /* the keys first: heard in this very block */
            ax_render(eng_l, eng_r, HALF_FRAMES);
            for (i = 0; i < HALF_FRAMES; i++) {  /* Q16 (+-1.0) * MASTER -> 24 bit in the low bits, -6 dBFS ceiling */
                o[2u * i] = ((eng_l[i] * m) >> 12) << 6;
                o[2u * i + 1u] = ((eng_r[i] * m) >> 12) << 6;
            }
        } else {
            for (i = 0; i < HALF_WORDS; i++)
                o[i] = 0;
        }
#if FELUCCA_UAC
        if (eng_run && usb8) uac_tap8(HALF_FRAMES);
        else if (eng_run) {
            for (i = 0; i < HALF_FRAMES; i++) {      /* Q16 +-1.0 -> 16 bit, -0.45 dBFS at the limiter's ceiling (uac_tap takes >> 8) */
                ubuf[2u * i] = ((eng_l[i] * 31130) >> 16) << 8;
                ubuf[2u * i + 1u] = ((eng_r[i] * 31130) >> 16) << 8;
            }
            uac_tap(ubuf, HALF_FRAMES);
        } else uac_tap(o, HALF_FRAMES);
#endif
        fm1_audio_ack_half();
        all = fm1_ticks() - t0;
        ovl_bits = (uint8_t)(ovl_bits << 1 | (all > OVL_TICKS));
        if ((ovl_bits & 3u) == 3u) {
            ovl_bits = 0;
            low_halves = 0;
            if (rq.shed < SHED_MAX)
                rq.shed++;
        } else if (all >= LOW_TICKS) {
            low_halves = 0;
        } else if (rq.shed) {
            if (++low_halves > 86u) {            /* a quarter of a second with room: one voice back */
                low_halves = 0;
                rq.shed--;
            }
        }
        eng_us_last = all / FM1_TICKS_PER_US;
        if (eng_us_last > eng_us_max)
            eng_us_max = eng_us_last;
    }
}
extern void isr_alnk0(void);

static void audio_init(void)
{
    uint32_t i;
    for (i = 0; i < 2u * HALF_WORDS; i++)
        abuf[i] = 0;
    fm1_audio_init(abuf, HALF_WORDS, isr_alnk0, 3);
}
