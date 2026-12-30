/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 constrained random sound generation. See wv_gen.h. */
#include "w8_compat.h"
#include "wv_gen.h"
#include "warp_seq.h"

#define WVG_SR 44100u
const char *const WVG_ROLE_NAME[WVG_ROLES] = {"KICK", "SNARE", "HAT", "PERC", "BASS", "LEAD", "TEXTURE", "FX"};

typedef struct { uint8_t lo, hi; } wvg_rg_t;
typedef struct {
    uint8_t ex_mask, body_mask;                              /* allowed exciter and body types, one bit each */
    wvg_rg_t exl, exd, exc, bl, bd, dmp, spr, fm, pea, pet, drv, fld, lvl;
    int8_t tune_lo, tune_hi;
    uint16_t ring_lo, ring_hi, br_lo, br_hi;                 /* what the measured sound must satisfy */
    uint8_t note;                                            /* reference pitch for the measurement */
    wv_params_t stock;                                       /* the fallback sound */
} wvg_role_t;

#define WVG_EX(x) (1u << (x))
#define WVG_R(a, b) {a, b}
static const wvg_role_t WVG_ROLE_TAB[WVG_ROLES] = {
    /* KICK */ {WVG_EX(WV_EX_CLICK) | WVG_EX(WV_EX_NOISE), WVG_EX(WV_BODY_SINE) | WVG_EX(WV_BODY_FM),
                WVG_R(10, 45), WVG_R(5, 25), WVG_R(20, 70), WVG_R(100, 100), WVG_R(25, 50), WVG_R(0, 0), WVG_R(0, 50), WVG_R(0, 40), WVG_R(25, 60), WVG_R(25, 55), WVG_R(0, 60), WVG_R(0, 15), WVG_R(85, 95),
                -3, 3, 100, 700, 40, 600, 36,
                {WV_EX_CLICK, 35, 12, 45, WV_BODY_SINE, 100, 38, 0, 0, 0, 0, 38, 45, 35, 0, 90, 0, 0, 0}},
    /* SNARE */ {WVG_EX(WV_EX_NOISE), WVG_EX(WV_BODY_MODAL),
                WVG_R(60, 100), WVG_R(28, 50), WVG_R(55, 100), WVG_R(45, 75), WVG_R(25, 45), WVG_R(40, 80), WVG_R(5, 45), WVG_R(0, 0), WVG_R(8, 30), WVG_R(10, 30), WVG_R(20, 60), WVG_R(0, 20), WVG_R(80, 90),
                -2, 4, 80, 600, 500, 5000, 40,
                {WV_EX_NOISE, 90, 38, 80, WV_BODY_MODAL, 60, 34, 70, 18, 0, 0, 20, 14, 45, 0, 85, 0, 0, 0}},
    /* HAT */ {WVG_EX(WV_EX_NOISE), WVG_EX(WV_BODY_FM),
                WVG_R(80, 100), WVG_R(8, 28), WVG_R(85, 100), WVG_R(25, 60), WVG_R(5, 22), WVG_R(0, 0), WVG_R(60, 95), WVG_R(40, 80), WVG_R(0, 6), WVG_R(5, 15), WVG_R(0, 20), WVG_R(0, 15), WVG_R(65, 80),
                18, 30, 20, 300, 2500, 15000, 42,
                {WV_EX_NOISE, 100, 20, 100, WV_BODY_FM, 45, 14, 0, 85, 70, 24, 0, 10, 10, 0, 70, 0, 0, 0}},
    /* PERC */ {WVG_EX(WV_EX_CLICK) | WVG_EX(WV_EX_FMBURST) | WVG_EX(WV_EX_NOISE), WVG_EX(WV_BODY_SINE) | WVG_EX(WV_BODY_FM) | WVG_EX(WV_BODY_MODAL),
                WVG_R(15, 50), WVG_R(8, 20), WVG_R(25, 70), WVG_R(80, 100), WVG_R(30, 60), WVG_R(10, 60), WVG_R(0, 100), WVG_R(15, 50), WVG_R(5, 30), WVG_R(12, 30), WVG_R(0, 40), WVG_R(0, 30), WVG_R(75, 90),
                -4, 4, 120, 1500, 60, 2500, 50,
                {WV_EX_CLICK, 30, 12, 40, WV_BODY_MODAL, 90, 44, 45, 30, 0, 0, 16, 18, 20, 0, 85, 0, 0, 0}},
    /* BASS */ {WVG_EX(WV_EX_CLICK), WVG_EX(WV_BODY_SINE) | WVG_EX(WV_BODY_FM),
                WVG_R(10, 35), WVG_R(6, 15), WVG_R(20, 50), WVG_R(100, 100), WVG_R(40, 65), WVG_R(0, 0), WVG_R(10, 45), WVG_R(10, 45), WVG_R(0, 12), WVG_R(15, 40), WVG_R(10, 45), WVG_R(0, 20), WVG_R(80, 90),
                0, 0, 150, 1800, 40, 800, 36,
                {WV_EX_CLICK, 20, 10, 35, WV_BODY_FM, 100, 58, 0, 22, 28, 0, 0, 10, 25, 0, 85, 0, 0, 0}},
    /* LEAD */ {WVG_EX(WV_EX_CLICK) | WVG_EX(WV_EX_FMBURST), WVG_EX(WV_BODY_FM) | WVG_EX(WV_BODY_MODAL),
                WVG_R(10, 40), WVG_R(8, 20), WVG_R(40, 90), WVG_R(85, 100), WVG_R(30, 60), WVG_R(5, 35), WVG_R(15, 85), WVG_R(20, 60), WVG_R(0, 8), WVG_R(8, 20), WVG_R(0, 20), WVG_R(0, 15), WVG_R(70, 85),
                0, 0, 250, 3000, 150, 3000, 60,
                {WV_EX_FMBURST, 40, 16, 70, WV_BODY_MODAL, 90, 72, 20, 92, 0, 0, 0, 10, 0, 0, 75, 0, 0, 0}},
    /* TEXTURE */ {WVG_EX(WV_EX_NOISE) | WVG_EX(WV_EX_FMBURST), WVG_EX(WV_BODY_MODAL) | WVG_EX(WV_BODY_FM),
                WVG_R(20, 60), WVG_R(20, 50), WVG_R(30, 90), WVG_R(70, 100), WVG_R(60, 85), WVG_R(5, 30), WVG_R(55, 100), WVG_R(10, 40), WVG_R(0, 10), WVG_R(15, 40), WVG_R(0, 15), WVG_R(0, 20), WVG_R(60, 75),
                0, 0, 800, 3000, 150, 3500, 48,
                {WV_EX_FMBURST, 55, 12, 60, WV_BODY_MODAL, 85, 60, 12, 100, 0, -6, 8, 12, 55, 45, 70, 0, 0, 0}},
    /* FX */ {0x7, 0x7,
                WVG_R(20, 80), WVG_R(5, 45), WVG_R(10, 100), WVG_R(40, 100), WVG_R(10, 70), WVG_R(0, 80), WVG_R(0, 100), WVG_R(0, 80), WVG_R(0, 50), WVG_R(5, 50), WVG_R(0, 60), WVG_R(0, 60), WVG_R(65, 80),
                -6, 6, 30, 3000, 50, 12000, 38,
                {WV_EX_NOISE, 70, 30, 45, WV_BODY_MODAL, 70, 45, 30, 78, 0, 0, 30, 20, 70, 60, 70, 0, 0, 0}},
};
/* style leanings: BRAINDANCE punchier and driven, IDM more folded and inharmonic, PLAID cleaner and brighter */
static const int8_t WVG_BIAS[10][5] = {{10, 0, 0, -3, 0}, {0, 10, 10, 0, 0}, {-10, -5, 0, 3, 5}, {5, 15, 15, -8, 15}, {20, 0, 0, -6, 5},
    {-5, -5, 0, 0, 0}, {15, 0, 0, 0, 0}, {5, 0, 5, 2, -5}, {-15, -10, -5, 8, -10}, {-20, -5, 10, 20, -5}};   /* drive fold spread decay exc */
