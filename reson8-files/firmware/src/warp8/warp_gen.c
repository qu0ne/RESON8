/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 generator. See warp_gen.h.
 *
 * Structure (v2): a style builds a CORE rhythm (a drum skeleton or a wg_grouping of 2s, 3s and 4s), then CONTORTS it
 * (push and pull, displacement, rolls, dropouts that come back every few loops). Odd-length loops are cut from the
 * core so they keep its shape while drifting against it. Melodies are a short motif stated twice, the second time
 * developed, and the lead is placed in the gaps of the bass so the two lock together. */
#include "w8_compat.h"
#include "warp_gen.h"

const char *const WG_STYLE_NAME[WG_STYLES] = {"BRAINDANCE", "IDM", "PLAID", "GLITCH", "BREAKCORE", "2-STEP", "ACID", "ELECTRO", "DUB TECHNO", "AMBIENT"};
const char *const WG_SCALE_NAME[WG_SCALES] = {"MINOR", "DORIAN", "PHRYGIAN", "WHOLE", "CHROM"};
static const uint16_t WG_SC_MASK[WG_SCALES] = {0x5AD, 0x6AD, 0x5AB, 0x555, 0xFFF};

/* The note `deg` scale degrees above (or below) a note, in a key; a note outside the scale counts as the scale note just below it. */
int wg_scale_step(int root, int scale, int note, int deg)
{
    uint16_t m = WG_SC_MASK[(unsigned)scale % WG_SCALES];
    int n = note, i;
    int step = deg >= 0 ? 1 : -1;
    int r = ((root % 12) + 12) % 12, pc;
    for (i = 0; i < 12; i++) { pc = (((n - r) % 12) + 12) % 12; if ((m >> pc) & 1) break; n--; }
    for (i = deg < 0 ? -deg : deg; i > 0; i--) {
        int g;
        for (g = 0; g < 12; g++) { n += step; pc = (((n - r) % 12) + 12) % 12; if ((m >> pc) & 1) break; }
    }
    return n < 0 ? 0 : n > 127 ? 127 : n;
}

/* pitch movement pools: small steps and leaps */
static const int8_t WG_POOL_BD_A[] = {1, -1, 2, -2, 3, -3, 0, 0, 5, -5};
static const int8_t WG_POOL_BD_B[] = {7, -7, 12, -12, 4, -4, 9, -9};
static const int8_t WG_POOL_IDM_A[] = {1, -1, 2, -2, 0, 6, -6, 3, -3};
static const int8_t WG_POOL_IDM_B[] = {10, -10, 11, -11, 13, -13, 8, -8, 6, -6, 14};
static const int8_t WG_POOL_ACID_A[] = {0, 0, 12, -12, 3, -2, 5, 1, 0, 7};
static const int8_t WG_POOL_ACID_B[] = {12, -12, 7, -5, 10, -10};
static const int8_t WG_POOL_DUB_A[] = {0, 0, 3, -3, 5, -5, 2, -2};
static const int8_t WG_POOL_DUB_B[] = {7, -7, 12, -12};
static const int8_t WG_POOL_AMB_A[] = {0, 2, -2, 5, -5, 7, -7, 0};
static const int8_t WG_POOL_AMB_B[] = {12, -12, 7, -7, 9, -9};
static const int8_t *const WG_POOL[WG_STYLES][2] = {{WG_POOL_BD_A, WG_POOL_BD_B}, {WG_POOL_IDM_A, WG_POOL_IDM_B}, {WG_POOL_BD_A, WG_POOL_BD_B},
    {WG_POOL_IDM_A, WG_POOL_IDM_B}, {WG_POOL_BD_A, WG_POOL_BD_B}, {WG_POOL_BD_A, WG_POOL_BD_B}, {WG_POOL_ACID_A, WG_POOL_ACID_B},
    {WG_POOL_BD_A, WG_POOL_BD_B}, {WG_POOL_DUB_A, WG_POOL_DUB_B}, {WG_POOL_AMB_A, WG_POOL_AMB_B}};
static const uint8_t WG_POOL_N[WG_STYLES][2] = {{10, 8}, {9, 11}, {10, 8}, {9, 11}, {10, 8}, {10, 8}, {10, 6}, {10, 8}, {8, 4}, {8, 6}};
static const uint8_t WG_COND_POOL[7] = {WS_C_1_2, WS_C_2_2, WS_C_1_3, WS_C_2_3, WS_C_1_4, WS_C_3_4, WS_C_NOTFIRST};

/* per track role: kick snare hat perc bass lead texture fx */
static const uint8_t WG_BASE_NOTE[8] = {36, 40, 42, 50, 36, 60, 48, 64};
static const uint8_t WG_VEL_BASE[8] = {105, 100, 70, 85, 95, 90, 75, 80};
static const uint8_t WG_NOTE_LO[8] = {0, 0, 0, 0, 28, 55, 44, 40};
static const uint8_t WG_NOTE_HI[8] = {127, 127, 127, 127, 55, 86, 72, 90};

