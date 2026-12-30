/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 for the M-VAVE FM-1. Built on AXIOM's drivers, DSP toolkit, graphics and master bus (Stephen, GPL-3.0).
 * w8_core.c: the project, the voices and the sequencer driver, the audio render, the master bus, defaults, and the
 * operations the generator needs from the main loop. Everything the audio interrupt runs is integer. */

/* the portable WARP-8 modules: sequencer, percussion voice, sound and pattern generators */
#define W8_FW 1
#include "warp_seq.c"
#include "warp_voice.c"
#include "wv_gen.c"
#include "warp_gen.c"

#define NT 8u                                    /* tracks: kick snare hat perc bass lead texture fx */
#define CH 16u                                   /* samples per control chunk */
#define FS_HZ 44118u
enum { DM_TAPE, DM_PING, DM_DUAL, DM_N };
static const uint8_t DT_T[8] = {3, 4, 6, 8, 9, 12, 18, 24};                        /* delay times in 24 ppqn ticks */
static const char *const DT_NAME[8] = {"1/32", "1/16T", "1/16", "1/8T", "3/16", "1/8", "3/8", "1/4"};
static const char *const ROLE_NAME[NT] = {"KICK", "SNARE", "HAT", "PERC", "BASS", "LEAD", "TEXTURE", "FX"};
static const char *const ROLE_TAG[NT] = {"KD", "SN", "HT", "PC", "BS", "LD", "TX", "FX"};

#include "w8_mod_t.h"
#define NPAT 16u                                 /* patterns in a project */
#define SONG_N 32u                               /* song rows kept where 0.7.5 kept them; the other 32 are at the end (song_x) */
#define SONG_ROWS 64u                            /* rows in its song */
#define SROW(i) ((uint32_t)(i) < SONG_N ? P.song[(uint32_t)(i)] : P.song_x[((uint32_t)(i) - SONG_N) % (SONG_ROWS - SONG_N)])
/* ---- the project: the kit all its patterns play, with the tempo, key, song, arpeggiator, modulation and the bus.
 * The sixteen patterns live beside it (BANK); the flash holds both, packed (w8_store.c). */
typedef struct {
    uint32_t magic;
    wv_params_t kit[NT];
    uint8_t bpm, root, scale, style;
    wg_ctrl_t ctrl;
    uint32_t seed, kit_seed;
    uint8_t dly_mode, dly_time, dly_fb, dly_tone, dly_ret;
    uint8_t rev_size, rev_damp, rev_ret, rev_width, rev_mode;   /* mode: 0 HALL, 1 ROOM, 2 PLATE, 4 LO-FI (12-bit); 3 was GATED, until 0.7.4 */
    uint8_t comp, limit, master;
    uint8_t eq_f[4]; int8_t eq_g[4];                 /* the master EQ: four bands (low shelf, low-mid bell, high-mid bell, high shelf): knob 0..100, gain -15..+15 dB */
    uint8_t gen_what, gen_amt, gen_scope;
    uint8_t mc_att, mc_rel, mc_col, mc_mix, tmpl;          /* the master compressor: attack, release, tube colour, parallel mix; tmpl: the project template (TP_...) */
    lfo_t lfo[NLFO];                             /* 0.7: modulation. All zero = off. */
    genv_t genv[NGENV];
    mslot_t mod[MOD_SLOTS];
    /* since 0.8 (what is above keeps the order 0.7.5 saved it in: w8_store.c reads those projects) */
    uint8_t cur_pat;                             /* the pattern in hand, which is the one that plays */
    uint8_t song_on;                             /* 0 off (the one in hand loops), 1 the song plays and ends, 2 it plays round and round */
    uint8_t arp_mode, arp_time, arp_oct, arp_scale, arp_hold;
    uint8_t song[SONG_N][2];                     /* a row: pattern + 1 (0 = the song ends here), and how many times it plays */
    /* since 0.8.2 */
    mslot_t gmod[MOD_SLOTS];                     /* the GLOBAL matrix: the shared effects, the two EGs, the arpeggiator */
    uint8_t mpre;                                /* the mastering preset chosen last (FX > OUTPUT) */
    /* since 0.9 */
    char tname[NT][8];                           /* the tracks' own names (SAVE on SOUND > TRACK); empty: what the track is (KICK, BASS, MONO...) */
    uint8_t song_x[SONG_ROWS - SONG_N][2];       /* song rows 33 to 64 */
    uint8_t song_v2;                             /* 1: song_on has the three modes (before, 1 meant round and round) */
} proj_t;
#define PROJ_MAGIC 0x38505731u                   /* "1WP8" */
static proj_t P AX_POOL;
/* USB OUT 1-8 (GLO > SETUP): each track's own sound to the computer, dry; the effects bus is off then (the computer has them), headphones too */
static volatile uint8_t usb8;
static int32_t trk_blk[NT][128] AX_POOL;                 /* this block, per track, mono, after its level, before pan and sends */

static ws_pattern_t BANK[NPAT] AX_POOL;
static ws_pattern_t *volatile w8_pat = BANK;     /* the pattern that plays and that the pages edit: the audio interrupt changes it, on a bar */
#define PAT (*w8_pat)

/* ---- the project template: which engine each track has. Chosen once per project (GLO > TEMPLATE); there is no per-track switch.
 *   8 DRUM        every track is a drum engine
 *   6 DRUM + 2 VA tracks 1-6 are drums; track 7 is a monophonic virtual analog (basses); track 8 is one with three voices and the CHORD knob (pads)
 * kit[t].eng always follows the template: tmpl_eng() is the only place that decides it. */
enum { TP_8DRUM, TP_6DRUM_2VA, TP_N };
#define TRK_MONO 6u
#define TRK_POLY 7u
static const char *const TMPL_NAME[TP_N] = {"8 DRUM", "6D + 2VA"};
static const char *const TMPL_LONG[TP_N] = {"8 DRUM ENGINES", "6 DRUM + 2 VA"};
static uint32_t tmpl_eng_of(uint32_t tp, uint32_t t) { return tp == TP_6DRUM_2VA && t >= TRK_MONO; }
static uint32_t tmpl_eng(uint32_t t) { return tmpl_eng_of(P.tmpl, t); }
static uint32_t trk_chord(uint32_t t) { return tmpl_eng(t) && t == TRK_POLY; }                  /* does this track play chords? */
static uint32_t trk_role(uint32_t t) { return !tmpl_eng(t) ? t : t == TRK_MONO ? 4u : 6u; }     /* the sound and the part it gets: a VA track 7 is a bass, track 8 a texture */
static const char *trk_name(uint32_t t)
{
    if (P.tname[t % NT][0]) return P.tname[t % NT];
    return !tmpl_eng(t) ? ROLE_NAME[t % NT] : t == TRK_MONO ? "MONO" : "POLY";
}
static const char *trk_tag(uint32_t t)                   /* two letters: a name's first letter and its number if it ends in one (KICK 2: K2), else its first two */
{
    static char tg[NT][3];
    const char *n = P.tname[t % NT];
    uint32_t i = 0, last = 0;
    if (!n[0]) return !tmpl_eng(t) ? ROLE_TAG[t % NT] : t == TRK_MONO ? "MO" : "PO";
    while (n[i]) { if (n[i] != ' ') last = i; i++; }
    tg[t % NT][0] = n[0];
    tg[t % NT][1] = n[last] >= '0' && n[last] <= '9' && last ? n[last] : n[1] && n[1] != ' ' ? n[1] : 0;
    tg[t % NT][2] = 0;
    return tg[t % NT];
}
#include "w8_mod.c"

/* ---- what the main loop asks of the ISR */
static volatile struct {
    uint8_t run, ext, start_req, stop_req, evolve_req;
    uint8_t aud, aud_off;                        /* bit t: play / release track t now (keys, MIDI) */
    uint8_t aud_note[NT];                        /* the note an audition plays (0: the track's own) */
    uint8_t aud_vel[NT];                         /* and its velocity (0: the usual 110) */
    uint8_t aud_chord;                           /* and its chord type, on the chord track (used once) */
    uint8_t rec;                                 /* REC is armed: what the keys play is written into the steps */
    uint32_t ext_ticks;                          /* MIDI clocks (24 ppqn) waiting */
    uint8_t shed;                                /* the overload guard's level, 0 = not needed: each step allows one ringing voice fewer (voice_cap); no track is ever switched off */
} rq;

