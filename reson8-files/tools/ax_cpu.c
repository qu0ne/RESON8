/* SPDX-License-Identifier: GPL-3.0-only
 * AXIOM for the FM-1: the processor-load estimate. Built for rv32im and counted by Kitten Rack's tools/cpu/rv32.mjs,
 * whose cycles-per-microsecond scale was calibrated on patches measured on a real FM-1 (us = cycles / 233.4 + 23 per
 * 128-sample block of 2901 us). An estimate, not a measurement: the FM-1's own DSP % (HOME > MASTER) is the truth. */
#include <stdint.h>
#define AX_HOST 1
#define AX_POOL
#define AX_VERSION "cpu"
#define RING_PUBLISH() ((void)0)
static volatile uint32_t fm1_ms, eng_us_last;
static volatile uint8_t eng_run = 1;
void *memcpy(void *d, const void *s, unsigned long n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned long n) { char *a = d; while (n--) *a++ = (char)c; return d; }
static inline long host(long n, long a, long b, long c)
{
    register long a0 __asm__("a0") = a, a1 __asm__("a1") = b, a2 __asm__("a2") = c, a7 __asm__("a7") = n;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
    return a0;
}
#include "axiom/ax_tables.h"
#include "axiom/ax_dsp.h"
#include "axiom/ax_engines.c"
#include "axiom/ax_core.c"
static int32_t L[128], R[128];
int main(void)
{
    uint32_t e, b, c, v;
    int32_t out[CH];
    proj_default();
    wt_init();
    master_init();
    for (v = 0; v <= NT; v++) voice_init(v);
    rates_update();
    masks_update();
    /* one voice, each engine: 6 blocks after a note starts */
    for (e = 0; e < NENG; e++) {
        trk_p_t t = P.t[3];
        t.eng = (uint8_t)e; t.a_type = ET_ADSR; t.a_sus = 100; t.fx_type = FX_CHORUS; t.fx_mix = 50;
        P.t[0] = t;
        voice_init(0);
        voice_controls(0, &t);
        note_on(0, &t, 48, 1);
        V[0].gate_left = 1 << 30;
        for (b = 0; b < 6u; b++) {
            host(2, 6, 0, 0);
            voice_controls(0, &t);
            for (c = 0; c < 8u; c++) voice_run(0, out);
            host(2, 7, 0, 0);
        }
    }
    /* the master bus alone (no voice playing) */
    proj_default();
    for (v = 0; v <= NT; v++) voice_init(v);
    rates_update(); masks_update();
    for (v = 0; v < NT; v++) P.t[v].mute = 1;
    rq.run = 0;
    for (b = 0; b < 6u; b++) { host(2, 6, 0, 0); ax_render(L, R, 128); host(2, 7, 0, 0); }
    /* the default set running */
    proj_default();
    for (v = 0; v <= NT; v++) voice_init(v);
    rates_update(); masks_update();
    rq.run = 1; rq.start_req = 1;
    for (b = 0; b < 300u; b++) { host(2, 6, 0, 0); ax_render(L, R, 128); host(2, 7, 0, 0); }
    /* the default set with PERFORM's heaviest pair on: OCT DOWN and the LP sweep */
    pf.on = (1u << PF_OCTDN) | (1u << PF_LP); pf.buf = PF_OCTDN + 1u;
    for (b = 0; b < 300u; b++) { host(2, 6, 0, 0); ax_render(L, R, 128); host(2, 7, 0, 0); }
    pf.on = 0; pf.buf = 0;
    /* worst case: six heavy engines all sounding, with inserts, sends and the reverb */
    {
        static const uint8_t HEAVY[6] = {E_MODAL, E_HARM, E_FMC, E_CHORDS, E_STRMACH, E_SPEECH};
        for (v = 0; v < NT; v++) {
            P.t[v].eng = HEAVY[v]; P.t[v].fx_type = FX_CHORUS; P.t[v].fx_mix = 50; P.t[v].a_type = ET_ADSR; P.t[v].a_sus = 100;
            P.t[v].ftype = FT_LP24; P.t[v].snd_a = 40; P.t[v].snd_b = 40;
            P.t[v].lfo[0].dest = PD_CUT; P.t[v].lfo[0].depth = 30; P.t[v].lfo[1].dest = PD_HARM; P.t[v].lfo[1].depth = 20;
            voice_init(v);
            V[v].pend_gate = 1 << 30;
            note_on(v, &P.t[v], 48 + (int32_t)v * 3, 1);
        }
        rq.run = 0;
        for (b = 0; b < 12u; b++) { host(2, 6, 0, 0); ax_render(L, R, 128); host(2, 7, 0, 0); }
    }
    return 0;
}
__attribute__((naked, section(".text.start"))) void _start(void)
{
    __asm__ volatile("li sp, 0x00f00000\n call main\n li a7, 93\n ecall\n");
}