void wg_style_defaults(unsigned style, wg_ctrl_t *c)
{
    static const wg_ctrl_t D[WG_STYLES] = {
        /* cplx dens vari sync chao grov evol tonal */
        {45, 55, 60, 55, 30, 45, 35, 70},       /* BRAINDANCE */
        {75, 50, 70, 70, 55, 30, 50, 45},       /* IDM */
        {40, 60, 55, 50, 20, 70, 30, 85},       /* PLAID */
        {70, 30, 60, 60, 75, 30, 55, 40},       /* GLITCH */
        {85, 80, 80, 70, 60, 20, 60, 35},       /* BREAKCORE */
        {40, 50, 40, 70, 15, 85, 30, 80},       /* 2-STEP */
        {35, 60, 45, 40, 15, 40, 35, 80},       /* ACID */
        {30, 55, 30, 45, 10, 35, 25, 85},       /* ELECTRO */
        {20, 35, 25, 35, 10, 40, 40, 90},       /* DUB TECHNO */
        {35, 12, 70, 25, 45, 10, 70, 65},       /* AMBIENT */
    };
    *c = D[style % WG_STYLES];
}

/* starting tempos. Jungle-derived break music sits around 160-175; the others are my choices, not documented facts. */
unsigned wg_style_tempo(unsigned style, uint32_t seed)
{
    static const uint8_t LO[WG_STYLES] = {160, 110, 100, 90, 170, 128, 120, 120, 118, 70}, HI[WG_STYLES] = {172, 140, 125, 140, 200, 140, 140, 135, 128, 95};
    style %= WG_STYLES;
    return LO[style] + ws_mix(seed ^ 0x7E3F0u) % (unsigned)(HI[style] - LO[style] + 1);
}

void wg_setup_tracks(ws_pattern_t *p)
{
    static const uint8_t PERS[8] = {WS_PERS_RHYTHMIC, WS_PERS_RHYTHMIC, WS_PERS_GENPERC, WS_PERS_GENPERC,
                                    WS_PERS_MELODIC, WS_PERS_MELODIC, WS_PERS_TEXTURAL, WS_PERS_EXPERIMENTAL};
    unsigned t;
    for (t = 0; t < WS_TRACKS; t++) {
        p->t[t].enabled = 1;
        p->t[t].personality = PERS[t];
    }
}

int wg_in_scale(int note, wg_key_t key)
{
    int pc = ((note - key.root) % 12 + 12) % 12;
    return (WG_SC_MASK[key.scale % WG_SCALES] >> pc) & 1;
}
static int wg_snap(int note, wg_key_t key)
{
    int d;
    for (d = 0; d <= 6; d++) {
        if (wg_in_scale(note + d, key)) return note + d;
        if (wg_in_scale(note - d, key)) return note - d;
    }
    return note;
}

static unsigned wg_rr(uint32_t *s, unsigned n) { return n ? ws_rand(s) % n : 0; }
static int wg_chance(uint32_t *s, unsigned pct) { return wg_rr(s, 100) < pct; }
static int wg_clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static unsigned wg_pop16(uint16_t m) { unsigned n = 0; while (m) { n += m & 1u; m >>= 1; } return n; }
#define WG_BIT(x) (1u << (x))

/* how likely a step position is to carry a hit for this role (used by MUTATE and the melodic onsets) */
static unsigned wg_weight(unsigned ti, unsigned s, unsigned syn, uint32_t *r, unsigned chaos)
{
    unsigned A, B, w;
    switch (ti) {
    case 0: A = s % 8 == 0 ? 100 : s % 4 == 0 ? 60 : s % 2 == 0 ? 25 : 10; break;
    case 1: A = s % 8 == 4 ? 100 : s % 4 == 0 ? 20 : s % 2 == 0 ? 8 : 4; break;
    case 2: A = s % 2 == 0 ? 75 : 40; break;
    case 3: A = 30; break;
    case 4: A = s % 4 == 0 ? 100 : s % 2 == 0 ? 50 : 20; break;
    case 5: A = 50; break;
    case 6: A = s % 8 == 0 ? 100 : 10; break;
    default: A = 40; break;
    }
    B = (s & 1) ? 90 : (s % 4 == 2) ? 50 : 15;
    w = (A * (100 - syn) + B * syn) / 100;
    if (r) w += wg_rr(r, chaos / 2 + 1);
    return w ? w : 1;
}

static int wg_fold_range(int n, unsigned ti)
{
    while (n > WG_NOTE_HI[ti]) n -= 12;
    while (n < WG_NOTE_LO[ti]) n += 12;
    return n;
}
static int wg_walk(int cur, unsigned ti, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t *r, int small)
{
    unsigned leap = small ? 0 : wg_chance(r, c->variation);
    int n = cur + WG_POOL[style][leap][wg_rr(r, WG_POOL_N[style][leap])];
    if (wg_chance(r, c->tonality)) n = wg_snap(n, key);
    return wg_fold_range(n, ti);
}

