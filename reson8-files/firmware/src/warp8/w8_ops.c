/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8: what the generator does from the main loop (new pattern, new kit, mutate, evolve). A separate file because it needs
 * eng_run, which ax_audio.c declares: in the single translation unit this comes after ax_audio.c, the core before it. */

/* ===================================================================== generator operations (main loop)
 * The pattern is built beside the playing one and swapped in; the kit is built a track at a time. */
static ws_pattern_t w8_gtmp AX_POOL;
static uint8_t gen_dirty;                                          /* set when the project changed */
static void wdt_yield(void) { fm1_wdt_feed(); }
static uint32_t scope_mask(uint32_t w8_scope, uint32_t trk)           /* 0 ALL, 1 DRUMS, 2 MELODY, 3 THIS TRACK */
{
    return w8_scope == 0u ? WG_ALL : w8_scope == 1u ? WG_DRUMS : w8_scope == 2u ? (WG_MELODY | 0x40u | 0x80u) : (1u << trk);
}
static void pat_install(ws_pattern_t *to, const ws_pattern_t *src)      /* (the song may have moved on to another pattern while this one was being made) */
{
    uint8_t run = eng_run;
    eng_run = 0;
    *to = *src;
    if (to == w8_pat) seq_restart();
    eng_run = run;
}
/* In the 6 DRUM + 2 VA template track 7 plays a bass part and track 8 a texture part, so the generator works on them in a scratch
 * pattern, in the places where it writes those parts (5 and 7), next to the project's own kick. Freeze, mute and solo travel with the track. */