/* the share of drum sounds that come out super tight (a few milliseconds to a few tens), by style */
static const uint8_t WVG_TIGHT[10] = {10, 5, 0, 35, 30, 5, 5, 25, 0, 0};
static unsigned wvg_relax;                                   /* 1: the sound being checked is meant to be tight */

int wvg_ref_note(unsigned role) { return WVG_ROLE_TAB[role % WVG_ROLES].note; }
void wvg_stock(wv_params_t *p, unsigned role) { *p = WVG_ROLE_TAB[role % WVG_ROLES].stock; wv_open_defaults(p); }
void (*wvg_yield)(void);

static unsigned wvg_rr(uint32_t *s, unsigned n) { return n ? ws_rand(s) % n : 0; }
static unsigned wvg_in(uint32_t *s, wvg_rg_t g) { return g.lo + wvg_rr(s, (unsigned)(g.hi - g.lo + 1)); }
static unsigned wvg_pick(uint32_t *s, unsigned mask)
{
    unsigned n = 0, i, k;
    for (i = 0; i < 8; i++) n += (mask >> i) & 1u;
    k = wvg_rr(s, n);
    for (i = 0; i < 8; i++) if ((mask >> i) & 1u) { if (k-- == 0) return i; }
    return 0;
}
static uint8_t wvg_cl(int v, int lo, int hi) { return (uint8_t)(v < lo ? lo : v > hi ? hi : v); }