/* fill one step for a role. `cur` carries the melodic line from step to step. */
static void wg_roll_step(ws_track_t *k, unsigned ti, unsigned s, unsigned style, const wg_ctrl_t *c, wg_key_t key,
                      uint32_t *r, int *cur)
{
    ws_step_t *st = &k->step[s];
    unsigned w = wg_weight(ti, s, c->syncopation, NULL, 0), rc;
    int v;
    memset(st, 0, sizeof *st);
    st->prob = 100;
    if (ti < 3) {
        st->note = WG_BASE_NOTE[ti];
    } else if (ti == 3) {                                   /* tuned percussion */
        int n = style == WG_IDM ? 48 + (int)wg_rr(r, 13) : 50 + (wg_chance(r, c->variation) ? (int)wg_rr(r, 5) : 0);
        st->note = (uint8_t)(wg_chance(r, c->tonality) ? wg_snap(n, key) : n);
    } else {
        *cur = wg_walk(*cur, ti, style, c, key, r, 0);
        st->note = (uint8_t)*cur;
        st->gate = (uint8_t)(ti == 4 ? 70 + wg_rr(r, 26) : ti == 5 ? 40 + wg_rr(r, 30) : ti == 6 ? 150 + wg_rr(r, 50) : 30);
    }
    v = WG_VEL_BASE[ti] + (w >= 80 ? 12 : w < 30 ? -22 : 0) + (int)wg_rr(r, c->variation / 4 + 1) - (int)(c->variation / 8);
    st->vel = (uint8_t)wg_clampi(v, 25, 127);
    if (ti == 0 && s == 0) return;                          /* the kick's downbeat stays solid */
    if (wg_chance(r, c->chaos / 2)) st->prob = (uint8_t)(40 + wg_rr(r, 60));
    if (wg_chance(r, c->complexity / 3)) st->cond = WG_COND_POOL[wg_rr(r, 7)];
    rc = c->complexity / 5 + c->chaos / 10;
    if (ti == 2) rc *= 2;
    if (ti >= 4) rc /= 2;
    if (wg_chance(r, rc)) st->ratchet = (uint8_t)((2 + wg_rr(r, 3)) | ((wg_chance(r, 50) ? WS_RATCH_DECAY : WS_RATCH_FLAT) << 4));
    if (c->groove && wg_chance(r, c->groove)) {
        int g = 4 + c->groove * 12 / 100;
        st->micro = (int8_t)((int)wg_rr(r, 2u * g + 1u) - g);
    }
}


/* ===================== GENERATION ===================== */
typedef struct { ws_pattern_t *p; unsigned style; const wg_ctrl_t *c; wg_key_t key; uint32_t r; } wg_ctx_t;

static int wg_track_has_frozen(const ws_track_t *k)
{
    unsigned s;
    for (s = 0; s < k->len; s++) if (k->step[s].flags & WS_F_FREEZE) return 1;
    return 0;
}
/* clear a track for writing. A track with frozen steps keeps its length and division and its frozen steps. */
static void wg_begin_track(ws_track_t *k, unsigned ti, unsigned len, unsigned div)
{
    unsigned s;
    if (!wg_track_has_frozen(k)) {
        k->len = (uint8_t)len; k->div = (uint8_t)div; k->swing = 0;
        memset(k->lock, 0, sizeof k->lock);
    }
    for (s = 0; s < WS_STEPS; s++) {
        if (s < k->len && (k->step[s].flags & WS_F_FREEZE)) continue;
        memset(&k->step[s], 0, sizeof k->step[s]);
        k->step[s].prob = 100;
        k->step[s].note = WG_BASE_NOTE[ti];
    }
}
static void wg_commit(ws_track_t *k, const ws_step_t *src, unsigned n)
{
    unsigned s;
    for (s = 0; s < n && s < k->len; s++)
        if (src[s].vel && !(k->step[s].flags & WS_F_FREEZE)) k->step[s] = src[s];
}
static void wg_set_hit(ws_step_t *st, unsigned note, unsigned vel)
{
    memset(st, 0, sizeof *st);
    st->prob = 100;
    st->note = (uint8_t)note;
    st->vel = (uint8_t)wg_clampi((int)vel, 1, 127);
}
static int wg_writable(const ws_pattern_t *p, unsigned t) { return !(p->t[t].tflags & WS_TF_FREEZE); }

/* ---- drum cores: bit s of k / s / g = kick / snare / ghost-snare on step s of 16 ---- */
typedef struct { uint16_t k, s, g; } wg_skel_t;
static const wg_skel_t WG_SKEL[14] = {
    {WG_BIT(0) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(15)},                      /* straight two-step */
    {WG_BIT(0) | WG_BIT(2) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(9) | WG_BIT(14)},    /* broken, ghosted */
    {WG_BIT(0) | WG_BIT(7) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(2) | WG_BIT(15)},              /* late kick */
    {WG_BIT(0) | WG_BIT(6) | WG_BIT(10) | WG_BIT(13), WG_BIT(4) | WG_BIT(12), WG_BIT(9) | WG_BIT(15)},   /* busy kick */
    {WG_BIT(0) | WG_BIT(3) | WG_BIT(10), WG_BIT(4) | WG_BIT(13), WG_BIT(7) | WG_BIT(11)},              /* displaced snare */
    {WG_BIT(0) | WG_BIT(3) | WG_BIT(6), WG_BIT(8), WG_BIT(5) | WG_BIT(11) | WG_BIT(15)},              /* half-time */
    {WG_BIT(0) | WG_BIT(4) | WG_BIT(8) | WG_BIT(12), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(15)},    /* 6: four on the floor */
    {WG_BIT(0) | WG_BIT(5) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(15) | WG_BIT(9)},    /* 7: electro */
    {WG_BIT(0) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(15) | WG_BIT(2)},                 /* 8: two-step */
    {WG_BIT(0) | WG_BIT(2) | WG_BIT(10), WG_BIT(4) | WG_BIT(12), WG_BIT(7) | WG_BIT(9) | WG_BIT(14) | WG_BIT(15)},   /* 9: amen-ish */
    {WG_BIT(0) | WG_BIT(11), WG_BIT(5), WG_BIT(3) | WG_BIT(8) | WG_BIT(13)},                             /* 10: glitch */
    {WG_BIT(0), WG_BIT(10), WG_BIT(8)},                                                                  /* 11: ambient */
    {WG_BIT(0) | WG_BIT(4) | WG_BIT(8) | WG_BIT(12), WG_BIT(12), WG_BIT(6)},                            /* 12: dub techno */
    {WG_BIT(0) | WG_BIT(4) | WG_BIT(8) | WG_BIT(12), WG_BIT(4) | WG_BIT(12), WG_BIT(14)},               /* 13: acid */
};
static const uint8_t WG_SK_BD[5] = {1, 2, 3, 0, 4}, WG_SK_IDM[3] = {0, 4, 5}, WG_SK_PL[4] = {0, 1, 5, 4};
static const uint8_t WG_SK_GL[2] = {10, 4}, WG_SK_BC[3] = {9, 3, 1}, WG_SK_2S[3] = {8, 8, 2}, WG_SK_AC[2] = {13, 6}, WG_SK_EL[3] = {7, 7, 0}, WG_SK_DT[2] = {12, 6}, WG_SK_AM[1] = {11};
static const uint8_t *const WG_SKL[WG_STYLES] = {WG_SK_BD, WG_SK_IDM, WG_SK_PL, WG_SK_GL, WG_SK_BC, WG_SK_2S, WG_SK_AC, WG_SK_EL, WG_SK_DT, WG_SK_AM};
static const uint8_t WG_SKN[WG_STYLES] = {5, 3, 4, 2, 3, 3, 2, 3, 2, 1};
static const uint8_t WG_HATM[WG_STYLES] = {0, 0, 0, 2, 3, 4, 1, 0, 1, 2};      /* 0 normal, 1 offbeats, 2 sparse, 3 sixteenths, 4 shuffled eighths */