/* ---- run state, read by the UI */
static ws_t SEQ AX_POOL;
static wv_t V[NT][2] AX_POOL;
static wv_params_t w8_VP[NT][2] AX_POOL;                    /* each sounding voice keeps its own copy (parameter locks) */
static uint8_t w8_vsl[NT];
/* the overload guard works on voices, not tracks: past the cap, the quietest tails are faded out. A new hit always sounds. */
#define VTOTAL (NT * 2u + 4u)
#define SHED_MAX 13u                                 /* 5 voices are always left */
#define SHED_REV 10u                                 /* from this level the reverb stops too */
static uint16_t w8_vpk[VTOTAL];                      /* how loud each voice was in its last block (0xFFFF: it has just started) */
static uint32_t w8_lka, w8_lkb;                      /* voices whose SEND A / SEND B is locked by their step: theirs holds, the others follow the knob */
static uint32_t w8_vdie;                             /* the voices to fade out in the next chunk */
static uint32_t voice_cap(void) { return rq.shed ? 18u - rq.shed : VTOTAL; }
/* the virtual analog voices, in fixed groups: voice 0 belongs to track 7 (mono), voices 1-3 to track 8. Neither can take the other's. */
#define NVA 4u
static uint32_t va_first(uint32_t t) { return t == TRK_MONO ? 0u : 1u; }
static uint32_t va_end(uint32_t t) { return t == TRK_MONO ? 1u : NVA; }
static va_t VAV[NVA] AX_POOL;
static wv_params_t w8_VAP[NVA] AX_POOL;
static uint8_t w8_vaown[NVA], w8_vacur[NT];
static uint32_t w8_vaage[NVA], w8_vaclk;
static int32_t w8_valast[NT];                       /* the last pitch of each VA track, for glide (1/256 semitone) */
static volatile uint32_t fire_ms[NT];
static volatile uint8_t fire_note[NT];               /* the note it last played, for the keys' lights */
static volatile int32_t meter[NT];
static int16_t w8_scope[NT][128] AX_POOL;           /* the first ~46 ms of the last hit, for the oscilloscope: the mean of each 16 samples */
static uint16_t w8_scope_env[NT][128] AX_POOL;      /* and the loudest sample of each 16: noise shows as a band */
static int32_t w8_scope_mx[NT];
static volatile uint8_t w8_scope_n[NT], w8_scope_dec[NT];
static int32_t w8_scope_pk[NT];
static uint32_t tick_acc, tick_inc, dly_samples;

/* ===================================================================== the master bus */
#define DLY_N 22050u                             /* 0.5 s a side */
static int16_t dl_l[DLY_N] AX_POOL, dl_r[DLY_N] AX_POOL;
static uint32_t dw;
static int32_t dlp_l, dlp_r;
static const uint16_t RV_C[8] = {558, 594, 638, 678, 569, 605, 650, 689};   /* at half rate */
static const uint16_t RV_A[4] = {278, 220, 289, 232};
static int16_t rv_cb[558 + 594 + 638 + 678 + 569 + 605 + 650 + 689] AX_POOL;
static int16_t rv_ab[278 + 220 + 289 + 232] AX_POOL;
static int16_t *rv_c[8], *rv_a[4];
static uint16_t rv_ci[8], rv_ai[4];
static int32_t rv_lp[8], rv_ce[8], rv_ae[4];   /* the damping filter keeps 8 fractional bits; each store carries its rounding error to the next */
/* the master compressor: a variable-mu design in the manner of the tube mastering compressors (Fairchild 670, Manley Vari-Mu):
 * the ratio rises smoothly as the level does (about 2:1 near the threshold, 9:1 high up, no hard knee), two release speeds that
 * average (fast for transients, slow for sustained passages: program-dependent), then a tube-style stage that adds even
 * harmonics and rounds the peaks. COMP is the input drive: more of it lowers the threshold and raises the make-up. */
