/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 step sequencer core. See warp_seq.h. */
#include "warp_seq.h"
#include "w8_compat.h"

const uint16_t WS_DIV_TICKS[WS_DIVS] = {60, 80, 96, 120, 160, 192, 240, 320, 384, 480, 640, 960, 1920, 3840};
const char *const WS_DIV_NAME[WS_DIVS] = {"1/64", "1/48", "1/40", "1/32", "1/24", "1/20", "1/16",
                                          "1/12", "1/10", "1/8", "1/6", "1/4", "1/2", "1/1"};
const char *const WS_COND_NAME[WS_C_N] = {"ALWAYS", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4",
                                          "3:4", "4:4", "FILL", "!FILL", "FIRST", "!FIRST", "PRE", "!PRE", "!4:4", "8:8", "!8:8"};

uint32_t ws_mix(uint32_t x)
{
    x += 0x9E3779B9u;
    x ^= x >> 16; x *= 0x85EBCA6Bu;
    x ^= x >> 13; x *= 0xC2B2AE35u;
    x ^= x >> 16;
    return x ? x : 0x1u;
}

uint32_t ws_rand(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    *s = x;
    return x;
}

void ws_pattern_init(ws_pattern_t *p)
{
    unsigned t, s;
    memset(p, 0, sizeof *p);
    p->seed = 1;
    for (t = 0; t < WS_TRACKS; t++) {
        ws_track_t *k = &p->t[t];
        k->len = 16;
        k->div = WS_DIV_1_16;
        k->enabled = t < 4;
        k->seed = ws_mix(t + 1u);
        for (s = 0; s < WS_STEPS; s++) {
            k->step[s].note = 60;
            k->step[s].prob = 100;
        }
    }
}

unsigned ws_swing_total(const ws_pattern_t *p, unsigned track)
{
    unsigned s = (unsigned)p->gswing + p->t[track].swing;
    return s > WS_SWING_MAX ? WS_SWING_MAX : s;
}

unsigned ws_pattern_used_steps(const ws_pattern_t *p)
{
    unsigned t, s, n = 0;
    for (t = 0; t < WS_TRACKS; t++)
        for (s = 0; s < p->t[t].len; s++)
            n += p->t[t].step[s].vel != 0;
    return n;
}

void ws_start(ws_t *w, const ws_pattern_t *p, ws_cb cb, void *ctx)
{
    unsigned t;
    memset(w, 0, sizeof *w);
    w->p = p;
    w->cb = cb;
    w->ctx = ctx;
    for (t = 0; t < WS_TRACKS; t++) {
        w->r[t].rng = ws_mix(p->seed ^ ws_mix(p->t[t].seed + t));
        w->r[t].pre = 1;
    }
}

static int ws_cond_pass(const ws_pattern_t *p, ws_trk_run_t *r, uint32_t cycle, unsigned cond)
{
    unsigned c = (unsigned)cycle;
    int ok;
    switch (cond) {
    case WS_C_1_2: case WS_C_2_2: ok = (c % 2u) == cond - WS_C_1_2; break;
    case WS_C_1_3: case WS_C_2_3: case WS_C_3_3: ok = (c % 3u) == cond - WS_C_1_3; break;
    case WS_C_1_4: case WS_C_2_4: case WS_C_3_4: case WS_C_4_4: ok = (c % 4u) == cond - WS_C_1_4; break;
    case WS_C_FILL: ok = p->fill != 0; break;
    case WS_C_NOTFILL: ok = p->fill == 0; break;
    case WS_C_FIRST: ok = c == 0; break;
    case WS_C_NOTFIRST: ok = c != 0; break;
    case WS_C_N4_4: ok = (c % 4u) != 3u; break;
    case WS_C_8_8: ok = (c % 8u) == 7u; break;
    case WS_C_N8_8: ok = (c % 8u) != 7u; break;
    case WS_C_PRE: ok = r->pre; break;
    case WS_C_NOTPRE: ok = !r->pre; break;
    default: return 1;
    }
    r->pre = ok;                    /* every conditional step updates PRE; ALWAYS does not */
    return ok;
}

static void ws_q_push(ws_trk_run_t *r, const ws_event_t *e)
{
    unsigned i;
    for (i = 0; i < WS_QCAP; i++)
        if (!r->used[i]) { r->q[i] = *e; r->used[i] = 1; r->nq++; return; }
    /* queue full: drop the hit (only possible with extreme micro/ratchet overlap) */
}