/* a bar of 16 split into groups of 2, 3 and 4: the group starts are the onsets (syncopation with a shape) */
static uint16_t wg_grouping(uint32_t *r, unsigned L)
{
    static const uint8_t SZ[5] = {3, 3, 3, 2, 4};
    uint16_t m = 0;
    unsigned pos = 0;
    while (pos < L) { m |= (uint16_t)WG_BIT(pos); pos += SZ[wg_rr(r, 5)]; }
    return m;
}
static uint16_t wg_rot16(uint16_t m, unsigned n) { n &= 15u; return (uint16_t)(((m << n) | (m >> (16u - n))) & 0xFFFFu); }

static int wg_pick_hit(ws_step_t T[][16], uint32_t *r, unsigned *tt, unsigned *ss)
{
    unsigned i;
    for (i = 0; i < 24; i++) {
        unsigned t = wg_rr(r, 3), s = wg_rr(r, 16);
        if (T[t][s].vel) { *tt = t; *ss = s; return 1; }
    }
    return 0;
}

static void wg_gen_drums(wg_ctx_t *g, unsigned mask)
{
    ws_pattern_t *p = g->p;
    const wg_ctrl_t *c = g->c;
    uint32_t *r = &g->r;
    const unsigned st = g->style, cm = c->complexity;
    static const uint8_t W[WG_STYLES][4] = {{3, 1, 3, 2}, {1, 3, 1, 3}, {4, 1, 1, 1}, {1, 3, 4, 5}, {1, 3, 8, 2}, {5, 2, 1, 2}, {2, 1, 1, 1}, {3, 1, 2, 1}, {2, 1, 1, 3}, {1, 2, 0, 6}};   /* push, displace, roll, dropout */
    static const uint8_t FILL_PCT[WG_STYLES] = {60, 0, 20, 30, 80, 20, 10, 15, 5, 0};
    static const uint8_t PLIST[7] = {15, 14, 13, 12, 11, 9, 7};
    ws_step_t T[4][16];
    uint16_t km, sm, gm, grp;
    unsigned s, i, nct, hatlen = 16, perclen = 16;

    memset(T, 0, sizeof T);
    /* 1. the core */
    if (st == WG_IDM) {
        const wg_skel_t *sk = &WG_SKEL[WG_SK_IDM[wg_rr(r, 1u + cm * 2 / 100)]];
        unsigned limit = 2 + c->density / 30;
        grp = wg_grouping(r, 16);
        km = grp;
        while (wg_pop16(km) > limit) { unsigned b = 1 + wg_rr(r, 15); km &= (uint16_t)~WG_BIT(b); }
        sm = sk->s; gm = sk->g;
        if (wg_chance(r, cm / 2)) { unsigned n = wg_rr(r, 2) ? 1 : 15; sm = wg_rot16(sm, n); gm = wg_rot16(gm, n); }
    } else {
        const uint8_t *list = WG_SKL[st];
        unsigned n = WG_SKN[st];
        const wg_skel_t *sk = &WG_SKEL[list[wg_rr(r, 1u + cm * (n - 1) / 100)]];
        km = sk->k; sm = sk->s; gm = sk->g;
        grp = (uint16_t)(km | sm);
    }
    for (s = 0; s < 16; s++) {
        if (km & WG_BIT(s)) wg_set_hit(&T[0][s], 36, s == 0 ? 118 : 100 + wg_rr(r, 18));
        if (sm & WG_BIT(s)) wg_set_hit(&T[1][s], 40, 98 + wg_rr(r, 20));
        if ((gm & WG_BIT(s)) && !T[1][s].vel && wg_chance(r, 25 + c->syncopation * 60 / 100)) {
            wg_set_hit(&T[1][s], 40, 28 + wg_rr(r, 16));                                    /* ghost note */
            if (st == WG_PLAID) T[1][s].prob = 85;
        }
    }
    {   /* hats: eighths, or sixteenths when dense; the group starts and the beat are accented */
        int sixteenth = c->density > 55;
        unsigned hm = WG_HATM[st];
        if (hm == 3) sixteenth = 1;
        for (s = 0; s < 16; s++) {
            unsigned v;
            if (hm == 1 && s % 4 != 2) continue;                                          /* offbeat hats */
            if (hm == 2 && (s % 2 || !wg_chance(r, 30 + c->density / 3))) continue;       /* sparse */
            if (hm == 4 && (s % 2 || (s % 4 == 2 && wg_chance(r, 30)))) continue;         /* shuffled eighths */
            if (!(sixteenth || s % 2 == 0) || wg_chance(r, c->chaos / 4)) continue;
            v = s % 4 == 0 ? 90 : (s % 2 == 0 ? 68 : 46);
            if (grp & WG_BIT(s)) v += 14;
            wg_set_hit(&T[2][s], 42, v);
        }
    }
    { unsigned any = 0; for (s = 0; s < 16; s++) any |= T[2][s].vel; if (!any) wg_set_hit(&T[2][2], 42, 60); }   /* sparse styles still keep one hat */
    /* 2. contortions: the core stays recognisable, a few of its hits are bent */
    nct = 1 + cm / 25;
    for (i = 0; i < nct; i++) {
        unsigned tt, ss, op, tot = W[st][0] + W[st][1] + W[st][2] + W[st][3], pick = wg_rr(r, tot);
        if (!wg_pick_hit(T, r, &tt, &ss)) break;
        for (op = 0; op < 3 && pick >= W[st][op]; op++) pick -= W[st][op];
        if (op == 0) {                                                      /* push or pull */
            int m = 12 + (int)wg_rr(r, 24);
            T[tt][ss].micro = (int8_t)(wg_rr(r, 2) ? m : -m);
        } else if (op == 1) {                                               /* displace one step */
            unsigned s2 = (ss + (wg_rr(r, 2) ? 1u : 15u)) & 15u;
            if (!T[tt][s2].vel && !(tt == 0 && ss == 0)) { T[tt][s2] = T[tt][ss]; memset(&T[tt][ss], 0, sizeof T[tt][ss]); }
        } else if (op == 2) {                                               /* roll */
            if (tt >= 1) T[tt][ss].ratchet = (uint8_t)((3 + wg_rr(r, 4)) | ((tt == 1 ? WS_RATCH_RISE : WS_RATCH_DECAY) << 4));
        } else if (!(tt == 0 && ss == 0)) {                                 /* dropout that returns */
            if (wg_chance(r, 55)) T[tt][ss].cond = WG_COND_POOL[wg_rr(r, 2) ? 4 : 5];
            else T[tt][ss].prob = (uint8_t)(60 + wg_rr(r, 30));
        }
    }
    /* 3. polymeter: a loop cut from the core keeps its shape while it drifts against it */
    if (st == WG_IDM) {
        unsigned P = PLIST[wg_rr(r, 1u + cm * 6 / 100)], any = 0;
        uint16_t u = (uint16_t)(km | sm | gm);
        perclen = P;
        for (s = 0; s < P; s++)
            if (u & WG_BIT(s)) {
                int n = 48 + (int)wg_rr(r, 13);
                wg_set_hit(&T[3][s], (unsigned)(wg_chance(r, c->tonality) ? wg_snap(n, g->key) : n), 70 + wg_rr(r, 25));
                any = 1;
            }
        if (!any) wg_set_hit(&T[3][0], 48, 80);
        if (wg_chance(r, cm / 2)) hatlen = 15;
    } else {
        unsigned n = 2 + c->density / 30;
        for (i = 0; i < n; i++) {
            unsigned s2 = (gm & WG_BIT(i * 5 % 16)) ? (i * 5 % 16) : 1u + 2u * wg_rr(r, 8);
            int note = 45 + (int)wg_rr(r, 13);
            if (!T[3][s2].vel) wg_set_hit(&T[3][s2], (unsigned)wg_snap(note, g->key), 60 + wg_rr(r, 25));
        }
    }
    /* 4. a fill every fourth loop: the normal hits step aside (!4:4) and a tom roll takes their place (4:4) */
    if (perclen == 16 && wg_chance(r, FILL_PCT[st])) {
        for (s = 14; s < 16; s++) {
            unsigned tt;
            for (tt = 0; tt < 2; tt++) if (T[tt][s].vel) T[tt][s].cond = WS_C_N4_4;
            wg_set_hit(&T[3][s], 45 + wg_rr(r, 5) * 2, 80 + wg_rr(r, 20));
            T[3][s].cond = WS_C_4_4;
            T[3][s].ratchet = (uint8_t)((3 + wg_rr(r, 3)) | (WS_RATCH_RISE << 4));
        }
    }
    /* write the tracks that were asked for */
    for (i = 0; i < 4; i++) {
        unsigned len = i == 2 ? hatlen : (i == 3 ? perclen : 16);
        if (!(mask & WG_BIT(i)) || !wg_writable(p, i)) continue;
        wg_begin_track(&p->t[i], i, len, WS_DIV_1_16);
        wg_commit(&p->t[i], T[i], len);
    }
}