static int32_t mc_env;
static int32_t mc_gf = 1 << 22, mc_gs = 1 << 22, mc_gl = 1 << 22, mc_dcl, mc_dcr;     /* fast and slow gain, the gain in use (Q22), the tube's DC blockers */
static const uint8_t MC_ATT[6] = {0, 1, 2, 3, 4, 5};                                    /* attack: the shift of the per-chunk step (0.4 ms .. 12 ms) */
static const uint8_t MC_RELF[6] = {7, 8, 9, 10, 11, 12}, MC_RELS[6] = {10, 11, 12, 13, 14, 14};
static const char *const MC_ATT_NAME[6] = {"0.4MS", "0.7MS", "1.5MS", "3MS", "6MS", "12MS"};
static const char *const MC_REL_NAME[6] = {"50MS", "90MS", "190MS", "370MS", "740MS", "1.5S"};        /* the fast half; the slow half takes about eight times as long */
static uint32_t mc_thr_of(uint32_t comp) { return 30000u - comp * 270u; }
static uint32_t mc_out(uint32_t e, uint32_t thr)                        /* the level after the gain computer (both 0..65535) */
{
    uint32_t over;
    if (e > 65535u) e = 65535u;
    if (e <= thr) return e;
    over = e - thr;
    return e - over * over / (32768u + over);
}
static uint32_t rv_ph;
static int32_t rv_in, rv_ol, rv_or;
static uint32_t rv_idle;                              /* blocks without input or tail: past 100 the reverb rests */
static int32_t dl_rg, rv_rg;                          /* the two returns as they were at the end of the last block: they ramp */
#define RV_MODES 5u
static const char *const RV_MODE_NAME[RV_MODES] = {"HALL", "ROOM", "PLATE", "HALL", "LO-FI"};
#define RV_UI 4u
static const uint8_t RV_PICK[RV_UI] = {0, 1, 2, 4};  /* the modes on offer */
static const char *const RV_UI_NAME[RV_UI] = {"HALL", "ROOM", "PLATE", "LO-FI"};
static volatile int32_t m_peak, m_gr;            /* the output's peak and the compressor's reduction (HOME) */
static uint32_t dly_samples;
/* (x * m) >> 15 for a 24-bit x and a 15-bit m, without a 64-bit product (the chip has no wide multiply) */
static inline int32_t mul15w(int32_t x, int32_t m) { return (((x >> 8) * m) + ((((int32_t)(x & 255)) * m) >> 8)) >> 7; }
/* ---- the master EQ (after the Aphex 109's four bands): shelves and bells from the state-variable filter, mixed on top of the signal */
static const int16_t EQ_G[31] = {-210, -205, -199, -192, -184, -175, -165, -154, -142, -128, -112, -94, -75, -53, -28, 0, 31, 66, 106, 150, 199, 255, 317, 387, 466, 554, 652, 763, 888, 1027, 1184};   /* (gain - 1) x 256, -15 .. +15 dB */
static const uint8_t EQ_LO[4] = {40, 85, 147, 160}, EQ_HI[4] = {135, 180, 224, 240};   /* the filter index range of each band (20 Hz .. 19 kHz, log) */
static svf_t eq_s[4][2];
static int32_t eq_idx(uint32_t b) { return (int32_t)EQ_LO[b] + (int32_t)P.eq_f[b] * ((int32_t)EQ_HI[b] - (int32_t)EQ_LO[b]) / 100; }
static inline int32_t eq_band(svf_t *s, int32_t x, uint32_t b, int32_t f, int32_t q, int single, int32_t gm1)
{
    if (b == 0u || b == 3u) {                        /* shelves: a one-pole split, so the curve is smooth with no bump past the corner */
        int32_t lp = lp1(&s->lp, x, f * 2 > 32767 ? 32767 : f * 2);
        return b == 0u ? x + ((gm1 * lp) >> 8) : x + ((gm1 * (x - lp)) >> 8);
    } else {
        int32_t hp;
        svf_any(s, clampi(x, -65535, 65535), f, q, single, &hp);
        return x + ((gm1 * ((q * s->bp) >> 14)) >> 8);
    }
}
static void master_init(void)
{
    uint32_t k, o = 0;
    for (k = 0; k < 8u; k++) { rv_c[k] = &rv_cb[o]; o += RV_C[k]; }
    for (o = 0, k = 0; k < 4u; k++) { rv_a[k] = &rv_ab[o]; o += RV_A[k]; }
}
#define MR_MAX 128u                                  /* the longest block master_run takes */
/* TAPE: where the playback head is, in 1/256 sample. It drifts slowly (wow) and quivers (flutter), and it slides to a new TIME instead of jumping, so the pitch bends. */
static uint32_t tp_wow, tp_flut;
static int32_t tp_pos8;
static uint32_t dl_was;                              /* PING and DUAL: the time in the last block; a new one fades in over a block instead of jumping */
/* the delay's RETURN: square law, 70 is unity and 100 is +6 dB (it was the send's own steep curve, so the echoes sat 20 dB down at the usual settings) */
static int32_t dly_ret(uint32_t v) { return (int32_t)(v * v * 32767u / 4900u); }
static void fx_delay(int32_t *l, int32_t *r, const int32_t *sa, uint32_t n)
{
    int32_t fb = fxv[FX_DFB] * 320, tone = 9000 + fxv[FX_DTONE] * 237, rg = dl_rg * 256, rs = (dly_ret(fxv[FX_DRET]) - dl_rg) * 256 / (int32_t)n, zl = dlp_l, zr = dlp_r;
    uint32_t i, w = dw, dt = dly_samples, mode = P.dly_mode, rp, rq2;
    if (mode == DM_TAPE) {
        int32_t tgt = (int32_t)(dt > DLY_N - 120u ? DLY_N - 120u : dt) * 256, p0, dp;
        for (i = 0; i < n; i += 16u) {
            uint32_t k;
            if (!tp_pos8) tp_pos8 = tgt;
            p0 = tp_pos8 + (sin_fast(tp_wow) * 56 >> 7) + (sin_fast(tp_flut) * 5 >> 8);                    /* +-56 samples at 0.7 Hz, +-2.5 at 6.3 Hz: about +-10 cents */
            tp_wow += 16u * 68174u; tp_flut += 16u * 613567u;
            {   int32_t d = (tgt - tp_pos8) >> 7, lim = 16 * 80;                                       /* at most +-31 % of speed while it slides */
                if (!d) tp_pos8 = tgt; else tp_pos8 += clampi(d, -lim, lim); }
            dp = (tp_pos8 + (sin_fast(tp_wow) * 56 >> 7) + (sin_fast(tp_flut) * 5 >> 8) - p0) / 16;
            for (k = 0; k < 16u && i + k < n; k++) {
                uint32_t d = (uint32_t)p0 >> 8, f = (uint32_t)p0 & 255u, a = w >= d ? w - d : w + DLY_N - d, b = a ? a - 1u : DLY_N - 1u;
                int32_t x = dl_l[a], y = dl_l[b], m = x + (((y - x) * (int32_t)f) >> 8);
                p0 += dp;
                zl += ((m - zl) * tone) >> 15; m = zl;                                                      /* darker each pass */
                dl_l[w] = dl_r[w] = (int16_t)soft15(sa[i + k] + ((m * fb) >> 15));                          /* and rounded by the tape */
                if (++w >= DLY_N) w = 0;
                m = (m * (rg >> 8)) >> 15; rg += rs;
                l[i + k] += m; r[i + k] += m;
            }
        }
    } else {
        uint32_t dr = mode == DM_DUAL ? dt * 3u / 4u : dt;                                                  /* DUAL: the right side runs at 3/4 of the time, so the two drift in and out of step */
        uint32_t od = dl_was ? dl_was : dt, dr0 = mode == DM_DUAL ? od * 3u / 4u : od, ra = w >= od ? w - od : w + DLY_N - od, rb = w >= dr0 ? w - dr0 : w + DLY_N - dr0;
        int32_t xf = od != dt ? 0 : -1;
        rp = w >= dt ? w - dt : w + DLY_N - dt;
        rq2 = w >= dr ? w - dr : w + DLY_N - dr;
        for (i = 0; i < n; i++) {
            int32_t yl = dl_l[rp], yr = dl_r[rq2], in = sa[i];
            if (xf >= 0) {
                xf = (int32_t)(i * 256u / n);
                yl = (yl * xf + dl_l[ra] * (256 - xf)) >> 8; yr = (yr * xf + dl_r[rb] * (256 - xf)) >> 8;
                if (++ra >= DLY_N) ra = 0;
                if (++rb >= DLY_N) rb = 0;
            }
            zl += ((yl - zl) * tone) >> 15; zr += ((yr - zr) * tone) >> 15;
            if (mode == DM_PING) {                                                                          /* in on the left, each side feeds the other */
                dl_l[w] = (int16_t)sat15(in + ((zr * fb) >> 15));
                dl_r[w] = (int16_t)sat15((zl * fb) >> 15);
            } else {
                dl_l[w] = (int16_t)sat15(in + ((zl * fb) >> 15));
                dl_r[w] = (int16_t)sat15(in + ((zr * fb) >> 15));
            }
            if (++w >= DLY_N) w = 0;
            if (++rp >= DLY_N) rp = 0;
            if (++rq2 >= DLY_N) rq2 = 0;
            l[i] += (yl * (rg >> 8)) >> 15;
            r[i] += (yr * (rg >> 8)) >> 15;
            rg += rs;
        }
        tp_pos8 = 0; dl_was = dt;
    }
    dw = w; dlp_l = zl; dlp_r = zr; dl_rg = dly_ret(fxv[FX_DRET]);
}
/* reverb: 4 combs and 2 all-passes a side, at half the sample rate (the sample between interpolates). One comb at a time over the block. */
static void fx_reverb(int32_t *l, int32_t *r, const int32_t *sb, uint32_t n)
{
    int32_t in[MR_MAX / 2u], out[2][MR_MAX / 2u];
    int32_t rret = AX_LVL[fxv[FX_RRET]], sz = fxv[FX_RSIZE], cfb = 26000 + sz * 62, damp = 4000 + (100 - fxv[FX_RDAMP]) * 250, wid = (int32_t)fxv[FX_RWID] * 1024 / 200, any = 0, rg, rs;
    uint32_t i, k, h = n / 2u, rmode = P.rev_mode < RV_MODES ? P.rev_mode : 0u;
    if (rmode == 1u) { cfb = 20000 + sz * 50; damp += 1500; }                       /* ROOM: shorter, a little brighter */
    else if (rmode == 2u) { cfb = 27000 + sz * 55; damp += 3500; }                  /* PLATE: bright and dense */
    else if (rmode == 4u) damp -= 1500;                                                     /* LO-FI: darker, and quantised below */
    if (damp > 30000) damp = 30000;
    for (i = 0; i < h; i++) { in[i] = ((sb[2u * i] + (i ? sb[2u * i - 1u] : rv_in)) >> 3) * 256; any |= in[i]; out[0][i] = out[1][i] = 0; }
    rv_in = sb[n - 1u];
    if (any) rv_idle = 0;
    else if (rv_idle > 100u) { rv_ol = rv_or = 0; rv_rg = rret; return; }           /* nothing sent and the tail is over */
    rg = rv_rg * 256; rs = (rret - rv_rg) * 256 / (int32_t)h; rv_rg = rret; any = 0;
    for (k = 0; k < 8u; k++) {
        int16_t *b = rv_c[k];
        int32_t *o = out[k >> 2], lp = rv_lp[k], ce = rv_ce[k];
        uint32_t ci = rv_ci[k], len = RV_C[k];
        for (i = 0; i < h; i++) {
            int32_t y = b[ci], v, q;
            lp += mul15w(y * 256 - lp, damp);                                                /* y and the filter in x256 */
            v = in[i] + mul15w(lp, cfb) + ce;
            q = sat15((v + 128) >> 8);
            ce = clampi(v - q * 256, -4096, 4096);
            b[ci] = (int16_t)q;
            if (++ci >= len) ci = 0;
            o[i] += y;
        }
        rv_lp[k] = lp; rv_ce[k] = ce; rv_ci[k] = (uint16_t)ci;
    }
    for (k = 0; k < 4u; k++) {
        int16_t *b = rv_a[k];
        int32_t *x = out[k >> 1], ae = rv_ae[k];
        uint32_t ai = rv_ai[k], len = RV_A[k];
        for (i = 0; i < h; i++) {
            int32_t y = b[ai], v = x[i], w = v * 256 + y * 128 + ae, q = sat15((w + 128) >> 8);
            ae = w - q * 256;
            b[ai] = (int16_t)q;
            x[i] = y - v;
            if (++ai >= len) ai = 0;
        }
        rv_ae[k] = ae; rv_ai[k] = (uint16_t)ai;
    }
    for (i = 0; i < h; i++) {
        int32_t ol = out[0][i], or_ = out[1][i], a, m;
        any |= (ol > 24) | (ol < -24) | (or_ > 24) | (or_ < -24);
        if (rmode == 4u) { ol &= ~7; or_ &= ~7; }    /* 12-bit */
        a = ((ol - or_) * wid) >> 10;                /* width */
        m = (ol + or_) >> 1;
        ol = (((m + a) >> 2) * (rg >> 8)) >> 13;
        or_ = (((m - a) >> 2) * (rg >> 8)) >> 13;
        rg += rs;
        l[2u * i] += (rv_ol + ol) >> 1; r[2u * i] += (rv_or + or_) >> 1;
        l[2u * i + 1u] += ol; r[2u * i + 1u] += or_;
        rv_ol = ol; rv_or = or_;
    }
    if (any) rv_idle = 0; else rv_idle++;
}
static void fx_eq(int32_t *x, uint32_t side, uint32_t n)
{
    uint32_t b, i;
    for (b = 0; b < 4u; b++) {
        int32_t g = clampi(P.eq_g[b], -15, 15), f, gm;
        svf_t s;
        if (!g) continue;
        f = (int32_t)AX_SVF_F[clampi(eq_idx(b), 0, 255)]; gm = EQ_G[g + 15];
        s = eq_s[b][side];
        {   int one = svf_single_ok(f, 7500);
            for (i = 0; i < n; i++) x[i] = eq_band(&s, x[i], b, f, 7500, one, gm); }
        eq_s[b][side] = s;
    }
}
/* the tube: even harmonics, then rounded peaks */
static void fx_tube(int32_t *x, int32_t *dc, uint32_t n)
{
    int32_t z = *dc, colk = (int32_t)P.mc_col * 10 + 1;
    uint32_t i;
    for (i = 0; i < n; i++) {
        int32_t c = x[i], h = c >> 1, y = c + (((h * h) >> 14) * colk >> 11);
        z += (y - z) >> 11;
        y -= z;
        x[i] = y + (((soft15(clampi(y >> 1, -32767, 32767)) * 2 - y) * colk) >> 10);
    }
    *dc = z;
}
static void fx_out(int32_t *x, uint32_t n)             /* the master level, the limiter and the ceiling */
{
    int32_t mlev = AX_LVL[P.master];
    uint32_t i;
    if (P.limit) for (i = 0; i < n; i++) { int32_t v = (clampi(x[i], -65535, 65535) * mlev) >> 15; x[i] = soft15(v * 3 / 4); }
    else for (i = 0; i < n; i++) x[i] = sat15((clampi(x[i], -65535, 65535) * mlev) >> 15);
}
static void master_run(int32_t *l, int32_t *r, const int32_t *sa, const int32_t *sb, uint32_t n)      /* n: a multiple of 16, at most MR_MAX */
{
    if (usb8) {                                  /* 1-8 out: no effects; the level and the limiter stay, for the headphones */
        uint32_t i;
        int32_t mx = m_peak;
        fx_update();
        for (i = 0; i < n; i += 4u) { int32_t pk = iabs(l[i]) > iabs(r[i]) ? iabs(l[i]) : iabs(r[i]); if (pk > mx) mx = pk; }
        m_peak = mx; m_gr = 0;
        fx_out(l, n); fx_out(r, n);
        return;
    }
    uint32_t i, j, thr = mc_thr_of(P.comp), relf = MC_RELF[P.mc_rel % 6u], rels = MC_RELS[P.mc_rel % 6u], att = MC_ATT[P.mc_att % 6u];
    int32_t mk = 0, mixw = (int32_t)P.mc_mix * 128 / 100;
    fx_update();
    dly_samples = (uint32_t)DT_T[fxv[FX_DTIME] & 7u] * (FS_HZ * 60u / 24u) / (P.bpm < 40u ? 40u : P.bpm);
    if (dly_samples >= DLY_N - 1u) dly_samples = DLY_N - 1u;
    fx_delay(l, r, sa, n);
    if (rq.shed < SHED_REV) fx_reverb(l, r, sb, n);
    fx_eq(l, 0, n); fx_eq(r, 1, n);
    if (P.comp) { uint32_t o = mc_out(32767u, thr); mk = o ? (int32_t)(29000u * 256u / o) - 256 : 0; if (mk < 0) mk = 0; if (mk > 768) mk = 768; }   /* make-up: a full-scale peak comes out near 0.9 */
    for (j = 0; j < n; j += 16u) {
        int32_t *L = l + j, *R = r + j, env = mc_env, mx = m_peak, g15 = 32767, gt, d, gn, g, gstep;
        uint32_t e;
        /* the detector, every 4th sample; the gain is worked out from the first of them and ramps over the chunk */
        for (i = 0; i < 16u; i += 4u) {
            int32_t pk = iabs(L[i]) > iabs(R[i]) ? iabs(L[i]) : iabs(R[i]);
            env = pk > env ? env + ((pk - env) >> 1) : env - (env >> 9);
            if (pk > mx) mx = pk;
            if (!i) mc_env = env;
        }
        e = (uint32_t)mc_env; mc_env = env; m_peak = mx;
        if (P.comp && e > thr) g15 = (int32_t)((mc_out(e, thr) << 15) / e);
        gt = g15 << 7;
        d = gt - mc_gf; mc_gf += d < 0 ? d >> att : d >> relf;     /* down at the attack speed, up at the release speed */
        d = gt - mc_gs; mc_gs += d < 0 ? d >> att : d >> rels;
        gn = (mc_gf >> 1) + (mc_gs >> 1);
        m_gr = 32767 - (gn >> 7);
        g = mc_gl; gstep = (gn - mc_gl) >> 4;
        mc_gl = gn;
        for (i = 0; i < 16u; i++, g += gstep) {
            int32_t xl = clampi(L[i], -65535, 65535), xr = clampi(R[i], -65535, 65535), gq = g >> 7;
            int32_t cl = (xl * gq) >> 15, cr = (xr * gq) >> 15;
            if (P.comp) {
                cl = clampi(cl + ((cl * mk) >> 8), -65535, 65535); cr = clampi(cr + ((cr * mk) >> 8), -65535, 65535);
                if (mixw < 128) { cl = xl + (((cl - xl) * mixw) >> 7); cr = xr + (((cr - xr) * mixw) >> 7); }
            }
            L[i] = cl; R[i] = cr;
        }
    }
    if (P.mc_col) { fx_tube(l, &mc_dcl, n); fx_tube(r, &mc_dcr, n); }
    fx_out(l, n); fx_out(r, n);
}


