/* AXIOM: tools/ax_fuzz.c - scrambles 300 projects, sanitizes, plays and draws each (a computer test, not firmware).
 *   gcc -O1 -fsanitize=address,undefined -fno-sanitize=shift -Ifirmware/src -o ax_fuzz tools/ax_fuzz.c -lm && ./ax_fuzz */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define AX_HOST 1
#define AX_POOL
#define AX_VERSION "fuzz"
#define RING_PUBLISH() ((void)0)
static volatile uint32_t fm1_ms, eng_us_last = 1100;
static volatile uint8_t eng_run = 1;
#include "axiom/ax_tables.h"
#include "axiom/ax_fonts.h"
#include "axiom/ax_dsp.h"
#include "axiom/ax_gfx.c"
#include "axiom/ax_engines.c"
#include "axiom/ax_core.c"
#include "axiom/ax_ui.c"
static int32_t L[128], R[128];
int main(void)
{
    int it, pg, sc, b;
    srand(7);
    set_load(); proj_default(); theme_apply(); wt_init(); master_init();
    ui_boot(0);
    for (it = 0; it < 300; it++) {
        uint8_t *p = (uint8_t *)&P;
        uint32_t i, v;
        for (i = 0; i < sizeof P; i++) p[i] = (uint8_t)rand();
        proj_sanitize();
        for (i = 0; i < NT; i++) {
            trk_p_t *t = &P.t[i];
            if (t->eng >= NENG || t->steps < 1 || t->steps > 32 || t->pulses > t->steps || t->rot >= t->steps ||
                t->apulses > t->pulses || t->div > 7 || t->ftype >= FT_N || t->fx_type >= FX_N || t->move >= MV_N ||
                t->lfo[0].shape >= LS_N || t->lfo[0].rate >= LR_N || t->lfo[0].dest >= PD_N || !pd_ok(1, t->lfo[1].dest) || t->a_type >= ET_N || t->f_type >= ET_N || t->evo_target >= EV_N ||
                t->base < 12 || t->base > 96 || t->oct < -3 || t->oct > 3 || t->cut > 127 || t->a_rel > 127)
                { printf("OUT OF RANGE it %d track %u: eng %u steps %u pulses %u rot %u acc %u div %u ft %u fx %u mv %u ls %u lr %u d0 %u d1 %u at %u ft %u et %u base %u oct %d cut %u rel %u\n", it, i, t->eng,t->steps,t->pulses,t->rot,t->apulses,t->div,t->ftype,t->fx_type,t->move,t->lfo[0].shape,t->lfo[0].rate,t->lfo[0].dest,t->lfo[1].dest,t->a_type,t->f_type,t->evo_target,t->base,t->oct,t->cut,t->a_rel); return 1; }
        }
        if (P.scale >= SC_N || P.dly_time > 7 || P.dly_mode >= DM_N || P.bpm < 40 || P.bpm > 240)
            { printf("GLOBAL OUT OF RANGE it %d\n", it); return 1; }
        changed();
        for (v = 0; v <= NT; v++) voice_init(v);
        rq.run = 1; rq.start_req = 1;
        pf.on = (uint16_t)rand(); pf.buf = (uint8_t)(rand() % 17); pf.amt = (uint8_t)(rand() % 101); pf.rate = (uint8_t)(rand() % 3); pf.mix = (uint8_t)(rand() % 101);
        PBANK[it & 15] = P; if (it & 1) pat_next = (uint8_t)(rand() & 15); chain_n = (uint8_t)(rand() % 17); chain_on = (uint8_t)(it & 2); for (i = 0; i < 16; i++) chain[i] = (uint8_t)(rand() & 15);
        for (b = 0; b < 400; b++) { fm1_ms += 3; ax_render(L, R, 128); if (pf.buf && (b & 63) == 0) pf.buf = (uint8_t)(rand() % 17); }
        for (pg = 0; pg < PG_N; pg++) for (sc = 0; sc < PG_SECTS[pg]; sc++) { ui.page = pg; ui.sect[pg] = sc; g_begin(); ui_draw(); }
        for (b = 1; b <= 4; b++) { ui.ov = (uint8_t)b; ui.dest_grp = (uint8_t)(it % G_N); ui.dest_sel = (uint8_t)(it % PD_N); g_begin(); ui_draw(); }
        ui.ov = 0;
        for (b = 0; b < 27; b++) { ui.page = (uint8_t)(b & 1 ? PG_HOME : PG_EDIT); ui.oct = (int8_t)(it % 5 - 2); ui_key((uint32_t)b, 1); ui_key((uint32_t)b, 0); }
    }
    printf("fuzz ok: 300 random patterns sanitized, played and drawn\n");
    return 0;
}
