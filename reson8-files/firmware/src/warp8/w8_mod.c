/* SPDX-License-Identifier: GPL-3.0-only
 * RESON8 modulation engine: 4 LFOs, 2 global envelopes and a 16-slot matrix (types in w8_mod_t.h). Included by w8_core.c right after the project.
 * Control rate: every 16-sample chunk. With no slot set and no envelope on, none of this runs (mod_any == 0). */
/* run state (not saved) */
static uint32_t mo_ph[NLFO], mo_rng = 0x2545F491u;
static int32_t mo_lfo[NLFO], mo_sh[NLFO], mo_shn[NLFO];
static int32_t mo_env[NGENV], mo_envs[NGENV], mo_envh[NGENV];       /* Q15 level, stage 0..3, hold chunks left */
static int32_t mo_src[MS_N];                                         /* this chunk's source values, +-32767 (envelope 0..32767) */
static int32_t mo_vel[NT], mo_rnd[NT];
static uint8_t mo_last;                                              /* the track hit last: whose velocity and random a shared effect takes when the slot says ALL */
static uint8_t mo_any, mo_trk;                                       /* mo_trk: the tracks something modulates; the others skip it all */

static uint32_t mo_rand(void) { mo_rng = mo_rng * 1664525u + 1013904223u; return mo_rng >> 8; }
static void mod_refresh(void)                                        /* is anything switched on? (call after any edit) */
{
    uint32_t i;
    uint8_t trk = 0;
    mo_any = 0;
    for (i = 0; i < MOD_SLOTS; i++) if (P.gmod[i].src && P.gmod[i].amt) mo_any = 1;
    for (i = 0; i < MOD_SLOTS; i++) if (P.mod[i].src && P.mod[i].amt) { mo_any = 1; if (!MD_ISSEQ(P.mod[i].dst)) trk |= P.mod[i].trk >= 8u ? 0xFFu : (uint8_t)(1u << P.mod[i].trk); }
    for (i = 0; i < NGENV; i++) if (P.genv[i].on && P.genv[i].amp) { mo_any = 1; trk |= P.genv[i].mask; }
    mo_trk = trk;
}
static void mod_hit(uint32_t t, int32_t vel)
{
    uint32_t i;
    mo_vel[t] = vel * 32767 / 127;
    mo_last = (uint8_t)t;
    mo_rnd[t] = (int32_t)(mo_rand() & 65535u) - 32768;
    for (i = 0; i < NLFO; i++) if (P.lfo[i].restart) mo_ph[i] = 0;
    for (i = 0; i < NGENV; i++)
        if (P.genv[i].on && (P.genv[i].mask >> t & 1u)) { mo_envs[i] = 0; mo_envh[i] = 0; if (!P.genv[i].att) { mo_env[i] = 32767; mo_envs[i] = 1; } }
}
static int32_t mod_wave(uint32_t shape, uint32_t ph, uint32_t i)
{
    int32_t v;
    switch (shape) {
    case LS_SINE: return sin_fast(ph);
    case LS_TRI: v = (int32_t)(ph >> 16); return v < 32768 ? v * 2 - 32768 : 98303 - v * 2;
    case LS_SAW: return (int32_t)(ph >> 16) - 32768;
    case LS_SAWD: return 32767 - (int32_t)(ph >> 16);
    case LS_SQR: return ph < 0x80000000u ? 32767 : -32767;
    case LS_SH: return mo_sh[i];
    default: {                                                       /* smooth random: glide from the last value to the next */
        int32_t f = (int32_t)(ph >> 17);
        return mo_sh[i] + (((mo_shn[i] - mo_sh[i]) * f) >> 15);
    }
    }
}
/* the GLOBAL matrix's pull on one destination now, -100..100 */
static int32_t gmod_sum(uint32_t dst)
{
    uint32_t i;
    int32_t a = 0;
    for (i = 0; i < MOD_SLOTS; i++) {
        const mslot_t *q = &P.gmod[i];
        uint32_t t = q->trk < NT ? q->trk : mo_last;
        if (q->dst != dst || !q->src || !q->amt) continue;
        a += (q->src == MS_VEL ? mo_vel[t] : q->src == MS_RND ? mo_rnd[t] : mo_src[q->src % MS_N]) * q->amt / 32767;
    }
    return clampi(a, -100, 100);
}
static void mod_chunk(void)                                          /* advance the sources by one 16-sample chunk */
{
    uint32_t i;
    if (!mo_any) return;
    for (i = 0; i < NLFO; i++) {
        const lfo_t *l = &P.lfo[i];
        uint32_t old = mo_ph[i], inc;
        if (l->clk) inc = (uint32_t)P.bpm * 2494080u / LSYNC_LEN[l->sync % LSYNCS];     /* locked to the tempo (and the external clock's tempo) */
        else inc = (uint32_t)scale_exp2(5u, (int32_t)l->rate * 256 / 10) * 15578u;
        mo_ph[i] += inc;
        if (mo_ph[i] < old) {                                        /* the cycle wrapped: a new random target */
            mo_sh[i] = l->shape == LS_RND ? mo_shn[i] : (int32_t)(mo_rand() & 65535u) - 32768;
            mo_shn[i] = (int32_t)(mo_rand() & 65535u) - 32768;
        }
        mo_lfo[i] = mod_wave(l->shape, mo_ph[i], i) * (int32_t)l->depth / 100;
        mo_src[MS_LFO1 + i] = mo_lfo[i];
    }
    for (i = 0; i < NGENV; i++) {
        genv_t gg = P.genv[i], *g = &gg;
        if (g->on && mo_any) {                                       /* its stages, moved by the GLOBAL matrix */
            uint32_t b = i ? MD_E2ATT : MD_E1ATT;
            g->att = (uint8_t)clampi(g->att + gmod_sum(b), 0, 100); g->hold = (uint8_t)clampi(g->hold + gmod_sum(b + 1u), 0, 100); g->dec = (uint8_t)clampi(g->dec + gmod_sum(b + 2u), 0, 100);
        }
        if (g->on) {
            if (mo_envs[i] == 0) { mo_env[i] += 32767 / (1 + (int32_t)(scale_exp2(44u, (int32_t)g->att * 256 * 11 / 100) / CH)); if (mo_env[i] >= 32767) { mo_env[i] = 32767; mo_envs[i] = 1; mo_envh[i] = (int32_t)g->hold * g->hold * 5 / (int32_t)CH; } }
            else if (mo_envs[i] == 1) { if (--mo_envh[i] <= 0) mo_envs[i] = 2; }
            else mo_env[i] -= (mo_env[i] * 16) / (int32_t)scale_exp2(220u, (int32_t)g->dec * 256 * 9 / 100) + 1;
            if (mo_env[i] < 0) mo_env[i] = 0;
        }
        mo_src[MS_ENV1 + i] = mo_env[i];
    }
}
/* a voice's envelopes, as the note starts: they shape the whole note */
static void mod_trig(wv_params_t *p, uint32_t t)
{
    uint32_t i;
    if (!mo_any) return;
    for (i = 0; i < MOD_SLOTS; i++) {
        const mslot_t *m = &P.mod[i];
        int32_t d;
        if (!m->src || !m->amt || !MD_ISENV(m->dst) || (m->trk != 8u && m->trk != t)) continue;
        d = (m->src == MS_VEL ? mo_vel[t] : m->src == MS_RND ? mo_rnd[t] : mo_src[m->src % MS_N]) * m->amt / 32767;     /* -100..100 */
#define MODE(f) p->f = (uint8_t)clampi((int32_t)p->f + d, 0, 100)
        switch (m->dst) {
        case MD_BDEC: MODE(body_decay); break; case MD_EDEC: MODE(ex_decay); break; case MD_AATT: MODE(aeg_att); break; case MD_ADEC: MODE(aeg_dec); break;
        case MD_FDEC: MODE(flt_dec); break; case MD_VATT: MODE(va_att); break; case MD_VDEC: MODE(va_dec); break; case MD_VSUS: MODE(va_sus); break;
        default: MODE(va_rel); break;
        }
#undef MODE
    }
}
/* the copy of a voice's parameters, as modulated this chunk */
static void mod_apply(const wv_params_t *in, wv_params_t *out, uint32_t t)
{
    uint32_t i;
    int32_t gm = 32768;
    *out = *in;
    if (!mo_any) return;
    for (i = 0; i < NGENV; i++)
        if (P.genv[i].on && P.genv[i].amp && (P.genv[i].mask >> t & 1u)) gm = (gm * mo_env[i]) >> 15;
    for (i = 0; i < MOD_SLOTS; i++) {
        const mslot_t *m = &P.mod[i];
        int32_t sv, d;
        if (!m->src || !m->amt || (m->trk != 8u && m->trk != t)) continue;
        sv = m->src == MS_VEL ? mo_vel[t] : m->src == MS_RND ? mo_rnd[t] : mo_src[m->src % MS_N];
        d = sv * m->amt / 100;                                       /* +-32767 at full amount */
#define MODU(f, hi) out->f = (uint8_t)clampi((int32_t)out->f + (d * (hi) >> 15), 0, (hi))
        switch (m->dst) {
        case MD_LEVEL: gm = clampi(gm + (d >> 0), 0, 65535); break;                  /* +-100 % of unity */
        case MD_PAN: out->pan = (int8_t)clampi((int32_t)out->pan + (d * 50 >> 15), -50, 50); break;
        case MD_DRIVE: MODU(drive, 100); break;
        case MD_FOLD: MODU(fold, 100); break;
        case MD_BLEVEL: MODU(body_level, 100); break;
        case MD_ELEVEL: MODU(ex_level, 100); break;
        case MD_ECOLOR: MODU(ex_color, 100); break;
        case MD_CUT: MODU(flt_cut, 100); break;
        case MD_RES: MODU(flt_res, 100); break;
        case MD_FENV: out->flt_env = (int8_t)clampi((int32_t)out->flt_env + (d * 100 >> 15), -100, 100); break;
        case MD_FM: if (out->eng) { MODU(va_fm, 100); } else { MODU(body_fm, 100); } break;
        case MD_PITCH: out->pitch_off = (int16_t)clampi((int32_t)out->pitch_off + (d * 24 >> 15) * 256 + (((d * 24) & 32767) >> 7), -6144, 6144); break;
        case MD_SENDA: MODU(send_a, 100); break;
        case MD_SENDB: MODU(send_b, 100); break;
        case MD_WAVE: MODU(va_o1w, 100); MODU(va_o2w, 100); break;
        case MD_PW: MODU(va_o1pw, 100); MODU(va_o2pw, 100); break;
        case MD_O2PITCH: out->o2_off = (int16_t)clampi((int32_t)out->o2_off + (d * 24 >> 15) * 256 + (((d * 24) & 32767) >> 7), -6144, 6144); break;
        case MD_BAL: MODU(va_bal, 100); break;
        default: break;
        }
#undef MODU
    }
    out->gmul = (uint16_t)clampi(gm, 1, 65535);
}