/* ===================================================================== voices and the sequencer driver */
static const uint8_t AUD_NOTE[NT] = {36, 40, 42, 50, 36, 60, 48, 64};
static uint32_t aud_base(uint32_t t) { return AUD_NOTE[trk_role(t)] + (t >= 4u ? P.root : 0u); }      /* the track's own note */
/* parameter locks: id 1.. -> a field of the voice; the value is stored 0..127 across the field's range */
typedef struct { uint8_t off; int8_t lo, hi; } lockdef_t;
#define LK(f, lo, hi) { (uint8_t)__builtin_offsetof(wv_params_t, f), lo, hi }
static const lockdef_t LOCKS[] = {
    LK(ex_level, 0, 100), LK(ex_decay, 0, 100), LK(ex_color, 0, 100), LK(body_level, 0, 100), LK(body_decay, 0, 100),
    LK(body_damp, 0, 100), LK(body_spread, 0, 100), LK(body_fm, 0, 100), LK(tune, -64, 63), LK(pe_amt, 0, 100),
    LK(pe_time, 0, 100), LK(drive, 0, 100), LK(fold, 0, 100), LK(level, 0, 100), LK(pan, -50, 50),
    LK(send_a, 0, 100), LK(send_b, 0, 100), LK(flt_cut, 0, 100), LK(flt_res, 0, 100), LK(flt_key, 0, 100),
    LK(flt_env, -100, 100), LK(flt_dec, 0, 100),
    LK(va_o1w, 0, 100), LK(va_o1pw, 0, 100), LK(va_o2w, 0, 100), LK(va_o2pw, 0, 100), LK(va_o2semi, -48, 48), LK(va_o2det, -50, 50),
    LK(va_fm, 0, 100), LK(va_bal, 0, 100), LK(va_sub, 0, 100), LK(va_noise, 0, 100), LK(va_sat, 0, 100), LK(va_att, 0, 100),
    LK(va_dec, 0, 100), LK(va_sus, 0, 100), LK(va_rel, 0, 100), LK(va_glide, 0, 100)
};
#define NLOCKDEF ((uint32_t)(sizeof LOCKS / sizeof LOCKS[0]))
static const uint8_t LOCK_SGN[] = {0,0,0,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,0,0,1,0, 0,0,0,0,1,1,0,0,0,0,0,0,0,0,0,0};   /* signed fields */
static void w8_lock_apply(wv_params_t *p, uint32_t id, uint32_t v)
{
    const lockdef_t *d;
    int32_t x;
    if (id < 1u || id > NLOCKDEF) return;
    d = &LOCKS[id - 1u];
    x = d->lo + ((int32_t)v * (d->hi - d->lo) + 63) / 127;
    if (LOCK_SGN[id - 1u]) ((int8_t *)p)[d->off] = (int8_t)x; else ((uint8_t *)p)[d->off] = (uint8_t)x;
}
/* ids after the sound's own: the shared effects (FX_..., w8_mod.c). Such a lock holds from its step until that track plays its next one. */
#define NLOCKALL (NLOCKDEF + NFX)
static uint32_t fx_lock_id(const void *f) { uint32_t i; for (i = 0; i < NFX; i++) if (f == (const void *)fx_par(i)) return NLOCKDEF + 1u + i; return 0; }
static void fx_locks(uint32_t t, const ws_event_t *e)
{
    uint32_t i, q;
    for (i = 0; i < NFX; i++) if (fx_own[i] == t) fx_own[i] = 0xFF;
    for (q = 0; q < WS_NLOCK; q++)
        if (e->lp[q] > NLOCKDEF && e->lp[q] <= NLOCKALL) { i = e->lp[q] - NLOCKDEF - 1u; fx_lk[i] = (uint8_t)(((uint32_t)e->lv[q] * fx_hi(i) + 63u) / 127u); fx_own[i] = (uint8_t)t; }
}
/* the other way: which lock id a pointer into a kit is, and the stored value for it */
static uint32_t w8_lock_id(const wv_params_t *kit, const void *field)
{
    uint32_t i, off = (uint32_t)((const uint8_t *)field - (const uint8_t *)kit);
    for (i = 0; i < NLOCKDEF; i++) if (LOCKS[i].off == off) return i + 1u;
    return 0;
}
static uint32_t w8_lock_val(const wv_params_t *kit, uint32_t id)
{
    const lockdef_t *d = &LOCKS[id - 1u];
    int32_t x = LOCK_SGN[id - 1u] ? ((const int8_t *)kit)[d->off] : ((const uint8_t *)kit)[d->off];
    return (uint32_t)clampi(((x - d->lo) * 127 + (d->hi - d->lo) / 2) / (d->hi - d->lo), 0, 127);
}
static void w8_lock_restore(wv_params_t *kit, const wv_params_t *snap, uint32_t id)
{
    const lockdef_t *d = &LOCKS[id - 1u];
    ((uint8_t *)kit)[d->off] = ((const uint8_t *)snap)[d->off];
}
/* write a lock into a step (allocating a lock slot if the step has none); value 0..127 */
static void w8_lock_put(uint32_t t, uint32_t step, uint32_t id, uint32_t v)
{
    ws_track_t *k = &PAT.t[t];
    ws_step_t *s = &k->step[step & 63u];
    ws_lock_t *l;
    uint32_t i, q;
    if (!s->vel) return;
    if (!s->lock || s->lock >= WS_LOCKS) {
        for (i = 1; i < WS_LOCKS; i++) if (!k->lock[i].p[0]) break;
        if (i >= WS_LOCKS) return;
        memset(&k->lock[i], 0, sizeof k->lock[i]);
        s->lock = (uint8_t)i;
    }
    l = &k->lock[s->lock];
    for (q = 0; q < WS_NLOCK; q++) if (l->p[q] == id) { l->v[q] = (uint8_t)v; return; }
    for (q = 0; q < WS_NLOCK; q++) if (!l->p[q]) { l->p[q] = (uint8_t)id; l->v[q] = (uint8_t)v; return; }
    l->p[WS_NLOCK - 1u] = (uint8_t)id; l->v[WS_NLOCK - 1u] = (uint8_t)v;     /* full: the last slot takes the newest */
}
/* the step that sounded last on each track, for the recorder */
static volatile uint8_t w8_hit_step[NT];
static volatile uint32_t w8_hit_n[NT];
#define CHORDS 9
static void send_locks(uint32_t s, const ws_event_t *e)
{
    uint32_t q, a = 0, b = 0;
    if (e) for (q = 0; q < WS_NLOCK; q++) { a |= e->lp[q] == 16u; b |= e->lp[q] == 17u; }        /* the ids of send_a and send_b in LOCKS */
    w8_lka = (w8_lka & ~(1u << s)) | a << s; w8_lkb = (w8_lkb & ~(1u << s)) | b << s;
}
static uint32_t aud_gate;                             /* how long a played note is held, in samples (0: half a second); the arpeggiator sets it */
static void w8_voice_hit(uint32_t t, int32_t note, int32_t vel, const ws_event_t *e)
{
    uint32_t s = w8_vsl[t] ^= 1u, k;
    if (P.kit[t].eng) {                              /* a virtual analog track: a new hit lets go of the track's earlier notes, then takes voices from its own group */
        /* scale degrees above the note, three voices at most: the four-note chords leave out the fifth */
        static const int8_t CH_DEG[CHORDS][2] = {{0,0},{2,4},{2,6},{1,4},{3,4},{4,7},{2,8},{2,5},{7,0}};
        uint32_t j, n = 1, c = 0, gate = 22050u, v0 = va_first(t), v1 = va_end(t);
        int32_t notes[3];
        notes[0] = note;
        if (trk_chord(t)) {
            c = e ? e->chord : rq.aud_chord;
            if (!e) rq.aud_chord = 0;
        }
        if (c && c < CHORDS)
            for (j = 0; j < 2u; j++)
                if (CH_DEG[c][j]) notes[n++] = wg_scale_step(P.root, P.scale, note, CH_DEG[c][j]);
        if (!e && aud_gate) gate = aud_gate;
        if (e) {
            if (tick_inc) gate = ((e->gate_ticks > 4000u ? 4000u : e->gate_ticks) * (CH * 65536u)) / tick_inc;
        }
        for (j = v0; j < v1; j++) if (VAV[j].active) va_release(&VAV[j]);
        for (k = 0; k < n && k < v1 - v0; k++) {
            uint32_t pick = v0, oldest = 0xFFFFFFFFu, q;
            for (q = v0; q < v1; q++) {              /* a free voice, else the oldest fading one (a note of this same chord is held, so it is never taken) */
                if (!VAV[q].active) { pick = q; break; }
                if (!VAV[q].gate_on && w8_vaage[q] < oldest) { oldest = w8_vaage[q]; pick = q; }
            }
            w8_VAP[pick] = P.kit[t];
            if (e) for (q = 0; q < WS_NLOCK; q++) if (e->lp[q]) w8_lock_apply(&w8_VAP[pick], e->lp[q], e->lv[q]);
            mod_trig(&w8_VAP[pick], t);
            w8_vaown[pick] = (uint8_t)t;
            w8_vaage[pick] = ++w8_vaclk;
            w8_vpk[NT * 2u + pick] = 0xFFFFu; w8_vdie &= ~(1u << (NT * 2u + pick)); send_locks(NT * 2u + pick, e);
            va_trigger(&VAV[pick], &w8_VAP[pick], (int)notes[k], vel, gate, w8_valast[t]);
            if (k == 0) w8_vacur[t] = (uint8_t)pick;                     /* the scope follows the root */
        }
        w8_valast[t] = (int32_t)VAV[w8_vacur[t]].tgt8;
        mod_hit(t, vel);
        if (e) { w8_hit_step[t] = e->step; w8_hit_n[t]++; }
        w8_scope_n[t] = 0; w8_scope_dec[t] = 0; w8_scope_pk[t] = 0; w8_scope_mx[t] = 0;
        fire_ms[t] = fm1_ms; fire_note[t] = (uint8_t)note;
        return;
    }
    if (V[t][s ^ 1u].active) wv_hurry(&V[t][s ^ 1u]);
    w8_VP[t][s] = P.kit[t];
    if (e)
        for (k = 0; k < WS_NLOCK; k++)
            if (e->lp[k]) w8_lock_apply(&w8_VP[t][s], e->lp[k], e->lv[k]);
    mod_trig(&w8_VP[t][s], t);
    wv_trigger(&V[t][s], &w8_VP[t][s], note, vel);
    w8_vpk[t * 2u + s] = 0xFFFFu; w8_vdie &= ~(1u << (t * 2u + s)); send_locks(t * 2u + s, e);
    mod_hit(t, vel);
    if (e) { w8_hit_step[t] = e->step; w8_hit_n[t]++; }
    w8_scope_n[t] = 0;
    w8_scope_dec[t] = 0;
    w8_scope_pk[t] = 0;
    w8_scope_mx[t] = 0;
    fire_ms[t] = fm1_ms; fire_note[t] = (uint8_t)note;
}
static void w8_event(void *ctx, const ws_event_t *e)
{
    (void)ctx;
    fx_locks(e->track, e);
    w8_voice_hit(e->track, e->note, e->vel, e);
}
/* the sequencer's own destinations in the matrix, asked for each step as the playhead reaches it. RATCHET moves only the steps that have one. */
static void seq_mod(void *ctx, unsigned t, ws_smod_t *m)
{
    uint32_t i;
    int had = m->hits > 1;
    (void)ctx;
    if (!mo_any) return;
    for (i = 0; i < MOD_SLOTS; i++) {
        const mslot_t *s = &P.mod[i];
        int32_t d;
        if (!MD_ISSEQ(s->dst) || !s->src || !s->amt || (s->trk != 8u && s->trk != t)) continue;
        d = (s->src == MS_VEL ? mo_vel[t] : s->src == MS_RND ? mo_rnd[t] : mo_src[s->src % MS_N]) * s->amt / 100;
        switch (s->dst) {
        case MD_RATCH: if (had) m->hits += (d * 7 + (d < 0 ? -16384 : 16384)) / 32768; break;
        case MD_CHANCE: m->prob += (d * 100) >> 15; break;
        case MD_SVEL: m->vel += (d * 127) >> 15; break;
        default: m->gate += (d * 200) >> 15; break;
        }
    }
    m->hits = clampi(m->hits, 1, 8); m->prob = clampi(m->prob, 0, 100); m->vel = clampi(m->vel, 1, 127); m->gate = clampi(m->gate, 1, 200);
}
static void seq_start(void) { ws_start(&SEQ, &PAT, w8_event, 0); SEQ.mod = seq_mod; }
static void seq_restart(void)
{
    uint32_t t;
    seq_start();
    fx_unlock();
    tick_acc = 0;
    for (t = 0; t < NT; t++) {
        V[t][0].active = 0; V[t][1].active = 0;
        w8_valast[t] = -1;
    }
    { uint32_t j; for (j = 0; j < NVA; j++) VAV[j].active = 0; }
}
/* ---- the patterns and the song. A change waits for the bar line, and the new pattern starts from its first step there; the sounds still ringing ring on. */
#define BAR_TICKS (WS_PPQN * 4u)
static volatile uint8_t pat_req = 0xFF;              /* the pattern waiting for the bar line */
static volatile uint8_t song_row, song_from;         /* the row that plays; the row PLAY starts at */
static uint32_t song_bar;                            /* bars played since it began */
static uint32_t pat_used(const ws_pattern_t *p)      /* has it a step? */
{
    uint32_t t, s;
    for (t = 0; t < NT; t++) for (s = 0; s < p->t[t].len; s++) if (p->t[t].step[s].vel) return 1;
    return 0;
}
static uint32_t pat_bars(const ws_pattern_t *p)      /* once through: its longest track that plays, in whole bars */
{
    uint32_t t, s, n = 0;
    for (t = 0; t < NT; t++) {
        const ws_track_t *k = &p->t[t];
        uint32_t l = k->len * (uint32_t)WS_DIV_TICKS[k->div % WS_DIVS];
        if (l <= n) continue;
        for (s = 0; s < k->len; s++) if (k->step[s].vel) { n = l; break; }
    }
    return n ? (n + BAR_TICKS - 1u) / BAR_TICKS : 1u;
}
static void pat_blank(ws_pattern_t *p)
{
    uint32_t t, s;
    ws_pattern_init(p);
    wg_setup_tracks(p);
    for (t = 0; t < NT; t++) for (s = 0; s < WS_STEPS; s++) p->t[t].step[s].note = 0;
}
static void pat_point(uint32_t n)                    /* to pattern n */
{
    uint32_t t;
    (void)t;
    w8_pat = &BANK[n % NPAT];                        /* with its own mutes and solos */
    P.cur_pat = (uint8_t)(n % NPAT);
}
static volatile uint8_t mute_tg, solo_tg;            /* mutes and solos asked for while playing: they change on the next 1 */
static void mutes_now(void)
{
    uint32_t t, m = mute_tg, s = solo_tg;
    mute_tg = 0; solo_tg = 0;
    for (t = 0; t < NT; t++) { if (m >> t & 1u) PAT.t[t].mute ^= 1u; if (s >> t & 1u) PAT.t[t].solo ^= 1u; }
}
static volatile uint8_t song_done;                    /* the song came to its end (ON END): the UI stops */
static int bar_line(void)                             /* 1: the song has ended, nothing more is played */
{
    uint32_t n = pat_req, r;
    mutes_now();
    if (n < NPAT) { pat_req = 0xFF; song_bar = 0; }
    else {
        if (!P.song_on || !SROW(0)[0] || ++song_bar < pat_bars(&PAT) * (SROW(song_row)[1] ? SROW(song_row)[1] : 1u)) return 0;
        r = song_row + 1u;
        if (r >= SONG_ROWS || !SROW(r)[0]) {
            if (P.song_on == 1u) { rq.run = 0; rq.stop_req = 1; song_done = 1; return 1; }     /* ON END: it stops after the last row */
            r = 0;
        }
        song_row = (uint8_t)r; song_bar = 0;
        n = SROW(r)[0] - 1u;
    }
    if (n == P.cur_pat) return 0;                    /* the same one again: it just goes on */
    pat_point(n);
    seq_start();
    fx_unlock();
    return 0;
}
/* a tap on a step that is on takes it away with everything it had; a new step starts clean */
static void step_wipe(ws_track_t *k, uint32_t s)
{
    uint32_t q, l = k->step[s].lock;
    if (l && l < WS_LOCKS) {
        for (q = 0; q < WS_STEPS; q++) if (q != s && k->step[q].lock == l) break;
        if (q == WS_STEPS) memset(&k->lock[l], 0, sizeof k->lock[l]);
    }
    memset(&k->step[s], 0, sizeof k->step[s]);
    k->step[s].prob = 100;
}
/* live recording: the note goes to the nearest step of the track. The sequencer looks half a step ahead, so that is always the step it took last;
 * if that one is still to sound it is dropped this once: the key was heard already. */
