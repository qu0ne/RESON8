/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 percussion voice. See warp_voice.h. Integer only. */
#include "w8_compat.h"
#include "ax_tables.h"
#include "ax_dsp.h"
#include "warp_voice.h"

/* Pan law without tables: u = distance toward that side (0..100); gain u*(200-u)/10000 is 0 at the far side, 1 at the near side and
 * 0.75 (-2.5 dB) in the centre, so the middle is not 3 dB down against a hard pan */
static inline int32_t wv_pang(int32_t pan, int right)
{
    int32_t u = (right ? (int32_t)pan + 50 : 50 - (int32_t)pan);
    if (u < 0) u = 0; if (u > 100) u = 100;
    return (u * (200 - u) * 3355) >> 10;         /* Q15, 32763 at u = 100 */
}

const char *const WV_EX_NAME[WV_EX_N] = {"NOISE", "CLICK", "FM BURST"};
const char *const WV_BODY_NAME[WV_BODY_N] = {"SINE", "FM", "MODAL"};
const char *const VA_ENV_NAME[VA_ENV_N] = {"ADSR", "AD", "AR"};

/* a statement for each sample of a chunk, four at a time: the compiler (-Os) does not unroll, and a taken branch costs as much as the work */
#define WV_EACH(...) for (i = 0; i < WV_CHUNK; ) { { __VA_ARGS__; } i++; { __VA_ARGS__; } i++; { __VA_ARGS__; } i++; { __VA_ARGS__; } i++; }
#define WV_ONE30 (1 << 30)
#define WV_DEAD 524288                         /* -66 dB: the voice is over */

/* mode ratios in Q8: harmonic, membrane (drum), free bar (metal) */
static const uint16_t WV_R_HARM[WV_PARTIALS] = {256, 512, 768, 1024, 1280};
static const uint16_t WV_R_MEMB[WV_PARTIALS] = {256, 407, 548, 589, 678};
static const uint16_t WV_R_BAR[WV_PARTIALS] = {256, 707, 1382, 2286, 3415};
static const uint16_t WV_W_MODAL[WV_PARTIALS] = {32767, 17000, 10000, 7000, 5000};
/* FM modulator ratios in Q8, picked by SPREAD */
static const uint16_t WV_FM_RATIO[12] = {128, 256, 362, 512, 707, 768, 896, 1075, 1382, 1792, 2284, 2893};

/* time constant in samples: base * 2^(x * octs / 100) */
static uint32_t wv_tsamp(uint32_t base, unsigned x, unsigned octs)
{
    return scale_exp2(base, (int32_t)(x * octs * 256u / 100u));
}
/* the multiplier per 16-sample wv_chunk of a decay with this time constant: (1 - 1/T)^16, Q30. Integer only. */
static int32_t wv_ccoef(uint32_t T)
{
    uint64_t c;
    unsigned i;
    if (T < 8u) T = 8u;
    c = (uint32_t)WV_ONE30 - (uint32_t)WV_ONE30 / T;
    for (i = 0; i < 4u; i++)                /* ^16 */
        c = (c * c) >> 30;
    return (int32_t)c;
}
static inline int32_t wv_estep(int32_t env, int32_t coef) { return (int32_t)(((int64_t)env * coef) >> 30); }
/* A gain that decays toward silence needs more than 15 bits, or the tail is quantised to a few steps and sounds like noise.
 * Gains here are Q22 (1.0 = 4194304). A small gain times a Q15 signal fits in 32 bits as it is; a large one is shifted first. */
static inline int32_t wv_mulg(int32_t sig, int32_t g)
{
    return g < 65536 ? (sig * g) >> 22 : (sig * (g >> 6)) >> 16;
}
static uint16_t wv_lerp16(uint16_t a, uint16_t b, unsigned t100) { return (uint16_t)((int)a + ((int)b - (int)a) * (int)t100 / 100); }

void wv_open_defaults(wv_params_t *p)
{
    p->flt_type = 0; p->flt_cut = 100; p->flt_res = 0; p->flt_key = 0; p->flt_env = 0; p->flt_dec = 100;
    p->aeg_on = 0; p->aeg_att = 0; p->aeg_hold = 100; p->aeg_dec = 100;
}
void wv_init(wv_t *v, uint32_t seed)
{
    memset(v, 0, sizeof *v);
    v->rng = seed ? seed : 1u;
}