/* ---- the shared effects' parameters as they are now: the project's values, replaced by the locks of the steps that played last, moved by the matrix */
enum { FX_DTIME, FX_DFB, FX_DTONE, FX_DRET, FX_RSIZE, FX_RDAMP, FX_RWID, FX_RRET, NFX };
static const char *const FX_NAME[NFX] = {"DLY TIME", "DLY FB", "DLY TONE", "DLY RET", "REV SIZE", "REV DAMP", "REV WID", "REV RET"};
static uint8_t fxv[NFX];                                             /* in use this block */
static uint8_t fx_own[NFX] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, fx_lk[NFX];      /* the track whose step locked it (0xFF: none) and the value */
static uint8_t *fx_par(uint32_t i)
{
    switch (i) {
    case FX_DTIME: return &P.dly_time; case FX_DFB: return &P.dly_fb; case FX_DTONE: return &P.dly_tone; case FX_DRET: return &P.dly_ret;
    case FX_RSIZE: return &P.rev_size; case FX_RDAMP: return &P.rev_damp; case FX_RWID: return &P.rev_width; default: return &P.rev_ret;
    }
}
static uint32_t fx_hi(uint32_t i) { return i == FX_DTIME ? 7u : 100u; }
static void fx_unlock(void) { uint32_t i; for (i = 0; i < NFX; i++) fx_own[i] = 0xFF; }
static void fx_update(void)                                          /* once a block */
{
    uint32_t i;
    for (i = 0; i < NFX; i++) fxv[i] = fx_own[i] != 0xFFu ? fx_lk[i] : *fx_par(i);
    if (!mo_any) return;
    for (i = 0; i < MOD_SLOTS; i++) {
        const mslot_t *q = &P.gmod[i];
        uint32_t t = q->trk < NT ? q->trk : mo_last, k = (uint32_t)q->dst - MD_FX;                     /* the destinations are in FX_ order */
        int32_t sv;
        if (!q->src || !q->amt || !MD_SHARED(q->dst)) continue;
        sv = q->src == MS_VEL ? mo_vel[t] : q->src == MS_RND ? mo_rnd[t] : mo_src[q->src % MS_N];
        fxv[k] = (uint8_t)clampi((int32_t)fxv[k] + ((sv * q->amt / 100 * (int32_t)fx_hi(k) + 16384) >> 15), 0, (int32_t)fx_hi(k));      /* TIME moves through its note values, so it stays in tempo */
    }
}