/* decide what the step at r->idx does, queue its hits, move the grid on to the next step */
static void ws_prep(ws_t *w, unsigned ti)
{
    const ws_pattern_t *p = w->p;
    const ws_track_t *k = &p->t[ti];
    ws_trk_run_t *r = &w->r[ti];
    const ws_step_t *s = &k->step[r->idx];
    uint32_t steplen = WS_DIV_TICKS[k->div % WS_DIVS];
    uint32_t grid = r->prep_grid, abs_step = r->abs_step, cycle = r->cycle;   /* the pass this step belongs to */
    unsigned step_idx = r->idx;
    int pass = 0;

    r->idx++; r->abs_step++; r->prep_grid += steplen;
    if (r->idx >= k->len) { r->idx = 0; r->cycle++; }
    if (!k->enabled || !s->vel)
        return;
    pass = ws_cond_pass(p, r, cycle, s->cond);
    ws_smod_t m;
    m.hits = s->ratchet & 15u; m.prob = s->prob; m.vel = s->vel; m.gate = s->gate ? s->gate : 50;
    if (m.hits < 1) m.hits = 1;
    if (w->mod) w->mod(w->ctx, ti, &m);
    if (pass && m.prob < 100)
        pass = (int32_t)(ws_rand(&r->rng) % 100u) < m.prob;
    if (!pass)
        return;
    {
        int32_t fire = (int32_t)grid;
        unsigned hits = (unsigned)m.hits, shape = (s->ratchet >> 4) & 3u, i;
        uint32_t sub, gate_pct = (uint32_t)m.gate;
        ws_event_t e;
        if (abs_step & 1u)                                  /* swing delays every second step of the track's own grid */
            fire += (int32_t)(steplen * ws_swing_total(p, ti) / 50u);
        fire += (int32_t)steplen * s->micro / 100;
        if (fire < (int32_t)w->now) fire = (int32_t)w->now;
        if (hits < 1) hits = 1;
        if (hits > 8) hits = 8;
        sub = steplen / hits;
        memset(&e, 0, sizeof e);
        e.track = (uint8_t)ti; e.note = s->note; e.step = (uint8_t)step_idx; e.hits = (uint8_t)hits; e.chord = (uint8_t)(s->flags >> WS_F_CHORD_SHIFT);
        if (s->lock && s->lock < WS_LOCKS) {
            uint32_t q;
            for (q = 0; q < WS_NLOCK; q++) { e.lp[q] = k->lock[s->lock].p[q]; e.lv[q] = k->lock[s->lock].v[q]; }
        }
        for (i = 0; i < hits; i++) {
            uint32_t v = (uint32_t)m.vel;
            if (hits > 1 && shape == WS_RATCH_DECAY) v = v * (hits - i) / hits;
            else if (hits > 1 && shape == WS_RATCH_RISE) v = v * (i + 1u) / hits;
            e.vel = (uint8_t)(v ? v : 1u);
            e.hit = (uint8_t)i;
            e.tick = (uint32_t)fire + i * sub;
            e.gate_ticks = ((hits > 1 ? sub : steplen) * gate_pct) / 100u;
            if (!e.gate_ticks) e.gate_ticks = 1;
            ws_q_push(r, &e);
        }
    }
}

void ws_tick(ws_t *w)
{
    unsigned t, i, any_solo = 0;
    const ws_pattern_t *p = w->p;
    for (t = 0; t < WS_TRACKS; t++) any_solo |= p->t[t].solo;
    for (t = 0; t < WS_TRACKS; t++) {
        ws_trk_run_t *r = &w->r[t];
        const ws_track_t *k = &p->t[t];
        uint32_t steplen = WS_DIV_TICKS[k->div % WS_DIVS];
        /* look half a step ahead so a negative microtiming offset can still be honoured */
        while (w->now + steplen / 2u >= r->prep_grid)
            ws_prep(w, t);
        for (i = 0; r->nq && i < WS_QCAP; i++) {
            if (r->used[i] && r->q[i].tick <= w->now) {
                if (!k->mute && (!any_solo || k->solo) && w->cb)
                    w->cb(w->ctx, &r->q[i]);
                r->used[i] = 0;
                r->nq--;
            }
        }
    }
    w->now++;
}