static ws_pattern_t w8_gva AX_POOL;
#define VA_BITS ((1u << TRK_MONO) | (1u << TRK_POLY))
static uint32_t va_parts_in(const ws_pattern_t *p, uint32_t mask)                 /* returns the generator's mask for them (0: nothing to do) */
{
    if (P.tmpl != TP_6DRUM_2VA || !(mask & VA_BITS)) return 0;
    w8_gva = *p;
    w8_gva.t[4] = p->t[TRK_MONO];
    w8_gva.t[6] = p->t[TRK_POLY];
    return (mask >> TRK_MONO & 1u ? 1u << 4 : 0u) | (mask >> TRK_POLY & 1u ? 1u << 6 : 0u);
}
static void va_parts_out(ws_pattern_t *p, uint32_t m)
{
    if (m >> 4 & 1u) p->t[TRK_MONO] = w8_gva.t[4];
    if (m >> 6 & 1u) p->t[TRK_POLY] = w8_gva.t[6];
}
static uint32_t drum_mask(uint32_t mask) { return P.tmpl == TP_6DRUM_2VA ? mask & ~VA_BITS : mask; }
/* the mono line answers the drum-engine bass: where both would hit, the bass on track 5 keeps the step */
static void va_bass_gaps(ws_pattern_t *p)
{
    ws_track_t *m = &p->t[TRK_MONO];
    const ws_track_t *b = &p->t[4];
    uint32_t s, left = 0;
    if (m->tflags & WS_TF_FREEZE || b->div != m->div || !b->len) return;
    for (s = 0; s < m->len; s++) left += m->step[s].vel && !b->step[s % b->len].vel;
    if (left < 2u) return;                                                        /* it would leave too little to hear */
    for (s = 0; s < m->len; s++)
        if (m->step[s].vel && !(m->step[s].flags & WS_F_FREEZE) && b->step[s % b->len].vel) { m->step[s].vel = 0; m->step[s].lock = 0; }
}
static void do_gen_pattern(uint32_t mask)
{
    wg_key_t key = {P.root, P.scale};
    ws_pattern_t *to = w8_pat;
    uint32_t m;
    w8_gtmp = *to;
    wg_generate(&w8_gtmp, P.style, &P.ctrl, key, P.seed, drum_mask(mask));
    if (mask == WG_ALL) { w8_gtmp.seed = P.seed; w8_gtmp.gswing = (uint8_t)(P.ctrl.groove * 12 / 100); }     /* what the generator sets when it writes everything */
    m = va_parts_in(&w8_gtmp, mask);
    if (m) {
        wg_generate(&w8_gva, P.style, &P.ctrl, key, P.seed ^ 0x5A17u, m);
        va_parts_out(&w8_gtmp, m);
        if (m >> 4 & 1u) va_bass_gaps(&w8_gtmp);
    }
    pat_install(to, &w8_gtmp);
    rates_update();
}
static void do_gen_kit(uint32_t mask)
{
    uint32_t t;
    wv_params_t tmp;
    wvg_yield = wdt_yield;
    for (t = 0; t < NT; t++) {
        if (!(mask >> t & 1u) || (PAT.t[t].tflags & WS_TF_FREEZE)) continue;
        if (tmpl_eng(t)) wvg_generate_va(&tmp, trk_role(t), P.style, P.kit_seed + t * 31u); else wvg_generate(&tmp, t, P.style, P.kit_seed + t * 31u);
        tmp.pan = P.kit[t].pan; tmp.send_a = P.kit[t].send_a; tmp.send_b = P.kit[t].send_b;
        P.kit[t] = tmp;
    }
}
static void do_mutate_pattern(uint32_t mask, uint32_t pct)
{
    wg_key_t key = {P.root, P.scale};
    uint32_t m;
    ws_pattern_t *to = w8_pat;
    w8_gtmp = *to;
    P.seed = P.seed * 1664525u + 1013904223u;
    if (pct >= 100u) { do_gen_pattern(mask); return; }                           /* all of it: a new pattern */
    m = va_parts_in(&w8_gtmp, mask);
    wg_mutate(&w8_gtmp, P.style, &P.ctrl, key, P.seed, drum_mask(mask), pct);
    if (m) { wg_mutate(&w8_gva, P.style, &P.ctrl, key, P.seed ^ 0x5A17u, m, pct); va_parts_out(&w8_gtmp, m); }
    pat_install(to, &w8_gtmp);
}
static void do_mutate_kit(uint32_t mask, uint32_t pct)
{
    uint32_t t;
    wvg_yield = wdt_yield;
    P.kit_seed = P.kit_seed * 1664525u + 1013904223u;
    for (t = 0; t < NT; t++) {
        wv_params_t tmp = P.kit[t];
        if (!(mask >> t & 1u) || (PAT.t[t].tflags & WS_TF_FREEZE)) continue;
        if (tmpl_eng(t)) wvg_mutate_va(&tmp, trk_role(t), P.style, P.kit_seed + t, pct); else wvg_mutate(&tmp, t, P.style, P.kit_seed + t, pct);
        tmp.pan = P.kit[t].pan; tmp.send_a = P.kit[t].send_a; tmp.send_b = P.kit[t].send_b;
        P.kit[t] = tmp;
    }
}
static uint32_t w8_evolve_state;
static void do_evolve(ws_pattern_t *to, uint32_t times)            /* drifts a pattern that is not playing */
{
    wg_key_t key = {P.root, P.scale};
    w8_gtmp = *to;
    while (times--) {
        uint32_t st = w8_evolve_state ^ 0x5A17u, m = va_parts_in(&w8_gtmp, WG_ALL);
        wg_evolve(&w8_gtmp, P.style, &P.ctrl, key, &w8_evolve_state);
        if (m) { wg_evolve(&w8_gva, P.style, &P.ctrl, key, &st); va_parts_out(&w8_gtmp, m); }
        wdt_yield();
    }
    *to = w8_gtmp;
}
/* to pattern n: now when stopped, at the next bar line when playing */
static void pat_go(uint32_t n)
{
    if (rq.run) { pat_req = n == P.cur_pat ? 0xFFu : (uint8_t)n; return; }
    pat_req = 0xFF;
    pat_point(n);
    seq_restart();
}
/* EVOLVE TO NEXT: a drifted copy of this pattern in the next empty one, which plays from the next bar on. Returns it, or NPAT when all sixteen are in use. */
static uint32_t do_evolve_next(uint32_t pct)
{
    uint32_t k, n = NPAT;
    uint32_t from = pat_req < NPAT ? pat_req : P.cur_pat;
    for (k = 1; k < NPAT; k++) if (!pat_used(&BANK[(from + k) % NPAT])) { n = (from + k) % NPAT; break; }
    if (n == NPAT) return n;
    {   /* from the pattern that will be playing (two presses before the bar: a chain, not twice the same copy), and it has to come out different */
        const ws_pattern_t *src = pat_req < NPAT ? &BANK[pat_req] : &PAT;
        uint32_t tries;
        BANK[n] = *src;
        for (tries = 0; tries < 8u; tries++) {
            do_evolve(&BANK[n], 1u + pct / 6u);
            if (memcmp(BANK[n].t, src->t, sizeof src->t)) break;
        }
        if (tries == 8u) {                           /* some patterns (one hit, a long held note) give evolving nothing to move: a light mutation instead */
            wg_key_t key = {P.root, P.scale};
            wg_mutate(&BANK[n], P.style, &P.ctrl, key, P.seed ^ w8_evolve_state, drum_mask(WG_ALL), 25u);
        }
    }
    pat_go(n);
    return n;
}