/* ---- melody ---- */
static void wg_chord_of(wg_key_t key, int root, int tone[3])
{
    tone[0] = root;
    tone[1] = wg_in_scale(root + 3, key) ? root + 3 : (wg_in_scale(root + 4, key) ? root + 4 : root + 3);
    tone[2] = wg_snap(root + 7, key);                          /* a diatonic fifth, so chords stay in the scale */
}
static const int8_t WG_PROG[4] = {0, 10, 8, 7};            /* i, bVII, bVI, v: a rise and fall that suits minor and dorian */
/* the chord root for part `i` of 4; a borrowed chord (bVI in dorian) only survives when TONALITY lets it */
static int wg_prog_root(const wg_ctx_t *g, uint32_t *r, int base, unsigned i)
{
    int n = base + g->key.root + WG_PROG[i & 3u];
    return wg_chance(r, g->c->tonality) ? wg_snap(n, g->key) : n;
}

static void wg_tidy_range(ws_step_t *m, unsigned n, unsigned ti)
{
    unsigned s;
    for (s = 0; s < n; s++) if (m[s].vel) m[s].note = (uint8_t)wg_fold_range(m[s].note, ti);
}

static void wg_gen_melody(wg_ctx_t *g, unsigned ti, unsigned Ls)
{
    ws_pattern_t *p = g->p;
    const wg_ctrl_t *c = g->c;
    uint32_t *r = &g->r;
    const unsigned st = g->style;
    ws_step_t M[64];
    unsigned w[16], used[16], n, i, s, order[16], no = 0;
    int cur, tone[3], arp = ti == 5 && (st == WG_PLAID || st == WG_2STEP || st == WG_ELECTRO);
    const ws_track_t *kick = &p->t[0], *bass = &p->t[4];

    memset(M, 0, sizeof M);
    /* onsets of statement A */
    for (s = 0; s < Ls; s++) {
        w[s] = wg_weight(ti, s, c->syncopation, r, c->chaos);
        used[s] = 0;
        if (ti == 4) {                                      /* the bass leans on the kick */
            if (kick->len && kick->step[s % kick->len].vel) w[s] += st == WG_BRAINDANCE ? 120 : 60;
        } else {                                            /* the lead takes the gaps the bass leaves */
            w[s] = bass->step[s].vel ? 4 : w[s] + 50;
        }
    }
    if (ti == 4 && kick->step[0].vel) w[0] += 1000;
    n = ti == 4 ? 5u + c->density / 25u : (arp ? Ls * 5u / 8u : 6u + c->density / 20u);
    if (n > Ls - 2) n = Ls - 2;
    if (ti != 4) { unsigned gaps = 0; for (s = 0; s < Ls; s++) gaps += !bass->step[s].vel; if (n > gaps) n = gaps ? gaps : 1; }   /* a lead never has more notes than the bass leaves gaps */
    for (i = 0; i < n; i++) {
        unsigned total = 0, pick;
        for (s = 0; s < Ls; s++) if (!used[s]) total += w[s];
        if (!total) break;
        pick = wg_rr(r, total);
        for (s = 0; s < Ls; s++) {
            if (used[s]) continue;
            if (pick < w[s]) { used[s] = 1; break; }
            pick -= w[s];
        }
    }
    for (s = 0; s < Ls; s++) if (used[s]) order[no++] = s;
    /* pitches of statement A */
    if (ti == 4) {
        int root = 36 + g->key.root;
        cur = root;
        wg_chord_of(g->key, root, tone);
        for (i = 0; i < no; i++) {
            if (i > 0) {
                if (wg_chance(r, 35)) cur = root;                                 /* pedal on the root */
                else {
                    { unsigned lp = (unsigned)wg_chance(r, c->variation / 2); cur = wg_clampi(cur + WG_POOL[st][lp][wg_rr(r, WG_POOL_N[st][lp])], 28, 55); }
                    if (wg_chance(r, c->tonality)) cur = wg_snap(cur, g->key);
                    else if (wg_chance(r, 30)) cur += wg_rr(r, 2) ? 1 : -1;           /* chromatic tension */
                }
            }
            wg_set_hit(&M[order[i]], (unsigned)cur, 92 + wg_rr(r, 16) + (order[i] % 4 == 0 ? 10 : 0));
            M[order[i]].gate = (uint8_t)(70 + wg_rr(r, 26));
        }
        if (no) M[order[no - 1]].note = (uint8_t)(wg_rr(r, 2) ? tone[0] : tone[2]);   /* land on the root or the fifth */
    } else if (arp) {
        static const int8_t SHAPE[6] = {0, 1, 2, 3, 2, 1};                         /* root 3rd 5th 8ve 5th 3rd */
        for (i = 0; i < no; i++) {
            int root = wg_prog_root(g, r, 60, order[i] * 4 / Ls), t3[3], idx = (int)((order[i] + wg_rr(r, 1)) % 6), j = SHAPE[idx];
            wg_chord_of(g->key, root, t3);
            cur = j == 3 ? t3[0] + 12 : t3[j];
            wg_set_hit(&M[order[i]], (unsigned)cur, 78 + wg_rr(r, 20) + (order[i] % 4 == 0 ? 12 : 0));
            M[order[i]].gate = (uint8_t)(45 + wg_rr(r, 25));
        }
    } else {
        int root = 60 + g->key.root, dir = 1;
        wg_chord_of(g->key, root, tone);
        cur = tone[wg_rr(r, 3)];
        for (i = 0; i < no; i++) {
            if (i > 0) {
                unsigned lp = (unsigned)wg_chance(r, c->variation / 2);
                int iv = WG_POOL[st][lp][wg_rr(r, WG_POOL_N[st][lp])];
                if (i == no / 2) dir = -1;                                      /* an arch: up, then down */
                if (iv != 0 && ((iv > 0) != (dir > 0)) && wg_chance(r, 70)) iv = -iv;
                cur = wg_clampi(cur + iv, 55, 86);
                if (wg_chance(r, c->tonality)) cur = wg_snap(cur, g->key);
                else if (wg_chance(r, 35)) cur += wg_rr(r, 2) ? 1 : -1;
            }
            wg_set_hit(&M[order[i]], (unsigned)cur, 84 + wg_rr(r, 18) + (order[i] % 4 == 0 ? 10 : 0));
            M[order[i]].gate = (uint8_t)(55 + wg_rr(r, 25));
        }
        if (no) M[order[no - 1]].note = (uint8_t)tone[wg_rr(r, 3)] + 12 * (M[order[no - 1]].note > 71);
    }
    wg_tidy_range(M, Ls, ti);
    /* statement B: the same phrase, developed */
    for (s = 0; s < Ls; s++) M[Ls + s] = M[s];
    {
        unsigned nops = 1 + c->variation / 50;
        for (i = 0; i < nops; i++) {
            unsigned op = wg_rr(r, 4);
            if (op == 0) {                                                      /* transpose */
                static const int8_t SH[5] = {2, 3, 5, -2, -4};
                int sh = SH[wg_rr(r, 5)];
                for (s = Ls; s < 2 * Ls; s++)
                    if (M[s].vel) { int nn = M[s].note + sh; M[s].note = (uint8_t)wg_fold_range(wg_chance(r, c->tonality) ? wg_snap(nn, g->key) : nn, ti); }
            } else if (op == 1) {                                               /* ornament */
                unsigned k;
                for (k = 0; k < 2; k++) {
                    unsigned s2 = Ls + wg_rr(r, Ls);
                    if (M[s2].vel) M[s2].note = (uint8_t)wg_walk(M[s2].note, ti, st, c, g->key, r, 1);
                }
            } else if (op == 2) {                                               /* nudge one onset */
                unsigned s2 = Ls + wg_rr(r, Ls), s3 = Ls + (s2 - Ls + (wg_rr(r, 2) ? 1u : Ls - 1u)) % Ls;
                if (M[s2].vel && !M[s3].vel) { M[s3] = M[s2]; memset(&M[s2], 0, sizeof M[s2]); M[s2].prob = 100; }
            } else {                                                            /* a different cadence */
                unsigned s2;
                for (s2 = 2 * Ls; s2-- > Ls;) if (M[s2].vel) {
                    int root = (ti == 4 ? 36 : 60) + g->key.root, t3[3];
                    wg_chord_of(g->key, root, t3);
                    M[s2].note = (uint8_t)wg_fold_range(t3[wg_rr(r, 3)] + (ti == 5 ? 12 * wg_rr(r, 2) : 0), ti);
                    break;
                }
            }
        }
    }
    if (wg_writable(p, ti)) {
        wg_begin_track(&p->t[ti], ti, 2 * Ls, WS_DIV_1_16);
        wg_commit(&p->t[ti], M, 2 * Ls);
    }
}