/* make the parameters agree with each other and with the body type */
static void wvg_settle(wv_params_t *p, unsigned role)
{
    if (p->body_mode == WV_BODY_SINE) { p->body_spread = 0; p->body_fm = 0; p->body_damp = 0; }
    if (p->body_mode == WV_BODY_FM) p->body_damp = 0;
    if (p->body_mode == WV_BODY_MODAL) p->body_fm = 0;
    if (role == WVG_KICK) {
        if (p->body_decay + p->pe_time > 100) p->pe_time = wvg_cl(100 - p->body_decay, 10, 100);   /* a long tail and a long sweep smear */
        if (p->pe_amt > 45 && p->body_decay > 45) p->body_decay = (uint8_t)(p->body_decay - 8);
    }
    if (role == WVG_SNARE && p->ex_decay > p->body_decay + 10) p->ex_decay = (uint8_t)(p->body_decay + 10);
    if (p->body_fm > 70 && p->body_decay > 55 && p->drive > 30) p->drive = 30;                  /* hot FM plus a long ring is harsh */
    if (p->body_mode == WV_BODY_MODAL && p->body_spread > 85 && p->body_damp < 10) p->body_damp = 10;
    if (p->level > 95) p->level = 95;
    p->send_a = p->send_b = 0;
}

static void wvg_draw(wv_params_t *p, unsigned role, unsigned style, uint32_t *r)
{
    const wvg_role_t *g = &WVG_ROLE_TAB[role];
    const int8_t *b = WVG_BIAS[style % 10];
    memset(p, 0, sizeof *p);
    wv_open_defaults(p);
    p->ex_type = (uint8_t)wvg_pick(r, g->ex_mask);
    p->body_mode = (uint8_t)wvg_pick(r, g->body_mask);
    p->ex_level = (uint8_t)wvg_in(r, g->exl);
    p->ex_decay = wvg_cl((int)wvg_in(r, g->exd), 0, 100);
    p->ex_color = wvg_cl((int)wvg_in(r, g->exc) + b[4], 0, 100);
    p->body_level = (uint8_t)wvg_in(r, g->bl);
    p->body_decay = wvg_cl((int)wvg_in(r, g->bd) + b[3], 0, 100);
    p->body_damp = (uint8_t)wvg_in(r, g->dmp);
    p->body_spread = wvg_cl((int)wvg_in(r, g->spr) + (role >= WVG_PERC ? b[2] : 0), 0, 100);
    p->body_fm = (uint8_t)wvg_in(r, g->fm);
    p->tune = (int8_t)((int)g->tune_lo + (int)wvg_rr(r, (unsigned)(g->tune_hi - g->tune_lo + 1)));
    p->pe_amt = (uint8_t)wvg_in(r, g->pea);
    p->pe_time = (uint8_t)wvg_in(r, g->pet);
    p->drive = wvg_cl((int)wvg_in(r, g->drv) + b[0], 0, 100);
    p->fold = wvg_cl((int)wvg_in(r, g->fld) + b[1], 0, 100);
    p->level = (uint8_t)wvg_in(r, g->lvl);
    p->pan = 0;
    wvg_settle(p, role);
    if (wvg_relax && role <= WVG_PERC) {                      /* a tight variant: short strike, short body, a quick sweep */
        p->ex_decay = (uint8_t)(2 + wvg_rr(r, 10));
        p->body_decay = (uint8_t)(3 + wvg_rr(r, 14));
        if (p->pe_time > 20) p->pe_time = (uint8_t)(6 + wvg_rr(r, 14));
        p->body_damp = (uint8_t)(p->body_damp > 20 ? 20 : p->body_damp);
    }
}