static volatile uint8_t rec_step[NT];
static volatile uint32_t rec_at[NT];
static void rec_note(uint32_t t, int32_t note, int32_t vel)
{
    ws_trk_run_t *r = &SEQ.r[t];
    ws_track_t *k = &PAT.t[t];
    uint32_t i, s = (r->idx + (k->len ? k->len : 1u) - 1u) % (k->len ? k->len : 1u);
    if (!r->abs_step) return;
    if (!k->step[s].vel) step_wipe(k, s);
    k->step[s].note = (uint8_t)note; k->step[s].vel = (uint8_t)vel;
    for (i = 0; i < WS_QCAP; i++) if (r->used[i] && r->q[i].step == s) { r->used[i] = 0; r->nq--; }
    rec_step[t] = (uint8_t)s; rec_at[t] = SEQ.now;
}
/* ---- the keys, played from the audio interrupt: it asks for them at the start of every block (2.9 ms), so a key sounds at once however long the screen takes
 * to draw, and a recorded one lands where it was played. The main loop keeps the table of what each key plays just now, and gets the key afterwards (ui_key). */
static volatile uint8_t live_trk[27], live_note[27];             /* the track + 1 (0: this key is the main loop's business), and the note (0: the track's own) */
#define LKQ 32u
static volatile struct { uint8_t key, trk, note; } lk_q[LKQ];    /* key | 0x80 down; trk + 1 when it was played here already */
static volatile uint8_t lk_w, lk_r;
static uint8_t lk_trk[27];                                       /* what each key held down has played */
static ws_pattern_t *rec_pat;
static volatile uint8_t key_note[NT];                            /* the note each track was played at from the keys last (0: none yet) */
static volatile uint32_t key_ms[NT];
static void live_key(uint32_t k, int down)
{
    uint32_t t = 0, n = 0;
    if (k >= 27u) return;
    if (down) {
        t = live_trk[k];
        if (t) {
            n = live_note[k] ? live_note[k] : aud_base(t - 1u);
            if (live_note[k]) { key_note[t - 1u] = (uint8_t)n; key_ms[t - 1u] = fm1_ms; }
            w8_voice_hit(t - 1u, (int32_t)n, 110, 0);
            if (rq.rec && rq.run) { rec_note(t - 1u, (int32_t)n, 110); rec_pat = w8_pat; }
        }
        lk_trk[k] = (uint8_t)t;
    } else {
        t = lk_trk[k]; lk_trk[k] = 0;
        if (t && rq.rec && rq.run && P.kit[t - 1u].eng && rec_pat == w8_pat && SEQ.now > rec_at[t - 1u]) {      /* a recorded note is as long as the key was held */
            ws_track_t *tk = &PAT.t[t - 1u];
            tk->step[rec_step[t - 1u] & 63u].gate = (uint8_t)clampi((int32_t)((SEQ.now - rec_at[t - 1u]) * 100u / WS_DIV_TICKS[tk->div % WS_DIVS]), 5, 200);
        }
    }
    if ((uint8_t)(lk_w - lk_r) < LKQ) { uint32_t w = lk_w % LKQ; lk_q[w].key = (uint8_t)(k | (down ? 0x80u : 0u)); lk_q[w].trk = (uint8_t)t; lk_q[w].note = (uint8_t)n; lk_w++; }
}
/* ---- MIDI notes on channels 1 to 8: each plays its own track, from the audio interrupt like the keys. A synth note is held until its note off;
 * the poly track takes a voice for each note (three at once), the mono track plays the newest. A drum track plays at C3 as it was made. */