static void wg_gen_texture(wg_ctx_t *g)
{
    ws_pattern_t *p = g->p;
    uint32_t *r = &g->r;
    ws_step_t M[16];
    unsigned i, len = g->style == WG_IDM ? (unsigned)(13 - 2 * (int)wg_rr(r, 2)) : 16;
    memset(M, 0, sizeof M);
    for (i = 0; i < 3; i++) {
        unsigned s = i == 0 ? 0 : i * len / 3 + wg_rr(r, 2);
        int root = wg_prog_root(g, r, 48, i), t3[3];
        wg_chord_of(g->key, root, t3);
        wg_set_hit(&M[s % len], (unsigned)wg_fold_range(t3[wg_rr(r, 3)], 6), 70 + wg_rr(r, 20));
        M[s % len].gate = (uint8_t)(180 + wg_rr(r, 20));
    }
    if (wg_writable(p, 6)) { wg_begin_track(&p->t[6], 6, len, 9); wg_commit(&p->t[6], M, len); }
}

static void wg_gen_fx(wg_ctx_t *g)
{
    ws_pattern_t *p = g->p;
    uint32_t *r = &g->r;
    static const uint8_t LENS[4] = {7, 11, 9, 13};
    ws_step_t M[16];
    unsigned i, len = g->style == WG_PLAID ? 16 : LENS[wg_rr(r, 4)], n = 2 + g->c->density / 50;
    memset(M, 0, sizeof M);
    for (i = 0; i < n; i++) {
        unsigned s = wg_rr(r, len);
        int nn = wg_fold_range(wg_snap(60 + (int)wg_rr(r, 25), g->key), 7);
        wg_set_hit(&M[s], (unsigned)nn, 60 + wg_rr(r, 25));
        M[s].prob = (uint8_t)(55 + wg_rr(r, 40));
        if (wg_chance(r, g->c->complexity / 2)) M[s].ratchet = (uint8_t)((2 + wg_rr(r, 3)) | (WS_RATCH_DECAY << 4));
    }
    if (wg_writable(p, 7)) { wg_begin_track(&p->t[7], 7, len, WS_DIV_1_16); wg_commit(&p->t[7], M, len); }
}