void wvg_measure(const wv_params_t *pp, int note, wvg_stats_t *st)
{
    wv_params_t p = *pp;
    wv_t v;
    int32_t l[WV_CHUNK], r[WV_CHUNK];
    uint16_t win[301];                                       /* the loudest sample of each 10 ms (a peak fits 16 bits) */
    unsigned i, n = 0, wi = 0, pk = 0, zc = 0, zcn = 0, last = 0;
    int prev = 0, have = 0;
    memset(win, 0, sizeof win);
    p.pan = 0;
    wv_init(&v, 1);
    wv_trigger(&v, &p, note, 110);
    while (v.active && n < WVG_SR * 3u) {
        memset(l, 0, sizeof l); memset(r, 0, sizeof r);
        wv_render(&v, &p, l, r, WV_CHUNK);
        if (wvg_yield && (n & 2047u) == 0) wvg_yield();
        for (i = 0; i < WV_CHUNK; i++) {
            int s = l[i];
            unsigned a = s < 0 ? (unsigned)-s : (unsigned)s;
            if (a > pk) pk = a;
            if (a > win[wi]) win[wi] = (uint16_t)(a > 65535u ? 65535u : a);
            if (n < 1764u) {                                       /* the first 40 ms include the strike */
                int sg = s > 0 ? 1 : s < 0 ? -1 : 0;
                if (sg && have && sg != prev) zc++;
                if (sg) { prev = sg; have = 1; }
                zcn++;
            }
            if (++n % 441u == 0 && wi < 300) wi++;
        }
    }
    for (i = 0; i <= wi; i++) if (win[i] > pk / 100u) last = i + 1;
    st->peak = pk;
    st->ring_ms = last * 10u;
    st->bright_hz = zcn ? (unsigned)((unsigned long long)zc * WVG_SR / 2u / zcn) : 0;
}

int wvg_check(unsigned role, const wvg_stats_t *s)
{
    const wvg_role_t *g = &WVG_ROLE_TAB[role % WVG_ROLES];
    return s->peak >= 5000u && s->ring_ms >= (wvg_relax ? 20u : g->ring_lo) && s->ring_ms <= g->ring_hi &&
           s->bright_hz >= g->br_lo && s->bright_hz <= g->br_hi;
}

unsigned wvg_generate(wv_params_t *p, unsigned role, unsigned style, uint32_t seed)
{
    uint32_t r = ws_mix(seed ^ ((role + 1u) * 0x9E3779B1u) ^ ((style + 1u) * 0x85EBCA6Bu));
    unsigned t;
    role %= WVG_ROLES;
    wvg_relax = role <= WVG_PERC && wvg_rr(&r, 100) < WVG_TIGHT[style % 10];
    for (t = 1; t <= 8; t++) {
        wvg_stats_t s;
        wvg_draw(p, role, style, &r);
        wvg_measure(p, WVG_ROLE_TAB[role].note, &s);
        if (wvg_check(role, &s)) { wvg_relax = 0; return t; }
    }
    wvg_relax = 0;
    *p = WVG_ROLE_TAB[role].stock;
    return WVG_FALLBACK;
}

/* re-roll one field (0..15) inside the role's range */
static void wvg_reroll(wv_params_t *p, unsigned role, unsigned f, uint32_t *r)
{
    const wvg_role_t *g = &WVG_ROLE_TAB[role];
    switch (f) {
    case 0: p->ex_type = (uint8_t)wvg_pick(r, g->ex_mask); break;
    case 1: p->ex_level = (uint8_t)wvg_in(r, g->exl); break;
    case 2: p->ex_decay = (uint8_t)wvg_in(r, g->exd); break;
    case 3: p->ex_color = (uint8_t)wvg_in(r, g->exc); break;
    case 4: p->body_mode = (uint8_t)wvg_pick(r, g->body_mask); break;
    case 5: p->body_level = (uint8_t)wvg_in(r, g->bl); break;
    case 6: p->body_decay = (uint8_t)wvg_in(r, g->bd); break;
    case 7: p->body_damp = (uint8_t)wvg_in(r, g->dmp); break;
    case 8: p->body_spread = (uint8_t)wvg_in(r, g->spr); break;
    case 9: p->body_fm = (uint8_t)wvg_in(r, g->fm); break;
    case 10: p->tune = (int8_t)((int)g->tune_lo + (int)wvg_rr(r, (unsigned)(g->tune_hi - g->tune_lo + 1))); break;
    case 11: p->pe_amt = (uint8_t)wvg_in(r, g->pea); break;
    case 12: p->pe_time = (uint8_t)wvg_in(r, g->pet); break;
    case 13: p->drive = (uint8_t)wvg_in(r, g->drv); break;
    case 14: p->fold = (uint8_t)wvg_in(r, g->fld); break;
    default: p->level = (uint8_t)wvg_in(r, g->lvl); break;
    }
}