#define MQN 64u
#define MIDI_GATE 1323000u                       /* thirty seconds: a held note waits for its note off */
static volatile struct { uint8_t t, note, vel; } mq_q[MQN];   /* vel 0: note off; t 0xFF: every note off */
static volatile uint8_t mq_w, mq_r;
static uint8_t mq_vnote[NVA];                    /* the MIDI note each synth voice plays (its own tune not added) */
static void midi_note_put(uint32_t t, uint32_t note, uint32_t vel)        /* the main loop's side */
{
    if ((uint8_t)(mq_w - mq_r) >= MQN) return;
    mq_q[mq_w % MQN].t = (uint8_t)t; mq_q[mq_w % MQN].note = (uint8_t)note; mq_q[mq_w % MQN].vel = (uint8_t)vel;
    mq_w++;
}
static void midi_va_on(uint32_t t, int32_t note, int32_t vel)
{
    uint32_t v0 = va_first(t), v1 = va_end(t), q, pick = v0, oldest = 0xFFFFFFFFu;
    if (v1 - v0 < 2u) { for (q = v0; q < v1; q++) if (VAV[q].active) va_release(&VAV[q]); }     /* mono: the newest note */
    else {
        for (q = v0; q < v1; q++) if (VAV[q].active && VAV[q].gate_on && mq_vnote[q] == (uint8_t)note) va_release(&VAV[q]);   /* the same note again */
        for (q = v0; q < v1; q++) { if (!VAV[q].active) { oldest = 0; pick = q; break; } if (!VAV[q].gate_on && w8_vaage[q] < oldest) { oldest = w8_vaage[q]; pick = q; } }
        if (oldest == 0xFFFFFFFFu) for (q = v0; q < v1; q++) if (w8_vaage[q] < oldest) { oldest = w8_vaage[q]; pick = q; }    /* all held: the oldest goes */
    }
    w8_VAP[pick] = P.kit[t];
    mod_trig(&w8_VAP[pick], t);
    w8_vaown[pick] = (uint8_t)t;
    w8_vaage[pick] = ++w8_vaclk;
    mq_vnote[pick] = (uint8_t)note;
    w8_vpk[NT * 2u + pick] = 0xFFFFu; w8_vdie &= ~(1u << (NT * 2u + pick)); send_locks(NT * 2u + pick, 0);
    va_trigger(&VAV[pick], &w8_VAP[pick], (int)note, vel, MIDI_GATE, w8_valast[t]);
    w8_vacur[t] = (uint8_t)pick;
    w8_valast[t] = (int32_t)VAV[pick].tgt8;
    mod_hit(t, vel);
    w8_scope_n[t] = 0; w8_scope_dec[t] = 0; w8_scope_pk[t] = 0; w8_scope_mx[t] = 0;
    fire_ms[t] = fm1_ms; fire_note[t] = (uint8_t)note;
}
static void midi_notes_run(void)                 /* the audio interrupt's side, at the start of a block */
{
    while (mq_r != mq_w) {
        uint32_t t = mq_q[mq_r % MQN].t, note = mq_q[mq_r % MQN].note, vel = mq_q[mq_r % MQN].vel, q;
        mq_r++;
        if (t == 0xFFu) { for (q = 0; q < NVA; q++) if (VAV[q].active) va_release(&VAV[q]); continue; }
        if (t >= NT) continue;
        if (P.kit[t].eng) {
            if (vel) midi_va_on(t, (int32_t)note, (int32_t)vel);
            else for (q = va_first(t); q < va_end(t); q++) if (VAV[q].active && VAV[q].gate_on && mq_vnote[q] == (uint8_t)note && w8_vaown[q] == t) va_release(&VAV[q]);
        } else if (vel) w8_voice_hit(t, clampi((int32_t)aud_base(t) + (int32_t)note - 60, 0, 127), (int32_t)vel, 0);
    }
}
/* ---- the arpeggiator: the keys held on the track in view, played one by one in time. The main loop writes the list that is not in use and then changes over. */
enum { AR_OFF, AR_UP, AR_DOWN, AR_UPDN, AR_DNUP, AR_PLAYED, AR_RANDOM, AR_N };
#define AR_TIMES 9
static const uint16_t AR_TICKS[AR_TIMES] = {WS_PPQN, WS_PPQN * 2 / 3, WS_PPQN / 2, WS_PPQN / 3, WS_PPQN / 4, WS_PPQN / 6, WS_PPQN / 8, WS_PPQN / 12, WS_PPQN / 16};
#define AR_KEYS 8u
static struct { uint8_t n, trk, note[AR_KEYS]; } ar_set[2];      /* in the order the keys went down */
static volatile uint8_t ar_cur, ar_reset;
static volatile uint8_t ar_at;                                   /* the place in the figure that sounded last, for the picture */
static uint32_t ar_pos, ar_clk;
static uint8_t ar_oct = 1;                                      /* the range in use (the matrix moves it) */
static uint32_t arp_span(uint32_t n, uint32_t mode)              /* steps until the figure repeats */
{
    uint32_t m = n * clampi(ar_oct, 1, 4);
    return (mode == AR_UPDN || mode == AR_DNUP) && m > 1u ? m * 2u - 2u : m;
}
static int32_t arp_note(const uint8_t *keys, uint32_t n, uint32_t mode, uint32_t i)
{
    uint8_t s[AR_KEYS];
    uint32_t a, b, m = n * (uint32_t)clampi(ar_oct, 1, 4);
    int32_t x;
    for (a = 0; a < n; a++) {                                    /* sorted, unless they play as pressed */
        for (b = a; mode != AR_PLAYED && b && s[b - 1u] > keys[a]; b--) s[b] = s[b - 1u];
        s[b] = keys[a];
    }
    if (mode == AR_UPDN || mode == AR_DNUP) { if (i >= m) i = m * 2u - 2u - i; }
    if (mode == AR_DOWN || mode == AR_DNUP) i = m - 1u - i;
    x = s[i % n] + 12 * (int32_t)(i / n);
    if (P.arp_scale) {                                           /* into the project's key: the nearest note of the scale, down first */
        wg_key_t k = {P.root, (uint8_t)(P.arp_scale - 1u)};
        if (!wg_in_scale(x, k)) x += wg_in_scale(x - 1, k) ? -1 : 1;
    }
    return clampi(x, 0, 127);
}
static void arp_tick(uint32_t now)
{
    int32_t ti = P.arp_time % AR_TIMES, gl = 60, note;
    uint32_t len, c = ar_cur, n = ar_set[c].n, span, t = ar_set[c].trk;
    ar_oct = P.arp_oct;
    if (mo_any) { ti = clampi(ti + gmod_sum(MD_ARPT) * (AR_TIMES - 1) / 100, 0, AR_TIMES - 1); ar_oct = (uint8_t)clampi(P.arp_oct + gmod_sum(MD_ARPR) * 3 / 100, 1, 4); gl = clampi(60 + gmod_sum(MD_ARPG), 5, 100); }
    len = AR_TICKS[ti];
    if (!P.arp_mode || !n || now % len || !tick_inc) return;
    if (ar_reset) { ar_reset = 0; ar_pos = 0; }
    span = arp_span(n, P.arp_mode);
    if (P.arp_mode == AR_RANDOM) ar_pos = mo_rand() % span;
    ar_pos %= span;
    note = arp_note(ar_set[c].note, n, P.arp_mode, ar_pos);
    ar_at = (uint8_t)ar_pos;
    ar_pos++;
    aud_gate = len * (uint32_t)gl / 100u * (CH * 65536u / 64u) / (tick_inc / 64u + 1u);
    w8_voice_hit(t, note, 110, 0);
    aud_gate = 0;
    if (rq.rec && rq.run) rec_note(t, note, 110);
}
static void seq_tick(void)
{
    if (SEQ.now && SEQ.now % BAR_TICKS == 0u && bar_line()) return;
    arp_tick(SEQ.now);
    ws_tick(&SEQ);
}
static void core_reset(void)
{
    uint32_t t;
    for (t = 0; t < NT; t++) {
        wv_init(&V[t][0], 0x1234u + t);
        wv_init(&V[t][1], 0x4321u + t);
        meter[t] = 0;
        fire_ms[t] = 0;
        w8_valast[t] = -1;
        w8_scope_n[t] = 0xFF;
    }
    for (t = 0; t < NVA; t++) va_init(&VAV[t], 0x777u + t * 31u);
    seq_restart();
}
/* the step a track is on now, for the UI */
static uint32_t step_now(uint32_t t)
{
    uint32_t len = PAT.t[t].len ? PAT.t[t].len : 1u, i = SEQ.r[t].idx;
    return (i + len - 1u) % len;
}

