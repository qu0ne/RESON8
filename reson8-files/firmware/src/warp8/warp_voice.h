/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 percussion voice: EXCITER + BODY -> CHARACTER (pitch env, drive, fold) -> OUTPUT.
 * Fixed point only (the FM-1 core has no FPU), built on AXIOM's integer toolkit (ax_dsp.h, ax_tables.h).
 * Envelopes and pitch are updated every 16 samples and interpolated per sample, as AXIOM does.
 * Signals are Q15 (+-32767) summed into int32 buffers. */
#ifndef WARP_VOICE_H
#define WARP_VOICE_H
#include <stdint.h>

#define WV_CHUNK 16u
#define WV_PARTIALS 5

enum { WV_EX_NOISE, WV_EX_CLICK, WV_EX_FMBURST, WV_EX_N };
enum { WV_BODY_SINE, WV_BODY_FM, WV_BODY_MODAL, WV_BODY_N };
extern const char *const WV_EX_NAME[WV_EX_N];
extern const char *const WV_BODY_NAME[WV_BODY_N];

typedef struct {
    /* EXCITER: the strike. Level 0 = no exciter. */
    uint8_t ex_type, ex_level, ex_decay, ex_color;   /* color: noise brightness / click and burst pitch */
    /* BODY: what rings. SINE, 2-op FM, or five resonant modes (harmonic -> membrane -> bar as SPREAD rises). */
    uint8_t body_mode, body_level, body_decay;
    uint8_t body_damp;                               /* MODAL: how much faster the upper modes die */
    uint8_t body_spread;                             /* MODAL: mode ratios. FM: modulator ratio */
    uint8_t body_fm;                                 /* FM: modulation index (0..100) */
    int8_t tune;                                     /* semitones, added to the triggered note */
    /* CHARACTER */
    uint8_t pe_amt, pe_time;                         /* pitch envelope: start this far above (0..100 = 0..60 semitones) */
    uint8_t drive, fold;                             /* soft clip, then triangle wavefolder */
    /* OUTPUT */
    uint8_t level;
    int8_t pan;                                      /* -50..50 */
    uint8_t send_a, send_b;                          /* effect sends (read by the mixer) */
    /* FILTER (0.7): off by default. Type 0 = off, 1 low-pass, 2 high-pass, 3 band-pass. */
    uint8_t flt_type, flt_cut, flt_res, flt_key;     /* key: how much the cutoff follows the note (0..100 %) */
    int8_t flt_env;                                  /* filter envelope amount, -100..100 */
    uint8_t flt_dec;                                 /* filter envelope decay */
    /* AMP ENVELOPE (0.7): off by default (then the body and exciter decays alone shape the sound). On: attack, hold, decay on top. */
    uint8_t aeg_on, aeg_att, aeg_hold, aeg_dec;
    /* ENGINE (0.7): 0 = the drum voice above, 1 = the virtual analog voice below (filter, character, output are shared) */
    uint8_t eng;
    /* VIRTUAL ANALOG: two oscillators that morph sine > triangle > saw > pulse, sub and noise, FM / sync / ring, an envelope with a type and a loop */
    uint8_t va_o1w, va_o1pw, va_o2w, va_o2pw;        /* wave 0..100 (morph), pulse width 0..100 (live on the pulse end) */
    int8_t va_o2semi, va_o2det;                      /* OSC 2 against OSC 1: semitones -48..48, detune -50..50 */
    uint8_t va_o2flags;                              /* VA_F_KEY: OSC 2 follows the keyboard; VA_F_SYNC; VA_F_RING; VA_F_NOISE (OSC 2 is noise) */
    uint8_t va_fm;                                   /* OSC 2 frequency-modulates OSC 1, 0..100 */
    uint8_t va_bal, va_sub, va_noise, va_level, va_sat, va_subw, va_ncol;   /* mixer: OSC balance, sub, noise, master, saturation, sub wave (0 sq 1 tri), noise colour */
    uint8_t va_phase, va_glide;                      /* 1 = every note starts at the same phase; glide 0..100 */
    uint8_t va_etype, va_loop, va_att, va_dec, va_sus, va_rel;   /* envelope: 0 ADSR, 1 AD, 2 AR; loop it while the note is held */
    /* RUNTIME ONLY (set by the modulation engine on the copy a sounding voice reads; zero in saved kits) */
    uint16_t gmul;                                   /* output gain multiplier, Q15 (0 = unity) */
    int16_t pitch_off;                               /* live pitch offset, 1/256 semitone */
    int16_t o2_off;                                  /* live OSC 2 pitch offset, 1/256 semitone */
} wv_params_t;
enum { VA_F_KEY = 1, VA_F_SYNC = 2, VA_F_RING = 4, VA_F_NOISE = 8 };
enum { VA_ENV_ADSR, VA_ENV_AD, VA_ENV_AR, VA_ENV_N };
extern const char *const VA_ENV_NAME[VA_ENV_N];