static uint32_t wg_track_rng(uint32_t seed, unsigned ti) { return ws_mix(seed ^ ((ti + 1u) * 0x9E3779B1u)); }

void wg_generate(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t seed, unsigned mask)
{
    wg_ctx_t g;
    unsigned Ls = 16;
    style %= WG_STYLES;
    g.p = p; g.style = style; g.c = c; g.key = key; g.r = 0;
    if (mask == WG_ALL) {
        p->seed = seed;
        p->gswing = (uint8_t)(c->groove * 12 / 100);
    }
    {   /* bass and lead state the same length of phrase; IDM cuts it short so the two keep drifting against the drums */
        uint32_t r = wg_track_rng(seed, 9);
        if (style == WG_IDM) Ls = 16 - wg_rr(&r, 1u + c->complexity * 3 / 100);
        if (!(mask & WG_BIT(4)) && p->t[4].len >= 4 && p->t[4].len <= 32) Ls = p->t[4].len / 2;
    }
    if (mask & WG_DRUMS) { g.r = wg_track_rng(seed, 0); wg_gen_drums(&g, mask & WG_DRUMS); }
    if (mask & WG_BIT(4)) { g.r = wg_track_rng(seed, 4); wg_gen_melody(&g, 4, Ls); }
    if (mask & WG_BIT(5)) { g.r = wg_track_rng(seed, 5); wg_gen_melody(&g, 5, Ls); }
    if (mask & WG_BIT(6)) { g.r = wg_track_rng(seed, 6); wg_gen_texture(&g); }
    if (mask & WG_BIT(7)) { g.r = wg_track_rng(seed, 7); wg_gen_fx(&g); }
}