/* one voice's chunk into the mix and the two sends, the meter, the guard's loudness and the oscilloscope */
static void voice_mix(uint32_t t, uint32_t s, int32_t pk, int scope, const int32_t *m, int32_t gm)      /* m: the voice, gm: its gain to the middle, Q15 */
{
    uint32_t i;
    if (pk > meter[t]) meter[t] = pk;
    if (w8_vpk[s] != 0xFFFFu && pk > w8_vpk[s]) w8_vpk[s] = (uint16_t)(pk > 65534 ? 65534 : pk);
    if (scope && w8_scope_n[t] < 128u) {                           /* the mean and the peak of each 16 samples */
        int32_t sum = w8_scope_pk[t], mx = w8_scope_mx[t];
        for (i = 0; i < CH; i++) { int32_t v = (m[i] * gm) >> 15, a = iabs(v); sum += v; if (a > mx) mx = a; }
        w8_scope[t][w8_scope_n[t]] = (int16_t)clampi(sum >> 4, -32768, 32767);
        w8_scope_env[t][w8_scope_n[t]++] = (uint16_t)clampi(mx, 0, 65535);
        w8_scope_pk[t] = 0; w8_scope_mx[t] = 0;
    }
}
/* once a block: more voices sounding than the guard allows? Mark the quietest for a fade. A voice in its first block is never marked. */
static void voice_guard(void)
{
    uint32_t s, n = 0, cap = voice_cap();
    int on[VTOTAL];
    for (s = 0; s < VTOTAL; s++) { on[s] = s < NT * 2u ? V[s >> 1][s & 1u].active != 0 : VAV[s - NT * 2u].active != 0; n += on[s] != 0; }
    {   /* what nobody can hear costs as much as what they can: a drum tail 54 dB under the loudest voice is let go */
        uint32_t top = 0;
        for (s = 0; s < VTOTAL; s++) if (on[s] && w8_vpk[s] != 0xFFFFu && w8_vpk[s] > top) top = w8_vpk[s];
        for (s = 0; s < NT * 2u; s++) if (on[s] && w8_vpk[s] < top >> 9) { w8_vdie |= 1u << s; on[s] = 0; n--; }
    }
    while (n > cap) {
        uint32_t best = VTOTAL, lo = 0xFFFFu;
        for (s = 0; s < VTOTAL; s++) {
            uint32_t pk = w8_vpk[s];
            if (!on[s]) continue;
            if (s >= NT * 2u && VAV[s - NT * 2u].gate_on) pk += (65535u - pk) / 2u;      /* a held note outranks a tail: it may still be swelling */
            if (pk < lo) { lo = pk; best = s; }
        }
        if (best >= VTOTAL) break;
        w8_vdie |= 1u << best; on[best] = 0; n--;
    }
    for (s = 0; s < VTOTAL; s++) w8_vpk[s] = 0;
}

