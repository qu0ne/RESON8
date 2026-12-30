/* SPDX-License-Identifier: GPL-3.0-only
 * AXIOM for the M-VAVE FM-1. Copyright (C) 2026 Stephen.
 * ax_dsp.h: fixed-point building blocks. The FM-1's core has no FPU (float is 40-70x slower), so every sample is an
 * integer: Q15 signals (+-32767), uint32 phases, Q14 filter coefficients, 32-bit accumulators. */
#ifndef AX_DSP_H
#define AX_DSP_H

#define Q15 32767
static inline int32_t sat15(int32_t x) { return x > 32767 ? 32767 : x < -32767 ? -32767 : x; }
static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t mul15(int32_t a, int32_t b) { return (a * b) >> 15; }
static inline int32_t iabs(int32_t x) { return x < 0 ? -x : x; }

/* sine of a 32-bit phase, Q15, interpolated */
static inline int32_t sin_fast(uint32_t ph) { return AX_SIN[ph >> 22]; }   /* no interpolation (FM operators) */
static inline int32_t sin_ph(uint32_t ph)
{
    uint32_t i = ph >> 22, f = (ph >> 7) & 0x7FFFu;
    int32_t a = AX_SIN[i], b = AX_SIN[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 15);
}
static inline int32_t cos_ph(uint32_t ph) { return sin_ph(ph + 0x40000000u); }

/* the phase increment of a pitch in 1/256 semitones (MIDI note x 256) */
static uint32_t pinc_of(int32_t n8)
{
    uint32_t n, f, a, b;
    if (n8 < 0)
        n8 = 0;
    if (n8 > 139 * 256)
        n8 = 139 * 256;
    n = (uint32_t)n8 >> 8;
    f = (uint32_t)n8 & 255u;
    a = AX_PINC[n];
    b = AX_PINC[n + 1u];
    return a + (uint32_t)(((uint64_t)(b - a) * f) >> 8);
}
/* x * 2^(oct/256 octaves), oct may be negative (control rate) */
static uint32_t scale_exp2(uint32_t x, int32_t oct8)
{
    int32_t o = oct8 >> 8;
    uint32_t f = (uint32_t)oct8 & 255u;
    uint64_t v = (uint64_t)x * (32768u + AX_EXP2F[f]) >> 15;
    if (o > 0)
        v = o > 20 ? 0xFFFFFFFFull : v << o;
    else if (o < 0)
        v = o < -31 ? 0 : v >> -o;
    return v > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v;
}

/* white noise, xorshift */
static inline uint32_t rnd32(uint32_t *s) { uint32_t x = *s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; *s = x; return x; }
static inline int32_t noise15(uint32_t *s) { return (int32_t)(rnd32(s) >> 16) - 32768; }

/* polyBLEP residual for a discontinuity of height 2 (Q15 out): t in Q15 of a sample, before (-) or after (+) */
static inline int32_t blep_after(int32_t t)  /* 0..32767: t + t - t^2 - 1 */
{
    return t + t - ((t * t) >> 15) - 32767;
}
static inline int32_t blep_before(int32_t t) /* -32767..0: t^2 + t + t + 1 */
{
    return ((t * t) >> 15) + t + t + 32767;
}
/* t = x / inc as Q15 of a sample (x < inc), 32-bit only: 0 when the pitch is too low to need it */
static inline int32_t blep_t(uint32_t x, uint32_t inc)
{
    uint32_t d = inc >> 15;
    return d ? (int32_t)clampi((int32_t)(x / d), 0, 32767) : 32767;
}
/* a band-limited sawtooth: phase, increment; out Q15. Divides only next to a wrap. */
static inline int32_t saw_bl(uint32_t ph, uint32_t inc)
{
    int32_t y = (int32_t)(ph >> 16) - 32768;
    if (ph < inc)
        y -= blep_after(blep_t(ph, inc));
    else if (ph > 0xFFFFFFFFu - inc)
        y -= blep_before(-blep_t(0xFFFFFFFFu - ph, inc));
    return y;
}
/* a band-limited pulse, width pw (32-bit phase fraction) */
static inline int32_t pulse_bl(uint32_t ph, uint32_t inc, uint32_t pw)
{
    int32_t y = ph < pw ? 32767 : -32767;
    uint32_t d = ph - pw;                           /* the falling edge at pw */
    if (ph < inc)
        y += blep_after(blep_t(ph, inc));
    else if (ph > 0xFFFFFFFFu - inc)
        y += blep_before(-blep_t(0xFFFFFFFFu - ph, inc));
    if (d < inc)
        y -= blep_after(blep_t(d, inc));
    else if (d > 0xFFFFFFFFu - inc)
        y -= blep_before(-blep_t(0xFFFFFFFFu - d, inc));
    return sat15(y);
}
static inline int32_t tri_of(uint32_t ph)       /* naive triangle, Q15 */
{
    int32_t s = (int32_t)(ph >> 16) - 32768;
    return (iabs(s) << 1) - 32767;
}