void wvg_mutate(wv_params_t *p, unsigned role, unsigned style, uint32_t seed, unsigned pct)
{
    uint32_t r = ws_mix(seed ^ ((role + 1u) * 0xC2B2AE35u));
    unsigned t, f;
    role %= WVG_ROLES;
    if (pct >= 100) { wvg_generate(p, role, style, seed); return; }
    for (t = 0; t < 4; t++) {
        wv_params_t q = *p;
        wvg_stats_t s;
        unsigned changed = 0;
        for (f = 0; f < 16; f++)
            if (wvg_rr(&r, 100) < pct) { wvg_reroll(&q, role, f, &r); changed = 1; }
        if (!changed) return;                                      /* nothing was picked: nothing to check */
        wvg_settle(&q, role);
        wvg_measure(&q, WVG_ROLE_TAB[role].note, &s);
        if (wvg_check(role, &s)) { *p = q; return; }
    }
    /* four tries all left the role: keep the original sound */
}


/* ===================================================================== virtual analog sounds */
static int wva_in(uint32_t *r, int lo, int hi) { return lo + (int)wvg_rr(r, (unsigned)(hi - lo + 1)); }
static void wva_base(wv_params_t *p)
{
    memset(p, 0, sizeof *p);
    wv_open_defaults(p);
    p->eng = 1; p->level = 85; p->va_level = 80; p->va_bal = 50; p->va_o1w = 66; p->va_o2w = 66; p->va_o1pw = 30; p->va_o2pw = 30;
    p->va_o2flags = VA_F_KEY; p->va_ncol = 60; p->va_att = 0; p->va_dec = 45; p->va_sus = 60; p->va_rel = 25;
    p->flt_type = 1; p->flt_cut = 60; p->flt_res = 20; p->flt_key = 50; p->flt_env = 0; p->flt_dec = 40;
    p->pe_amt = 0; p->pe_time = 20;
}
void wvg_stock_va(wv_params_t *p, unsigned role)
{
    wva_base(p);
    switch (role % WVG_ROLES) {
    case WVG_BASS: p->va_o1w = 100; p->va_o1pw = 20; p->va_o2w = 66; p->va_o2semi = -12; p->va_o2det = 6; p->va_sub = 50; p->flt_cut = 38; p->flt_res = 35; p->flt_env = 55; p->flt_dec = 30; p->va_dec = 35; p->va_sus = 45; p->va_rel = 12; p->drive = 20; break;
    case WVG_TEXTURE: p->va_o1w = 20; p->va_o2w = 35; p->va_o2semi = 7; p->va_o2det = 8; p->va_noise = 12; p->va_att = 45; p->va_sus = 80; p->va_rel = 60; p->flt_cut = 52; p->flt_env = 20; p->flt_dec = 70; break;
    case WVG_FX: p->va_o2flags = VA_F_KEY | VA_F_RING; p->va_o2semi = 5; p->va_etype = VA_ENV_AD; p->va_dec = 40; p->pe_amt = 40; p->pe_time = 35; p->va_noise = 20; p->flt_cut = 70; break;
    default: p->va_o1w = 66; p->va_o2w = 66; p->va_o2det = 9; p->va_sus = 55; p->va_rel = 30; p->flt_cut = 66; p->flt_res = 25; p->flt_env = 35; break;   /* lead */
    }
}
static void wva_draw(wv_params_t *p, unsigned role, unsigned style, uint32_t *r)
{
    int b0 = WVG_BIAS[style % 10][0], b1 = WVG_BIAS[style % 10][1];
    wva_base(p);
    p->va_o1w = (uint8_t)wva_in(r, 30, 100); p->va_o2w = (uint8_t)wva_in(r, 30, 100);
    p->va_o1pw = (uint8_t)wva_in(r, 10, 70); p->va_o2pw = (uint8_t)wva_in(r, 10, 70);
    p->va_o2det = (int8_t)wva_in(r, -12, 12);
    p->va_bal = (uint8_t)wva_in(r, 30, 70);
    p->va_phase = (uint8_t)(wvg_rr(r, 3) == 0);
    switch (role % WVG_ROLES) {
    case WVG_BASS:
        p->va_o2semi = (int8_t)(wvg_rr(r, 2) ? -12 : (wvg_rr(r, 2) ? 0 : 7));
        p->va_sub = (uint8_t)wva_in(r, 25, 80); p->va_subw = (uint8_t)wvg_rr(r, 2);
        p->flt_cut = (uint8_t)wva_in(r, 22, 55); p->flt_res = (uint8_t)wva_in(r, 15, 60); p->flt_env = (int8_t)wva_in(r, 25, 80);
        p->flt_dec = (uint8_t)wva_in(r, 20, 50); p->va_dec = (uint8_t)wva_in(r, 25, 55); p->va_sus = (uint8_t)wva_in(r, 20, 70); p->va_rel = (uint8_t)wva_in(r, 8, 22);
        p->va_glide = (uint8_t)(wvg_rr(r, 3) == 0 ? wva_in(r, 10, 40) : 0);
        p->drive = (uint8_t)wva_in(r, 0, 40);
        break;
    case WVG_TEXTURE:
        p->va_o1w = (uint8_t)wva_in(r, 0, 70); p->va_o2w = (uint8_t)wva_in(r, 0, 70);
        p->va_o2semi = (int8_t)(wvg_rr(r, 2) ? 7 : 12); p->va_o2det = (int8_t)wva_in(r, 4, 14);
        p->va_fm = (uint8_t)(wvg_rr(r, 2) ? wva_in(r, 8, 45) : 0);
        p->va_noise = (uint8_t)wva_in(r, 0, 30);
        p->va_att = (uint8_t)wva_in(r, 25, 70); p->va_sus = (uint8_t)wva_in(r, 55, 100); p->va_rel = (uint8_t)wva_in(r, 45, 80);
        p->va_etype = (uint8_t)(wvg_rr(r, 3) == 0 ? VA_ENV_AR : VA_ENV_ADSR); p->va_loop = (uint8_t)(wvg_rr(r, 4) == 0);
        p->flt_cut = (uint8_t)wva_in(r, 35, 75); p->flt_res = (uint8_t)wva_in(r, 5, 35); p->flt_env = (int8_t)wva_in(r, -20, 40); p->flt_dec = (uint8_t)wva_in(r, 50, 85);
        break;
    case WVG_FX:
        p->va_o2flags = (uint8_t)(VA_F_KEY | (wvg_rr(r, 3) == 0 ? VA_F_NOISE : wvg_rr(r, 2) ? VA_F_RING : VA_F_SYNC));
        p->va_o2semi = (int8_t)wva_in(r, -12, 19); p->va_fm = (uint8_t)wva_in(r, 0, 60);
        p->va_etype = VA_ENV_AD; p->va_dec = (uint8_t)wva_in(r, 20, 55); p->va_loop = (uint8_t)(wvg_rr(r, 5) == 0);
        p->pe_amt = (uint8_t)wva_in(r, 10, 60); p->pe_time = (uint8_t)wva_in(r, 15, 50);
        p->va_noise = (uint8_t)wva_in(r, 0, 40);
        p->flt_cut = (uint8_t)wva_in(r, 40, 90); p->flt_res = (uint8_t)wva_in(r, 10, 60); p->flt_env = (int8_t)wva_in(r, 0, 80);
        p->fold = (uint8_t)wva_in(r, 0, 40);
        break;
    default:                                                     /* lead */
        p->va_o2semi = (int8_t)(wvg_rr(r, 3) == 0 ? 12 : wvg_rr(r, 2) ? 7 : 0);
        p->va_o2det = (int8_t)wva_in(r, 3, 14);
        p->va_o2flags = (uint8_t)(VA_F_KEY | (wvg_rr(r, 6) == 0 ? VA_F_SYNC : 0));
        p->va_fm = (uint8_t)(wvg_rr(r, 4) == 0 ? wva_in(r, 8, 40) : 0);
        p->va_sus = (uint8_t)wva_in(r, 35, 80); p->va_dec = (uint8_t)wva_in(r, 30, 60); p->va_rel = (uint8_t)wva_in(r, 18, 45);
        p->va_att = (uint8_t)(wvg_rr(r, 4) == 0 ? wva_in(r, 8, 25) : 0);
        p->va_glide = (uint8_t)(wvg_rr(r, 4) == 0 ? wva_in(r, 8, 30) : 0);
        p->flt_cut = (uint8_t)wva_in(r, 45, 82); p->flt_res = (uint8_t)wva_in(r, 10, 50); p->flt_env = (int8_t)wva_in(r, 10, 60); p->flt_dec = (uint8_t)wva_in(r, 25, 60);
        break;
    }
    p->drive = wvg_cl(p->drive + b0 / 2, 0, 70);
    p->fold = wvg_cl(p->fold + (b1 > 0 ? b1 / 2 : 0), 0, 60);
    p->va_sat = (uint8_t)wva_in(r, 0, 35);
    if (p->va_etype == VA_ENV_AD && p->va_loop == 0) p->va_sus = 0;
    p->level = 85;
    p->send_a = p->send_b = 0;
}
/* audible and not clipping, on a short offline render */
static int wva_ok(const wv_params_t *p, unsigned role)
{
    int32_t l[256], rr[256];                                   /* on the stack, small: this runs in the firmware */
    va_t v; unsigned i, k, pk = 0;
    va_init(&v, 5u);
    va_trigger(&v, p, wvg_ref_note(role), 110, 3000u, -1);
    for (k = 0; k < 16u; k++) {
        for (i = 0; i < 256u; i++) l[i] = rr[i] = 0;
        va_render(&v, p, l, rr, 256u);
        for (i = 0; i < 256u; i++) { unsigned a2 = (unsigned)(l[i] < 0 ? -l[i] : l[i]); if (a2 > pk) pk = a2; }
    }
    if (wvg_yield) wvg_yield();
    return pk > 1500u && pk < 52000u;
}
unsigned wvg_generate_va(wv_params_t *p, unsigned role, unsigned style, uint32_t seed)
{
    uint32_t r = seed * 2654435761u + role * 977u + 11u;
    unsigned n;
    if (!r) r = 1;
    for (n = 1; n <= 12u; n++) {
        wva_draw(p, role, style, &r);
        if (wva_ok(p, role)) return n;
    }
    wvg_stock_va(p, role);
    return WVG_FALLBACK;
}
void wvg_mutate_va(wv_params_t *p, unsigned role, unsigned style, uint32_t seed, unsigned pct)
{
    wv_params_t c, keep = *p;
    uint32_t r = seed * 2246822519u + 5u;
    uint8_t *d = (uint8_t *)p, *s = (uint8_t *)&c;
    unsigned k, field;
    static const uint16_t F[] = {__builtin_offsetof(wv_params_t, va_o1w), __builtin_offsetof(wv_params_t, va_o1pw), __builtin_offsetof(wv_params_t, va_o2w), __builtin_offsetof(wv_params_t, va_o2pw),
        __builtin_offsetof(wv_params_t, va_o2semi), __builtin_offsetof(wv_params_t, va_o2det), __builtin_offsetof(wv_params_t, va_fm), __builtin_offsetof(wv_params_t, va_bal), __builtin_offsetof(wv_params_t, va_sub),
        __builtin_offsetof(wv_params_t, va_noise), __builtin_offsetof(wv_params_t, va_sat), __builtin_offsetof(wv_params_t, va_att), __builtin_offsetof(wv_params_t, va_dec), __builtin_offsetof(wv_params_t, va_sus),
        __builtin_offsetof(wv_params_t, va_rel), __builtin_offsetof(wv_params_t, flt_cut), __builtin_offsetof(wv_params_t, flt_res), __builtin_offsetof(wv_params_t, flt_env), __builtin_offsetof(wv_params_t, flt_dec),
        __builtin_offsetof(wv_params_t, drive), __builtin_offsetof(wv_params_t, fold), __builtin_offsetof(wv_params_t, va_glide)};
    if (!r) r = 1;
    wva_draw(&c, role, style, &r);
    for (k = 0; k < sizeof F / sizeof F[0]; k++) {
        field = F[k];
        if (wvg_rr(&r, 100) < pct) d[field] = s[field];
    }
    if (!wva_ok(p, role)) *p = keep;
}