void wv_trigger(wv_t *v, const wv_params_t *p, int note, int vel)
{
    unsigned k, np = p->body_mode == WV_BODY_MODAL ? WV_PARTIALS : 1u;
    uint32_t T = wv_tsamp(441u, p->body_decay, 8u);
    int n = clampi(note + p->tune, 0, 127);
    uint32_t seed = v->rng;

    memset(v, 0, sizeof *v);
    v->rng = seed;
    v->active = 2;                          /* 2 = fresh: the first wv_chunk starts at its target, not ramping */
    v->np = (uint8_t)np;
    v->base_n8 = n * 256;
    v->vel_q15 = vel < 1 ? 1 : (int32_t)clampi(vel, 1, 127) * clampi(vel, 1, 127) * 32767 / 16129;
    v->pe_amt8 = (int32_t)p->pe_amt * 60 * 256 / 100;
    v->pe_env = WV_ONE30;
    v->pe_coef = wv_ccoef(wv_tsamp(88u, p->pe_time, 7u));
    v->ex_env = p->ex_level ? WV_ONE30 : 0;
    v->ex_coef = wv_ccoef(wv_tsamp(44u, p->ex_decay, 7u));
    for (k = 0; k < np; k++) {
        uint32_t Tk = T * 256u / (256u + (uint32_t)p->body_damp * k * 6u);
        unsigned s = p->body_spread;
        if (p->body_mode == WV_BODY_MODAL) {
            v->ratio_q8[k] = s <= 50u ? wv_lerp16(WV_R_HARM[k], WV_R_MEMB[k], s * 2u) : wv_lerp16(WV_R_MEMB[k], WV_R_BAR[k], (s - 50u) * 2u);
            v->w_q15[k] = WV_W_MODAL[k];
        } else {
            v->ratio_q8[k] = 256;
            v->w_q15[k] = 32767;
        }
        v->b_env[k] = WV_ONE30;
        v->b_coef[k] = wv_ccoef(Tk);
    }
    if (p->body_mode == WV_BODY_FM)
        v->ratio_q8[1] = WV_FM_RATIO[clampi((int32_t)p->body_spread * 12 / 101, 0, 11)];
    v->f_env = WV_ONE30;
    v->f_coef = wv_ccoef(wv_tsamp(220u, p->flt_dec, 9u));
    if (p->aeg_on) {
        int32_t ach = (int32_t)(wv_tsamp(44u, p->aeg_att, 11u) / WV_CHUNK);
        v->a_stage = 0;
        v->a_step = WV_ONE30 / (ach < 1 ? 1 : ach);
        v->a_env = p->aeg_att ? 0 : WV_ONE30;
        v->a_hold = (int32_t)p->aeg_hold * p->aeg_hold * 5 / (int32_t)WV_CHUNK;
        v->a_coef = wv_ccoef(wv_tsamp(220u, p->aeg_dec, 9u));
        if (!p->aeg_att) v->a_stage = v->a_hold ? 1u : 2u;
    } else {
        v->a_env = WV_ONE30;
    }
    {   /* equal-power pan: -50 = left, +50 = right */
        v->pan_l = wv_pang(p->pan, 0);
        v->pan_r = wv_pang(p->pan, 1);
    }
}