/* soft clip, cubic: x in Q15 (+-1.5 maps to +-1.0, beyond is flat), out Q15. 32-bit only */
static inline int32_t soft15(int32_t x)
{
    int32_t x2, x3;
    if ((uint32_t)(x + 49149) > 98298u) return x > 0 ? 32767 : -32767;
    x2 = ((x >> 1) * (x >> 1)) >> 13;               /* x^2, Q15, <= 73728 */
    x3 = ((x2 >> 2) * x) >> 13;                     /* x^3, Q15 */
    return x - ((x3 * 4855) >> 15);                 /* x - x^3 / 6.75: at most 32767 in here */
}
/* triangle folding: any int32 Q15 back into +-1 */
static inline int32_t fold15(int32_t x)
{
    int32_t p = x + 32768;                          /* period 4.0 = 131072 */
    p &= 131071;
    return p < 65536 ? p - 32768 : 98303 - p;
}

/* Chamberlin state-variable filter, run twice per sample (coefficient Q14 from AX_SVF_F, damping Q14) */
typedef struct { int32_t lp, bp; } svf_t;
static inline int32_t svf_run(svf_t *s, int32_t in, int32_t f, int32_t q, int32_t *hp_out)
{
    int32_t hp, k;
    for (k = 0; k < 2; k++) {                      /* every product stays below 2^31: f <= 26000, states <= 2^16 */
        s->lp = clampi(s->lp + ((f * s->bp) >> 14), -65535, 65535);
        hp = clampi(in - s->lp - ((q * s->bp) >> 14), -65535, 65535);
        s->bp = clampi(s->bp + ((f * hp) >> 14), -65535, 65535);
    }
    *hp_out = hp;
    return s->lp;
}
/* the same filter run once per sample, where that is stable: f1 = 2 f (the single-rate coefficient) */
static inline int32_t svf_run1(svf_t *s, int32_t in, int32_t f1, int32_t q, int32_t *hp_out)
{
    int32_t hp;                                   /* stable here (svf_single_ok): only the resonance store is limited */
    s->lp += (f1 * s->bp) >> 14;
    hp = in - s->lp - ((q * s->bp) >> 14);
    s->bp = clampi(s->bp + ((f1 * clampi(hp, -65535, 65535)) >> 14), -65535, 65535);
    *hp_out = hp;
    return s->lp;
}
/* whether one pass a sample is stable at this coefficient and damping: f1^2 + 2 f1 q < 4 (Q14: < 65536 x 16384 / 16384) */
static inline int svf_single_ok(int32_t f, int32_t q)
{
    int32_t f1 = f * 2;
    return f1 < 26000 && ((f1 * f1) >> 14) + ((2 * f1 * (q >> 1)) >> 13) < 60000;
}
static inline int32_t svf_any(svf_t *s, int32_t in, int32_t f, int32_t q, int single, int32_t *hp)
{
    return single ? svf_run1(s, in, f * 2, q, hp) : svf_run(s, in, f, q, hp);
}
/* cutoff index 0..255 (20 Hz .. 19 kHz, log) for a pitch: the note's own frequency as an index */
static int32_t cut_of_note(int32_t n8)          /* n8 = MIDI x 256; 20 Hz = index 0, 9.9 octaves over 255 */
{
    /* index = (log2(f / 20) / 9.9) * 255; log2(f/20) = (n - 15.486) / 12 (MIDI 15.486 = 20 Hz) */
    int32_t i = ((n8 - 3964) * 255) / (12 * 256 * 99 / 10);
    return clampi(i, 0, 255);
}
static int32_t svf_q_of(int32_t res)            /* resonance 0..100 -> damping Q14 (1.41 .. 0.06): flat up to the cutoff at 0, no dip below it */
{
    int32_t q = 23170 - res * 222;
    return q < 1000 ? 1000 : q;
}

/* The damping the two-pass filter can take at this coefficient: it is stable while q < 2/f - f/2. Wide open (above about 12 kHz) with little
 * resonance it was not: the states ran to the rails and it roared at full level. Less damping up there only lifts what is near 20 kHz. */
static inline int32_t svf_q_safe(int32_t f, int32_t q)
{
    int32_t m = f > 0 ? 536870912 / f - f / 2 : q;
    m -= m >> 3;
    return q > m ? m : q;
}

/* one-pole low-pass, coefficient Q15 */
static inline int32_t lp1(int32_t *z, int32_t in, int32_t k) { *z += ((in - *z) * k) >> 15; return *z; }

#endif