static void wg_mutate_track(ws_pattern_t *p, unsigned ti, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t *r,
                         unsigned pct, int gentle)
{
    ws_track_t *k = &p->t[ti];
    unsigned s, len = k->len;
    uint8_t moved[WS_STEPS];
    int cur;
    if (k->tflags & WS_TF_FREEZE) return;
    memset(moved, 0, sizeof moved);
    /* PCT is the share of the track's existing events that change. Moves keep the event count, so repeated
     * mutation never drifts the density: that is set by GENERATE and the DENSITY control, not by MUTATE. */
    for (s = 0; s < len; s++) {
        ws_step_t *st = &k->step[s];
        unsigned op;
        if (!st->vel || moved[s] || (st->flags & WS_F_FREEZE) || !wg_chance(r, pct)) continue;
        op = gentle ? 1 + wg_rr(r, 2) : wg_rr(r, 4);
        if (op == 0) {                                      /* relocate the hit to a likely empty position */
            unsigned t2, total = 0, pick;
            uint16_t w[WS_STEPS];
            for (t2 = 0; t2 < len; t2++) {
                int free_ = !k->step[t2].vel && !(k->step[t2].flags & WS_F_FREEZE) && !moved[t2];
                w[t2] = (uint16_t)(free_ ? wg_weight(ti, t2, c->syncopation, r, c->chaos) : 0);
                total += w[t2];
            }
            if (!total) continue;
            pick = wg_rr(r, total);
            for (t2 = 0; t2 < len; t2++) { if (pick < w[t2]) break; pick -= w[t2]; }
            cur = st->note;
            memset(st, 0, sizeof *st);
            st->prob = 100; st->note = WG_BASE_NOTE[ti];
            wg_roll_step(k, ti, t2, style, c, key, r, &cur);
            moved[t2] = 1;
        } else if (op == 1) {                               /* shift a hit one step */
            unsigned t2 = (s + (wg_rr(r, 2) ? 1u : len - 1u)) % len;
            if (!k->step[t2].vel && !(k->step[t2].flags & WS_F_FREEZE)) {
                ws_step_t tmp = *st;
                memset(st, 0, sizeof *st);
                st->prob = 100; st->note = WG_BASE_NOTE[ti];
                k->step[t2] = tmp;
                moved[t2] = 1;
            }
        } else if (op == 2) {                               /* pitch or accent */
            if (ti >= 4) st->note = (uint8_t)wg_walk(st->note, ti, style, c, key, r, 1);
            else if (ti == 3) { int n = st->note + WG_POOL[style][0][wg_rr(r, WG_POOL_N[style][0])]; st->note = (uint8_t)wg_clampi(wg_chance(r, c->tonality) ? wg_snap(n, key) : n, 36, 72); }
            else { int g = 6 + c->variation / 4; st->vel = (uint8_t)wg_clampi(st->vel + (int)wg_rr(r, 2u * g + 1u) - g, 25, 127); }
        } else if (!(ti == 0 && s == 0)) {                  /* wg_chance, condition, ratchet or timing */
            switch (wg_rr(r, 4)) {
            case 0: st->prob = wg_chance(r, 50) ? 100 : (uint8_t)(40 + wg_rr(r, 60)); break;
            case 1: st->cond = wg_chance(r, 40) ? 0 : WG_COND_POOL[wg_rr(r, 7)]; break;
            case 2: st->ratchet = wg_chance(r, 50) ? 0 : (uint8_t)((2 + wg_rr(r, 3)) | (WS_RATCH_DECAY << 4)); break;
            default: { int g = 4 + c->groove * 12 / 100; st->micro = (int8_t)((int)wg_rr(r, 2u * g + 1u) - g); } break;
            }
        }
    }
}

void wg_mutate(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t seed, unsigned mask,
               unsigned pct)
{
    unsigned t;
    style %= WG_STYLES;
    if (pct >= 100) { wg_generate(p, style, c, key, seed, mask); return; }
    for (t = 0; t < WS_TRACKS; t++) {
        uint32_t r = wg_track_rng(seed ^ 0x5EED5u, t);
        if (mask & (1u << t)) wg_mutate_track(p, t, style, c, key, &r, pct, 0);
    }
}

void wg_evolve(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t *state)
{
    unsigned t, pct = c->evolution / 6u;
    uint32_t seed = ws_mix(*state ^ 0xE70Fu);
    (*state)++;
    style %= WG_STYLES;
    if (!pct) return;
    for (t = 0; t < WS_TRACKS; t++) {
        uint32_t r = wg_track_rng(seed, t);
        wg_mutate_track(p, t, style, c, key, &r, pct, 1);
    }
}