/* Is the filter doing anything? A low-pass at CUTOFF 100 or a high-pass at 0 that nothing pulls away from there is wide open: left out, so it changes nothing */
static int wv_flt_on(const wv_params_t *p)
{
    if (p->flt_type == 1u) return !(p->flt_cut >= 100u && p->flt_env >= 0 && !p->flt_key);
    if (p->flt_type == 2u) return !(p->flt_cut == 0u && p->flt_env <= 0 && !p->flt_key);
    return p->flt_type != 0u;
}
/* the filter over a chunk: which one and how many passes are settled outside the loop. lim: how far a resonant peak may go */
static void wv_filter(int32_t *bus, int32_t *slp, int32_t *sbp, uint32_t type, int32_t f, int32_t q, int single, int32_t lim)
{
    svf_t s;
    unsigned i;
    int32_t hp;
    s.lp = *slp; s.bp = *sbp;
    if (type == 1u && single) { int32_t f1 = f * 2; WV_EACH(bus[i] = clampi(svf_run1(&s, bus[i], f1, q, &hp), -lim, lim)) }
    else if (type == 1u) WV_EACH(bus[i] = clampi(svf_run(&s, bus[i], f, q, &hp), -lim, lim))
    else if (type == 2u) for (i = 0; i < WV_CHUNK; i++) { svf_any(&s, bus[i], f, q, single, &hp); bus[i] = clampi(hp, -lim, lim); }
    else for (i = 0; i < WV_CHUNK; i++) { svf_any(&s, bus[i], f, q, single, &hp); bus[i] = clampi(s.bp * 2, -32768, 32767); }
    *slp = s.lp; *sbp = s.bp;
}
/* 16 samples of a sine partial added to the bus. gain (Q22) and increment ramp; which of wv_mulg's two ranges applies is settled once when it can be */
static uint32_t wv_partial(int32_t *bus, uint32_t ph, int32_t inc, int32_t di, int32_t g, int32_t dg)
{
    unsigned i;
    int32_t e = g + dg * (int32_t)WV_CHUNK;
    if (g >= 65536 + iabs(dg) && e >= 65536 + iabs(dg)) {
        if (!di) WV_EACH(g += dg; ph += (uint32_t)inc; bus[i] += (sin_ph(ph) * (g >> 6)) >> 16)
        else WV_EACH(inc += di; g += dg; ph += (uint32_t)inc; bus[i] += (sin_ph(ph) * (g >> 6)) >> 16)
    } else if (g < 65536 - iabs(dg) && e < 65536 - iabs(dg)) {
        WV_EACH(inc += di; g += dg; ph += (uint32_t)inc; bus[i] += (sin_ph(ph) * g) >> 22)
    } else {
        WV_EACH(inc += di; g += dg; ph += (uint32_t)inc; bus[i] += wv_mulg(sin_ph(ph), g))
    }
    return ph;
}
/* one chunk, mono and before its level; pan[0], pan[1]: the gain (Q15) that takes it to each side */
static void wv_chunk(wv_t *v, const wv_params_t *p, int32_t *bus, int32_t *pan)
{
    int32_t pe = v->pe_env >> 15;
    int32_t off8 = ((pe * v->pe_amt8) >> 15) + p->pitch_off;
    uint32_t binc = pinc_of(v->base_n8 + off8);
    int32_t dinc[WV_PARTIALS], dg[WV_PARTIALS], gt[WV_PARTIALS], dex, gex;
    uint32_t minc = 0, exinc, exminc, exfm = 0;
    int32_t kq = 0, bl = (int32_t)p->body_level * 327, el = (int32_t)p->ex_level * 327;
    int32_t lvl = (int32_t)p->level * 327;
    int32_t gl, gr;
    int32_t gd = 1024 + (int32_t)p->drive * 60, gf = 1024 + (int32_t)p->fold * 50;
    unsigned k, i, fresh = v->active == 2u, flt = (unsigned)wv_flt_on(p);
    int32_t ff = 0, fq = 0, fs = 0, loud = 0;                /* loud: the most this chunk can reach, Q15 */

    {   /* level, velocity, pan and the modulation gain as one gain per side: one rounding, not four. Pan is read live. */
        int32_t g0 = (lvl * v->vel_q15) >> 15;
        if (p->gmul) g0 = (g0 * (int32_t)p->gmul) >> 15;
        gl = (g0 * wv_pang(p->pan, 0)) >> 15;
        gr = (g0 * wv_pang(p->pan, 1)) >> 15;
    }
    for (k = 0; k < v->np; k++) {
        uint64_t t = k == 0 ? binc : ((uint64_t)binc * v->ratio_q8[k]) >> 8;
        int32_t target = (int32_t)(t > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)t);
        if (fresh) v->inc[k] = target;
        dinc[k] = (target - v->inc[k]) / 16;
        gt[k] = v->b_env[k] > WV_DEAD ? (int32_t)(((int64_t)v->b_env[k] * (int64_t)v->w_q15[k]) >> 23) : 0;   /* Q22; below -66 dB it is over */
        if (p->aeg_on) gt[k] = (int32_t)(((int64_t)gt[k] * v->a_env) >> 30);
        gt[k] = (gt[k] >> 8) * bl >> 7;                      /* BODY LEVEL goes into the gain, so it needs no pass of its own (and it ramps) */
        loud += (gt[k] > v->gain[k] ? gt[k] : v->gain[k]) >> 7;
        if (fresh) v->gain[k] = gt[k];
        dg[k] = (gt[k] - v->gain[k]) / 16;
    }
    if (p->body_mode == WV_BODY_FM) {
        minc = (uint32_t)(((uint64_t)binc * v->ratio_q8[1]) >> 8);
        kq = (int32_t)(((int64_t)((int32_t)p->body_fm * 12 * 20860 / 100) * (v->b_env[0] >> 10)) >> 20);
    }
    {   /* exciter: CLICK and FM BURST sound at a pitch set by COLOR; NOISE uses COLOR as brightness */
        int32_t gx = v->ex_env > WV_DEAD ? (int32_t)(((int64_t)v->ex_env * el) >> 23) : 0;               /* Q22 */
        if (p->aeg_on) gx = (int32_t)(((int64_t)gx * v->a_env) >> 30);
        int32_t n8 = (60 + (int32_t)p->ex_color * 42 / 100) * 256;           /* MIDI 60..102: below the range where the strike aliases */
        exinc = pinc_of(n8);
        exminc = (uint32_t)(((uint64_t)exinc * 362u) >> 8);
        exfm = (uint32_t)(((int64_t)v->ex_env * 56000) >> 30);                 /* the FM burst's index starts bright and decays to a sine */
        if (fresh) v->ex_gain = gx;
        gex = gx;
        dex = (gex - v->ex_gain) / 16;
        loud += (gex > v->ex_gain ? gex : v->ex_gain) >> 7;
    }
    if (flt) {                                          /* the filter's cutoff for this chunk: knob + key follow + envelope */
        int32_t idx = (int32_t)p->flt_cut * 255 / 100 + ((v->base_n8 - 15360) * (int32_t)p->flt_key) / 11900
                      + (int32_t)(((int64_t)v->f_env * ((int32_t)p->flt_env * 255 / 100)) >> 30);
        fq = svf_q_of(p->flt_res);
        ff = (int32_t)AX_SVF_F[clampi(idx, 0, 255)];
        fs = svf_single_ok(ff, fq);
        if (!fs) fq = svf_q_safe(ff, fq);
    }
    /* The sample work, one part at a time over the whole chunk, with its state in locals: the same arithmetic as a loop over samples,
     * without a trip to memory for every term (this is what the processor spends its time on). */
    {
        WV_EACH(bus[i] = 0)
        if (p->body_mode == WV_BODY_MODAL) {
            for (k = 0; k < v->np; k++) {
                if (!v->gain[k] && !gt[k]) continue;             /* a partial that has died away */
                v->ph[k] = wv_partial(bus, v->ph[k], v->inc[k], dinc[k], v->gain[k], dg[k]);
                v->inc[k] += dinc[k] * (int32_t)WV_CHUNK; v->gain[k] += dg[k] * (int32_t)WV_CHUNK;
            }
        } else {
            int32_t inc = v->inc[0], di = dinc[0], g = v->gain[0], dgk = dg[0];
            uint32_t ph = v->ph[0];
            if (!g && !gt[0]) {
                ;
            } else if (p->body_mode == WV_BODY_FM) {
                uint32_t mph = v->mph;
                WV_EACH(inc += di; g += dgk; ph += (uint32_t)inc; mph += minc;
                        bus[i] = wv_mulg(sin_ph(ph + (uint32_t)sin_fast(mph) * (uint32_t)kq), g))
                v->mph = mph;
            } else {
                ph = wv_partial(bus, ph, inc, di, g, dgk);
                inc += di * (int32_t)WV_CHUNK; g += dgk * (int32_t)WV_CHUNK;
            }
            v->inc[0] = inc; v->gain[0] = g; v->ph[0] = ph;
        }
        if (p->ex_level && (v->ex_gain || gex)) {
            int32_t g = v->ex_gain;
            uint32_t ph = v->exph;
            if (p->ex_type == WV_EX_NOISE) {
                int32_t z = v->ex_z, kz = 2000 + (int32_t)p->ex_color * 300;
                uint32_t rng = v->rng;
                WV_EACH(g += dex; z += ((noise15(&rng) - z) * kz) >> 15; bus[i] += wv_mulg(z, g))
                v->ex_z = z; v->rng = rng;
            } else if (p->ex_type == WV_EX_CLICK) {
                WV_EACH(g += dex; ph += exinc; bus[i] += wv_mulg(sin_ph(ph), g))
            } else {
                uint32_t xm = v->exm;
                for (i = 0; i < WV_CHUNK; i++) {
                    g += dex; ph += exinc; xm += exminc;
                    bus[i] += wv_mulg(sin_ph(ph + (uint32_t)(sin_fast(xm) * (int32_t)exfm)), g);
                }
                v->exm = xm;
            }
            v->ex_gain = g; v->exph = ph;
        }
        if (gd == 1024) { if (loud > 1500) WV_EACH(bus[i] = soft15(bus[i])) }              /* below that the curve is a straight line to the last bit */
        else WV_EACH(bus[i] = soft15((clampi(bus[i], -65535, 65535) * gd) >> 10))
        if (p->fold) WV_EACH(bus[i] = fold15((bus[i] * gf) >> 10))
        if (flt) wv_filter(bus, &v->f_lp, &v->f_bp, p->flt_type, ff, fq, fs, 32767);      /* bus is below +-32768 here; the filter clamps at +-65535 */
        pan[0] = gl; pan[1] = gr;
    }
    /* advance the envelopes one wv_chunk */
    v->pe_env = wv_estep(v->pe_env, v->pe_coef);
    v->ex_env = wv_estep(v->ex_env, v->ex_coef);
    v->f_env = wv_estep(v->f_env, v->f_coef);
    if (p->aeg_on) {
        if (v->a_stage == 0u) { v->a_env += v->a_step; if (v->a_env >= WV_ONE30) { v->a_env = WV_ONE30; v->a_stage = v->a_hold ? 1u : 2u; } }
        else if (v->a_stage == 1u) { if (--v->a_hold <= 0) v->a_stage = 2u; }
        else v->a_env = wv_estep(v->a_env, v->a_coef);
    }
    {
        int alive = v->ex_env > WV_DEAD && p->ex_level;
        for (k = 0; k < v->np; k++) {
            v->b_env[k] = wv_estep(v->b_env[k], v->b_coef[k]);
            if (v->b_env[k] > WV_DEAD) alive = 1;
        }
        if (p->aeg_on && v->a_stage == 2u && v->a_env <= WV_DEAD) alive = 0;   /* the amp envelope ended the sound */
        v->active = alive ? 1u : 0u;
    }
}