/* ===================================================================== the render: n = 128 samples, out Q16 */
static void ax_render(int32_t *outl, int32_t *outr, uint32_t n)
{
    static int32_t snd_a[128], snd_b[128];           /* the two sends, a block at a time (n is at most 128) */
    uint32_t c, i, t, s;
    int32_t tl[CH], tr[CH];
    for (i = 0; i < n; i++) outl[i] = outr[i] = snd_a[i] = snd_b[i] = 0;
    if (usb8) for (t = 0; t < NT; t++) for (i = 0; i < n; i++) trk_blk[t][i] = 0;
    if (rq.stop_req) {
        rq.stop_req = 0;
        fx_unlock();
        for (t = 0; t < NT; t++) { V[t][0].active = 0; V[t][1].active = 0; }
        for (s = 0; s < NVA; s++) va_release(&VAV[s]);
    }
    if (rq.start_req) {
        rq.start_req = 0;
        song_bar = 0;
        if (P.song_on && SROW(0)[0]) { song_row = song_from < SONG_ROWS && SROW(song_from)[0] ? song_from : 0u; pat_point(SROW(song_row)[0] - 1u); pat_req = 0xFF; }
        else if (pat_req < NPAT) { pat_point(pat_req); pat_req = 0xFF; }
        seq_restart();
    }
    rq.evolve_req = 0;
    midi_notes_run();
    {
        uint32_t a = rq.aud;
        if (a) {
            rq.aud = 0;
            rq.aud_off = 0;
            for (t = 0; t < NT; t++)
                if (a >> t & 1u) {
                    int32_t note = rq.aud_note[t] ? rq.aud_note[t] : (int32_t)aud_base(t), vel = rq.aud_vel[t] ? rq.aud_vel[t] : 110;
                    rq.aud_vel[t] = 0;
                    w8_voice_hit(t, note, vel, 0);
                    if (rq.rec && rq.run) rec_note(t, note, vel);
                }
        }
    }
    voice_guard();
    for (c = 0; c < n / CH; c++) {
        if (rq.run) {
            if (rq.ext) {
                if (c == 0u) {
                    uint32_t k = rq.ext_ticks;
                    rq.ext_ticks = 0;
                    while (k--)
                        for (i = 0; i < WS_PPQN / 24u; i++) seq_tick();   /* a MIDI clock is 40 of our ticks */
                }
            } else {
                tick_acc += tick_inc;
                while (tick_acc >= 65536u) {
                    tick_acc -= 65536u;
                    seq_tick();
                }
            }
        } else if (P.arp_mode && ar_set[ar_cur].n) {               /* stopped: the arpeggiator keeps its own time, from the first key */
            if (ar_reset) { ar_clk = 0; tick_acc = 65536u; }              /* the first key sounds at once */
            for (tick_acc += tick_inc; tick_acc >= 65536u; tick_acc -= 65536u) arp_tick(ar_clk++);
        }
        mod_chunk();
        for (s = 0; s < VTOTAL; s++) {                             /* the drum voices, two a track, then the virtual analog ones */
            uint32_t va = s >= NT * 2u, j = va ? s - NT * 2u : s & 1u;
            const wv_params_t *pp;
            wv_params_t mp;
            t = va ? w8_vaown[j] : s >> 1;
            if (va ? !VAV[j].active : !V[t][j].active) continue;
            pp = va ? &w8_VAP[j] : &w8_VP[t][j];
            mp.send_a = w8_lka >> s & 1u ? pp->send_a : P.kit[t].send_a;      /* the sends are live, unless the step locked them */
            mp.send_b = w8_lkb >> s & 1u ? pp->send_b : P.kit[t].send_b;
            if (mo_trk >> t & 1u) {                                /* the modulated copy of this voice's parameters */
                wv_params_t src = *pp;
                src.send_a = mp.send_a; src.send_b = mp.send_b;
                mod_apply(&src, &mp, t);
                pp = &mp;
            }
            {
                int32_t ga = AX_LVL[clampi(mp.send_a, 0, 100)], gb = AX_LVL[clampi(mp.send_b, 0, 100)];
                int32_t *ml = &outl[c * CH], *mr = &outr[c * CH], *sa = &snd_a[c * CH], *sb = &snd_b[c * CH], g[2], gm, pk = 0, die = (int32_t)(w8_vdie >> s & 1u);
                if (usb8) ga = gb = 0;                             /* dry: no sends */
                if (va) {
                    for (i = 0; i < CH; i++) tl[i] = tr[i] = 0;
                    va_render(&VAV[j], pp, tl, tr, CH);
                    if (die) for (i = 0; i < CH; i++) { tl[i] = tl[i] * (int32_t)(CH - 1u - i) / (int32_t)CH; tr[i] = tr[i] * (int32_t)(CH - 1u - i) / (int32_t)CH; }
                    WV_EACH(int32_t x = tl[i]; int32_t y = tr[i]; ml[i] += x; mr[i] += y; tl[i] = (x + y) >> 1)
                    if (ga | gb) WV_EACH(int32_t x = tl[i]; sa[i] += (x * ga) >> 15; sb[i] += (x * gb) >> 15)
                    gm = 32768;
                } else {                                           /* a drum voice comes mono: panned here, straight into the mix */
                    wv_render16(&V[t][j], pp, tl, g);
                    if (die) for (i = 0; i < CH; i++) tl[i] = tl[i] * (int32_t)(CH - 1u - i) / (int32_t)CH;
                    gm = (g[0] + g[1]) >> 1;
                    if (ga | gb) {                                 /* the sends take the same middle gain, in the same pass */
                        int32_t qa = (ga * gm) >> 15, qb = (gb * gm) >> 15;
                        WV_EACH(int32_t x = tl[i]; ml[i] += (x * g[0]) >> 15; mr[i] += (x * g[1]) >> 15; sa[i] += (x * qa) >> 15; sb[i] += (x * qb) >> 15)
                    } else WV_EACH(int32_t x = tl[i]; ml[i] += (x * g[0]) >> 15; mr[i] += (x * g[1]) >> 15)
                }
                if (die) {                                         /* the overload guard let this one go: out over one chunk, no click */
                    w8_vdie &= ~(1u << s);
                    if (va) VAV[j].active = 0; else V[t][j].active = 0;
                }
                if (usb8) { int32_t *o = &trk_blk[t][c * CH]; WV_EACH(o[i] += (tl[i] * gm) >> 15) }
                for (i = 0; i < CH; i += 4u) { int32_t q = iabs(tl[i]); if (q > pk) pk = q; }
                voice_mix(t, s, (pk * gm) >> 15, va ? w8_vacur[t] == j : w8_vsl[t] == j, tl, gm);
            }
        }
    }
    master_run(outl, outr, snd_a, snd_b, n);         /* the bus runs once, on the whole block */
    for (i = 0; i < n; i++) { outl[i] *= 2; outr[i] *= 2; }
}

/* ===================================================================== tempo-dependent rates (main loop) */
static void rates_update(void)
{
    mod_refresh();
    uint32_t bpm = P.bpm < 40u ? 40u : P.bpm;
    tick_inc = (bpm * 16777216u) / FS_HZ;                      /* ticks per chunk, Q16: bpm x 16 ticks a second */
}

/* ===================================================================== defaults */
static const int8_t KIT_PAN[NT] = {0, 6, 22, -18, -8, 14, -26, 30};
static const uint8_t KIT_SEND_A[NT] = {0, 0, 12, 20, 0, 25, 0, 30};
static const uint8_t KIT_SEND_B[NT] = {0, 20, 0, 10, 0, 18, 40, 30};
static void kit_stock(uint32_t t)
{
    if (tmpl_eng(t)) {                               /* the mono bass dry in the middle, the pad in the middle with some space */
        wvg_stock_va(&P.kit[t], trk_role(t));
        P.kit[t].pan = 0;
        P.kit[t].send_a = t == TRK_MONO ? 0 : 20;
        P.kit[t].send_b = t == TRK_MONO ? 0 : 45;
        return;
    }
    wvg_stock(&P.kit[t], t);
    P.kit[t].pan = KIT_PAN[t];
    P.kit[t].send_a = KIT_SEND_A[t];
    P.kit[t].send_b = KIT_SEND_B[t];
}
static void proj_default(void)
{
    uint32_t i;
    uint8_t *p = (uint8_t *)&P;
    for (i = 0; i < sizeof P; i++)
        p[i] = 0;
    P.magic = PROJ_MAGIC;
    P.style = WG_BRAINDANCE;
    P.root = 2; P.scale = WG_SC_DORIAN;
    P.bpm = 120;
    wg_style_defaults(P.style, &P.ctrl);
    P.seed = 17; P.kit_seed = 1;
    for (i = 0; i < NLFO; i++) { P.lfo[i].shape = LS_SINE; P.lfo[i].rate = 40; P.lfo[i].sync = 4; P.lfo[i].depth = 100; }
    for (i = 0; i < NGENV; i++) { P.genv[i].dec = 40; P.genv[i].mask = 0xFFu; }
    for (i = 0; i < NPAT; i++) pat_blank(&BANK[i]);
    w8_pat = &BANK[0]; pat_req = 0xFF; song_row = song_from = 0;
    P.arp_time = 4; P.arp_oct = 1;
    for (i = 0; i < MOD_SLOTS; i++) P.gmod[i].dst = MD_DTIME;
    for (i = 0; i < SONG_ROWS; i++) SROW(i)[1] = 1;
    P.song_v2 = 1;
    for (i = 0; i < NT; i++)
        kit_stock(i);
    P.dly_mode = DM_TAPE; P.dly_time = 4; P.dly_fb = 40; P.dly_tone = 50; P.dly_ret = 40;
    P.rev_size = 70; P.rev_damp = 45; P.rev_ret = 40; P.rev_width = 80; P.rev_mode = 0;
    P.eq_f[0] = 35; P.eq_f[1] = 40; P.eq_f[2] = 50; P.eq_f[3] = 60;
    P.comp = 35; P.limit = 1; P.master = 85; P.mc_att = 2; P.mc_rel = 2; P.mc_col = 25; P.mc_mix = 100;
    P.gen_what = 3; P.gen_amt = 1; P.gen_scope = 0;
}
/* what an FM-1 with no project of its own starts with: the empty project, with a first pattern to play with */