typedef struct {
    uint8_t active, np;
    uint32_t rng;
    int32_t pe_env, ex_env;                          /* Q30 */
    int32_t pe_coef, ex_coef;                        /* per-chunk multiplier, Q30 */
    int32_t b_env[WV_PARTIALS], b_coef[WV_PARTIALS];
    int32_t inc[WV_PARTIALS];                        /* current phase increments */
    uint32_t ph[WV_PARTIALS], mph, exph;
    uint16_t ratio_q8[WV_PARTIALS];
    uint16_t w_q15[WV_PARTIALS];                     /* mode weights */
    int32_t base_n8, vel_q15, pan_l, pan_r;
    int32_t ex_z, pe_amt8;
    int32_t gain[WV_PARTIALS], ex_gain;              /* current per-sample gains, Q15 */
    uint32_t exm;                                    /* exciter FM modulator phase */
    int32_t f_lp, f_bp;                              /* filter state */
    int32_t f_env, f_coef;                           /* filter envelope, Q30, and its per-chunk multiplier */
    int32_t a_env, a_coef, a_step;                   /* amp envelope Q30; decay multiplier; attack step per chunk */
    int32_t a_hold;                                  /* chunks of hold left */
    uint8_t a_stage;                                 /* 0 attack, 1 hold, 2 decay */
} wv_t;

/* ---- the virtual analog voice (4 of them: one for track 7, three for track 8 in the 6 DRUM + 2 VA template) ---- */
typedef struct {
    uint8_t active, stage, gate_on, note;
    uint32_t rng, ph1, ph2, phs;
    int32_t n8, tgt8;                                /* current and target pitch, 1/256 semitone (glide moves one to the other) */
    int32_t pe_env, pe_coef, pe_amt8;
    int32_t f_env, f_coef, f_lp, f_bp;
    int32_t env, a_step, c_dec, c_rel, sus30;
    int32_t gate_left, vel_q15, gain, nz;
    int32_t last_l, last_r, off_l, off_r;            /* the last output; on a retrigger, what is left of the jump from it (faded out over 64 samples) */
    uint8_t seam, fade;                              /* seam: the next sample is the first after a retrigger; fade: samples of the fade left */
} va_t;
void va_init(va_t *v, uint32_t seed);
/* gate_samples: how long the note is held before it releases. from8: the pitch to glide from (-1 = start on the note). */
void va_trigger(va_t *v, const wv_params_t *p, int note, int vel, uint32_t gate_samples, int32_t from8);
int va_render(va_t *v, const wv_params_t *p, int32_t *left, int32_t *right, unsigned n);
void va_release(va_t *v);
int32_t va_wave_at(unsigned wave, unsigned pw, uint32_t phase);      /* one sample of the morphing wave, for drawing it */

/* The filter and the amp envelope are OFF by default but set fully open: turning one on changes nothing until it is moved. */
void wv_open_defaults(wv_params_t *p);
void wv_init(wv_t *v, uint32_t seed);
void wv_trigger(wv_t *v, const wv_params_t *p, int note, int vel);
/* Add n samples (a multiple of WV_CHUNK) of the voice into left/right. Returns 0 once the voice has died away. */
void wv_hurry(wv_t *v);                                  /* its track was hit again: let the rest die away quickly */
int wv_render16(wv_t *v, const wv_params_t *p, int32_t *mono, int32_t *pan);      /* WV_CHUNK samples, mono, and the Q15 gain for each side: the mixer pans */
int wv_render(wv_t *v, const wv_params_t *p, int32_t *left, int32_t *right, unsigned n);

#endif