/* the same track was hit again: what is left of this voice dies away in about a third of a second instead of ringing on under the new hit */
void wv_hurry(wv_t *v)
{
    static const int32_t C = 1067500000;                        /* (1 - 16 / 2640)^1 per chunk, Q30: a time constant of 60 ms */
    unsigned k;
    for (k = 0; k < v->np; k++) if (v->b_coef[k] > C) v->b_coef[k] = C;
    if (v->ex_coef > C) v->ex_coef = C;
}
int wv_render16(wv_t *v, const wv_params_t *p, int32_t *mono, int32_t *pan) { wv_chunk(v, p, mono, pan); return v->active; }
int wv_render(wv_t *v, const wv_params_t *p, int32_t *left, int32_t *right, unsigned n)
{
    unsigned i, k;
    int32_t m[WV_CHUNK], g[2];
    for (i = 0; i + WV_CHUNK <= n && v->active; i += WV_CHUNK) {
        wv_chunk(v, p, m, g);
        for (k = 0; k < WV_CHUNK; k++) { left[i + k] += (m[k] * g[0]) >> 15; right[i + k] += (m[k] * g[1]) >> 15; }
    }
    return v->active;
}


/* ===================================================================== the virtual analog voice */
/* PolyBLEP residual, Q15 (-32768..32768): smooths a step at the wrap of a 32-bit phase that advances by inc per sample */
static inline int32_t va_blep(uint32_t ph, uint32_t inc)
{
    uint32_t d = inc >> 15;
    if (d == 0u) return 0;
    if (ph < inc) {                                  /* just after the edge */
        int32_t t = (int32_t)(ph / d);
        return t + t - ((t * t) >> 15) - 32768;
    }
    if (ph > 0u - inc) {                             /* just before it */
        int32_t t = (int32_t)((0u - ph) / d);
        return ((t * t) >> 15) - t - t + 32768;
    }
    return 0;
}
static inline int32_t va_tri(uint32_t ph)
{
    int32_t v = (int32_t)(ph >> 16);
    return v < 32768 ? v * 2 - 32768 : 98303 - v * 2;
}
/* An oscillator's wave, worked out once per 16-sample chunk (no division per sample): which two shapes it blends and how much */
typedef struct { uint8_t seg; int32_t t15; uint32_t thr; } va_wp_t;
static void va_wprep(va_wp_t *w, unsigned wave, unsigned pw)
{
    unsigned x = wave > 100u ? 300u : wave * 3u;
    w->seg = (uint8_t)(x < 100u ? 0u : x < 200u ? 1u : 2u);
    w->t15 = (int32_t)(x - 100u * w->seg) * 327;             /* the blend, Q15 (0..32700) */
    w->thr = (50u - (pw > 100u ? 100u : pw) * 48u / 100u) * 42949672u;   /* the pulse's width as a phase */
}
/* a + (b - a) t, t Q15, for a 17-bit difference: exact, in 32 bits (the chip has no wide multiply) */
static inline int32_t va_mix(int32_t a, int32_t b, int32_t t)
{
    int32_t d = b - a;
    return a + (((d >> 8) * t + (((d & 255) * t) >> 8)) >> 7);
}
/* wave 0..100: 0 sine, 33 triangle, 66 saw, 100 pulse; pulse width 0..100 narrows the pulse from 50 % to 2 %. inc = 0: no edge smoothing (drawing) */
static inline int32_t va_osc(uint32_t ph, uint32_t inc, const va_wp_t *w)
{
    int32_t a, b;
    if (w->seg == 0u) { a = sin_ph(ph); b = va_tri(ph); }
    else if (w->seg == 1u) { a = va_tri(ph); b = (int32_t)(ph >> 16) - 32768 - va_blep(ph, inc); }
    else {
        a = (int32_t)(ph >> 16) - 32768 - va_blep(ph, inc);
        b = (ph < w->thr ? 32767 : -32767) + va_blep(ph, inc) - va_blep(ph - w->thr, inc);
    }
    return va_mix(a, b, w->t15);
}
/* a chunk of an oscillator: the shape is chosen once, not per sample. binc = 0: no edge smoothing. pm: a phase offset per sample, or 0 */
static uint32_t va_osc_run(int32_t *o, uint32_t ph, uint32_t inc, uint32_t binc, const va_wp_t *w, const uint32_t *pm)
{
    unsigned i;
    int32_t t = w->t15;
    uint32_t thr = w->thr, bw = binc >> 15 ? binc : 0u;
#define VA_Q (ph += inc, pm ? ph + pm[i] : ph)
#define VA_NEAR(q) ((q) + bw < bw * 2u)                                /* next to the wrap: the only place that needs smoothing */
    if (w->seg == 0u) {
        if (!t) WV_EACH(uint32_t q = VA_Q; o[i] = sin_ph(q))
        else for (i = 0; i < WV_CHUNK; i++) { uint32_t q = VA_Q; o[i] = va_mix(sin_ph(q), va_tri(q), t); }
    } else if (w->seg == 1u) {
        for (i = 0; i < WV_CHUNK; i++) {
            uint32_t q = VA_Q;
            int32_t a = (int32_t)(q >> 16) - 32768;
            if (VA_NEAR(q)) a -= va_blep(q, binc);
            o[i] = va_mix(va_tri(q), a, t);
        }
    } else if (!t) {
        WV_EACH(uint32_t q = VA_Q; int32_t a = (int32_t)(q >> 16) - 32768; if (VA_NEAR(q)) a -= va_blep(q, binc); o[i] = a)
    } else {
        for (i = 0; i < WV_CHUNK; i++) {
            uint32_t q = VA_Q;
            int32_t a = (int32_t)(q >> 16) - 32768, b = q < thr ? 32767 : -32767;
            if (VA_NEAR(q)) { int32_t e = va_blep(q, binc); a -= e; b += e; }
            q -= thr;
            if (VA_NEAR(q)) b -= va_blep(q, binc);
            o[i] = t >= 32373 ? b : va_mix(a, b, t);
        }
    }
    return ph;
}
int32_t va_wave_at(unsigned wave, unsigned pw, uint32_t phase) { va_wp_t w; va_wprep(&w, wave, pw); return va_osc(phase, 0, &w); }