/* another template: fresh stock sounds on every track. The steps, the mix bus and the modulation stay as they are. */
static void do_template(uint32_t tp)
{
    uint8_t run = eng_run;
    uint32_t t;
    eng_run = 0;
    P.tmpl = (uint8_t)(tp < TP_N ? tp : 0u);
    for (t = 0; t < NT; t++) { kit_stock(t); V[t][0].active = 0; V[t][1].active = 0; w8_valast[t] = -1; }
    for (t = 0; t < NVA; t++) VAV[t].active = 0;
    eng_run = run;
}

/* RANDOMIZE EVERYTHING can reshuffle the modulation too: LFOs, envelopes and a handful of matrix routes (asked first; the default keeps yours) */
static void do_mod_random(void)
{
    uint32_t r = P.seed ^ 0x9E3779B9u, i, n, t;
    static const uint8_t DST[] = {MD_CUT, MD_CUT, MD_PAN, MD_SENDA, MD_SENDB, MD_DRIVE, MD_FM, MD_ECOLOR, MD_RES, MD_PITCH, MD_LEVEL};
    static const uint8_t SRC[] = {MS_LFO1, MS_LFO2, MS_LFO3, MS_LFO4, MS_ENV1, MS_ENV2, MS_RND, MS_VEL};
    memset(P.mod, 0, sizeof P.mod);
    memset(P.gmod, 0, sizeof P.gmod);
    for (i = 0; i < MOD_SLOTS; i++) P.gmod[i].dst = MD_DTIME;
    for (i = 0; i < NLFO; i++) {
        lfo_t *l = &P.lfo[i];
        l->shape = (uint8_t)(ws_rand(&r) % LS_N);
        l->rate = (uint8_t)(10u + ws_rand(&r) % 70u);
        l->clk = (uint8_t)(ws_rand(&r) % 2u);
        l->sync = (uint8_t)(3u + ws_rand(&r) % 7u);
        l->depth = (uint8_t)(40u + ws_rand(&r) % 61u);
        l->restart = (uint8_t)(ws_rand(&r) % 2u);
    }
    for (i = 0; i < NGENV; i++) {
        genv_t *g = &P.genv[i];
        g->on = (uint8_t)(i == 0u || ws_rand(&r) % 2u);
        g->att = (uint8_t)(ws_rand(&r) % 30u); g->hold = (uint8_t)(ws_rand(&r) % 30u); g->dec = (uint8_t)(15u + ws_rand(&r) % 60u);
        g->mask = (uint8_t)(ws_rand(&r) | 1u); g->amp = 0;                 /* they modulate; they never gate a level on their own */
    }
    n = 4u + ws_rand(&r) % 3u;
    for (i = 0; i < n; i++) {
        mslot_t *m = &P.mod[i];
        uint32_t amt = 15u + ws_rand(&r) % 46u;
        m->src = SRC[ws_rand(&r) % (sizeof SRC)];
        m->dst = DST[ws_rand(&r) % (sizeof DST)];
        m->trk = (uint8_t)(ws_rand(&r) % 3u ? 8u : ws_rand(&r) % NT);
        if (m->dst == MD_PITCH) amt = 6u + amt % 10u;
        if (m->dst == MD_LEVEL) amt = 10u + amt % 25u;
        m->amt = (int8_t)(ws_rand(&r) & 1u ? (int32_t)amt : -(int32_t)amt);
        if (m->dst == MD_CUT || m->dst == MD_RES)                         /* a filter has to be on for these to do anything */
            for (t = 0; t < NT; t++)
                if ((m->trk >= 8u || m->trk == t) && !P.kit[t].flt_type) { P.kit[t].flt_type = 1; P.kit[t].flt_cut = 70; }
    }
    mod_refresh();
}