void va_init(va_t *v, uint32_t seed)
{
    memset(v, 0, sizeof *v);
    v->rng = seed ? seed : 1u;
}
void va_release(va_t *v) { if (v->active) { if (v->stage < 3u) v->stage = 3u; v->gate_on = 0; } }   /* a looping AR voice is in stage 3 with its gate on: it has to stop too */
void va_trigger(va_t *v, const wv_params_t *p, int note, int vel, uint32_t gate_samples, int32_t from8)
{
    uint32_t seed = v->rng;
    va_t o = *v;
    memset(v, 0, sizeof *v);
    v->rng = seed;
    v->active = 1;
    v->note = (uint8_t)clampi(note + p->tune, 0, 127);
    v->tgt8 = (int32_t)v->note * 256;
    v->n8 = (p->va_glide && from8 >= 0) ? from8 : v->tgt8;
    if (p->va_phase) { v->ph1 = v->ph2 = v->phs = 0; }
    else { v->ph1 = rnd32(&v->rng); v->ph2 = rnd32(&v->rng); v->phs = v->ph1; }
    v->vel_q15 = vel < 1 ? 1 : (int32_t)clampi(vel, 1, 127) * clampi(vel, 1, 127) * 32767 / 16129;
    v->pe_env = WV_ONE30;
    v->pe_coef = wv_ccoef(wv_tsamp(88u, p->pe_time, 7u));
    v->pe_amt8 = (int32_t)p->pe_amt * 60 * 256 / 100;
    v->f_env = WV_ONE30;
    v->f_coef = wv_ccoef(wv_tsamp(220u, p->flt_dec, 9u));
    {   /* the envelope */
        int32_t ach = (int32_t)(wv_tsamp(44u, p->va_att, 11u) / WV_CHUNK);
        v->a_step = WV_ONE30 / (ach < 1 ? 1 : ach);
        v->c_dec = wv_ccoef(wv_tsamp(220u, p->va_dec, 9u));
        v->c_rel = wv_ccoef(wv_tsamp(220u, p->va_rel, 9u));
        v->sus30 = (int32_t)p->va_sus * (WV_ONE30 / 100);
        v->env = p->va_att ? 0 : WV_ONE30;
        v->stage = p->va_att ? 0u : (p->va_etype == VA_ENV_AR ? (p->va_loop ? 3u : 2u) : 1u);
        v->gate_on = 1;
        v->gate_left = (int32_t)(gate_samples > 2000000000u ? 2000000000u : gate_samples);
    }
    if (o.active) {                                  /* the voice still sounds (a mono track, a stolen voice): carry on from where it is, so the new note does not click */
        if (!p->va_phase) { v->ph1 = o.ph1; v->ph2 = o.ph2; v->phs = o.phs; }
        v->f_lp = o.f_lp; v->f_bp = o.f_bp; v->nz = o.nz;
        v->gain = o.gain;
        v->last_l = o.last_l; v->last_r = o.last_r; v->seam = 1;
        if (p->va_att) v->env = v->gain << 8;        /* an attack rises from the level it finds */
    }
}
/* one 16-sample chunk of the envelope */
static void va_env_chunk(va_t *v, const wv_params_t *p)
{
    int32_t target, d;
    if (v->gate_on) {
        v->gate_left -= (int32_t)WV_CHUNK;
        if (v->gate_left <= 0 && !(p->va_etype == VA_ENV_AD && !p->va_loop)) { v->gate_on = 0; if (v->stage < 3u) v->stage = 3u; }
    }
    switch (v->stage) {
    case 0:                                          /* attack */
        v->env += v->a_step;
        if (v->env >= WV_ONE30) { v->env = WV_ONE30; v->stage = p->va_etype == VA_ENV_AR ? (p->va_loop ? 3u : 2u) : 1u; }
        break;
    case 1:                                          /* decay (to the sustain level, or to nothing for AD) */
        target = p->va_etype == VA_ENV_AD ? 0 : v->sus30;
        d = wv_estep(v->env - target, v->c_dec);
        v->env = target + d;
        if (d <= WV_DEAD) {
            v->env = target;
            if (p->va_loop && v->gate_on) v->stage = 0u;
            else if (p->va_etype == VA_ENV_AD) v->active = 0;
            else v->stage = 2u;
        }
        break;
    case 2: break;                                   /* sustain: until the gate ends */
    default:                                         /* release */
        v->env = wv_estep(v->env, v->c_rel);
        if (v->env <= WV_DEAD) {
            if (p->va_loop && v->gate_on && p->va_etype == VA_ENV_AR) { v->stage = 0u; v->env = 0; }
            else v->active = 0;
        }
        break;
    }
}
static void va_chunk(va_t *v, const wv_params_t *p, int32_t *L, int32_t *R)
{
    int32_t pe = v->pe_env >> 15, off8, n1, n2, gl, gr, lvl = (int32_t)p->level * 327, g22, dg;
    int32_t gd = 1024 + (int32_t)p->drive * 60, gf = 1024 + (int32_t)p->fold * 50, gsat = 1024 + (int32_t)p->va_sat * 30;
    int32_t ff = 0, fq = 0, fs = 0, w1, w2, a1, a2, asub, anz, alev, fmk, nk;
    uint32_t inc1, inc2, incs;
    va_wp_t wp1, wp2;
    unsigned i, flags = p->va_o2flags, fm = p->va_fm, flt = (unsigned)wv_flt_on(p);
    if (p->va_glide && v->n8 != v->tgt8) {           /* glide: a share of the distance each chunk */
        int32_t d = v->tgt8 - v->n8, k = 1 + (int32_t)p->va_glide * (int32_t)p->va_glide / 12;
        v->n8 += d / k;
        if (d / k == 0) v->n8 = v->tgt8;
    } else v->n8 = v->tgt8;
    off8 = ((pe * v->pe_amt8) >> 15) + p->pitch_off;
    n1 = clampi(v->n8 + off8, 0, 127 * 256);
    n2 = (flags & VA_F_KEY ? v->n8 + off8 : 60 * 256) + (int32_t)p->va_o2semi * 256 + (int32_t)p->va_o2det * 5 + p->o2_off;
    n2 = clampi(n2, 0, 127 * 256);
    inc1 = pinc_of(n1); inc2 = pinc_of(n2); incs = inc1 >> 1;
    va_wprep(&wp1, p->va_o1w, p->va_o1pw); va_wprep(&wp2, p->va_o2w, p->va_o2pw);
    {   /* level, velocity, pan and the modulation gain, as the drum voice does */
        int32_t g0 = (lvl * v->vel_q15) >> 15;
        if (p->gmul) g0 = (g0 * (int32_t)p->gmul) >> 15;
        gl = (g0 * wv_pang(p->pan, 0)) >> 15;
        gr = (g0 * wv_pang(p->pan, 1)) >> 15;
    }
    w1 = p->va_bal <= 50u ? 100 : (100 - (int32_t)p->va_bal) * 2;
    w2 = p->va_bal >= 50u ? 100 : (int32_t)p->va_bal * 2;
    alev = (int32_t)p->va_level * 327;                /* OSC LEVEL goes into each source's own gain */
    a1 = w1 * 160 * alev >> 15; a2 = w2 * 160 * alev >> 15;      /* 0.5 each at full: two oscillators sum below full scale */
    asub = (int32_t)p->va_sub * 160 * alev >> 15; anz = (int32_t)p->va_noise * 160 * alev >> 15;
    fmk = (int32_t)fm * 2620;
    nk = 800 + (int32_t)p->va_ncol * 300;            /* noise brightness: the low-pass coefficient */
    if (flt) {
        int32_t cut = (int32_t)p->flt_cut * 255 / 100, e = (int32_t)(((int64_t)v->f_env * (int32_t)p->flt_env) >> 30), idx;
        /* the envelope moves the cutoff through the range that is LEFT (up: toward the top; down: toward the bottom), so a high cutoff plus
         * an envelope never just runs off the end and rings */
        idx = cut + (e >= 0 ? e * (255 - cut) / 100 : e * cut / 100) + ((v->n8 - 15360) * (int32_t)p->flt_key) / 11900;
        fq = svf_q_of(p->flt_res);
        ff = (int32_t)AX_SVF_F[clampi(idx, 0, 255)];
        fs = svf_single_ok(ff, fq);
        if (!fs) fq = svf_q_safe(ff, fq);
    }
    g22 = v->env >> 8;
    dg = (g22 - v->gain) / 16;
    {
        int32_t o1[WV_CHUNK], o2[WV_CHUNK], g = v->gain;
        uint32_t pm[WV_CHUNK], rng = v->rng;
        /* oscillator 2 (or its noise), then oscillator 1, which it may push or multiply */
        if (flags & VA_F_NOISE) {
            int32_t nz = v->nz;
            for (i = 0; i < WV_CHUNK; i++) { nz += ((noise15(&rng) - nz) * nk) >> 15; o2[i] = nz; }
            v->nz = nz; v->ph2 += inc2 * WV_CHUNK;
        } else if (flags & VA_F_SYNC) {
            uint32_t m = v->ph1, s = v->ph2;
            for (i = 0; i < WV_CHUNK; i++) {
                uint32_t old = m;
                m += inc1; s += inc2;
                if (m < old) s = 0;
                o2[i] = va_osc(s, inc2, &wp2);
            }
            v->ph2 = s;
        } else if (a2 || fm || (flags & VA_F_RING)) v->ph2 = va_osc_run(o2, v->ph2, inc2, inc2, &wp2, 0);
        else { v->ph2 += inc2 * WV_CHUNK; for (i = 0; i < WV_CHUNK; i++) o2[i] = 0; }
        if (fm) for (i = 0; i < WV_CHUNK; i++) pm[i] = (uint32_t)o2[i] * (uint32_t)fmk;      /* deep linear FM: OSC 2 pushes OSC 1's phase */
        v->ph1 = va_osc_run(o1, v->ph1, inc1, fm ? 0u : inc1, &wp1, fm ? pm : 0);
        if (flags & VA_F_RING) for (i = 0; i < WV_CHUNK; i++) o2[i] = (o1[i] * o2[i]) >> 15;
        if (a2) WV_EACH(o1[i] = (o1[i] * a1 + o2[i] * a2) >> 15) else WV_EACH(o1[i] = (o1[i] * a1) >> 15)
        if (asub) {
            uint32_t s = v->phs;
            if (p->va_subw) WV_EACH(s += incs; o1[i] += (va_tri(s) * asub) >> 15) else WV_EACH(s += incs; o1[i] += s < 0x80000000u ? asub : -asub)
        }
        v->phs += incs * WV_CHUNK;
        if (p->va_noise) WV_EACH(o1[i] += (noise15(&rng) * anz) >> 15)
        v->rng = rng;
        if (p->va_sat) WV_EACH(o1[i] = soft15((clampi(o1[i], -65535, 65535) * gsat) >> 10))  /* saturation: colour, with the level left to the master */
        if (p->drive) WV_EACH(o1[i] = soft15((clampi(o1[i], -65535, 65535) * gd) >> 10))
        if (p->fold) WV_EACH(o1[i] = fold15((clampi(o1[i], -65535, 65535) * gf) >> 10))
        if (flt) {
            WV_EACH(o1[i] = clampi(o1[i], -65535, 65535))
            wv_filter(o1, &v->f_lp, &v->f_bp, p->flt_type, ff, fq, fs, 65535);
            WV_EACH(o1[i] = soft15(o1[i]))                                 /* a resonant peak rounds off instead of clipping */
        }
        if (!v->seam && !v->fade) {                      /* straight into the mix */
            int32_t x = 0;
            WV_EACH(g += dg; x = wv_mulg(clampi(o1[i], -32767, 32767), g); L[i] += (x * gl) >> 15; R[i] += (x * gr) >> 15)
            v->gain = g; v->last_l = (x * gl) >> 15; v->last_r = (x * gr) >> 15;
        } else {
            WV_EACH(g += dg; o2[i] = wv_mulg(clampi(o1[i], -32767, 32767), g); o1[i] = (o2[i] * gl) >> 15; o2[i] = (o2[i] * gr) >> 15)
            v->gain = g;
            if (v->seam) { v->seam = 0; v->off_l = v->last_l - o1[0]; v->off_r = v->last_r - o2[0]; v->fade = 64; }
            for (i = 0; i < WV_CHUNK && v->fade; i++) { o1[i] += (v->off_l * v->fade) >> 6; o2[i] += (v->off_r * v->fade) >> 6; v->fade--; }
            v->last_l = o1[WV_CHUNK - 1u]; v->last_r = o2[WV_CHUNK - 1u];
            WV_EACH(L[i] += o1[i]; R[i] += o2[i])
        }
    }
    v->pe_env = wv_estep(v->pe_env, v->pe_coef);
    v->f_env = wv_estep(v->f_env, v->f_coef);
    va_env_chunk(v, p);
}
int va_render(va_t *v, const wv_params_t *p, int32_t *left, int32_t *right, unsigned n)
{
    unsigned i;
    for (i = 0; i + WV_CHUNK <= n && v->active; i += WV_CHUNK)
        va_chunk(v, p, left + i, right + i);
    return v->active;
}
