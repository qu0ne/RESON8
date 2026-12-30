/* SPDX-License-Identifier: GPL-3.0-only
 * AXIOM for the FM-1: runs the firmware's own engines, sequencer, master bus and pages on a computer (the same source
 * files, included), writes the screens as images and the sound as WAV files, and checks every engine.
 *   gcc -O1 -Ifirmware/src -o ax_preview tools/ax_preview.c && ./ax_preview OUTDIR                              */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define AX_HOST 1
#define AX_POOL
#define AX_VERSION "v0.2.1"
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

static const char *dir = ".";
static void shot(const char *name)
{
    char p[256];
    FILE *f;
    uint32_t i;
    g_begin();
    ui_draw();
    snprintf(p, sizeof p, "%s/%s.ppm", dir, name);
    f = fopen(p, "wb");
    fprintf(f, "P6\n%d %d\n255\n", GW, GH);
    for (i = 0; i < GW * GH; i++) {
        uint16_t c = g_be(gfb[i]);
        uint8_t px[3] = {(uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)((c << 3) & 0xF8)};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}
static void shot_splash(const char *name)
{
    char p[256];
    FILE *f;
    uint32_t i;
    ax_splash();
    snprintf(p, sizeof p, "%s/%s.ppm", dir, name);
    f = fopen(p, "wb");
    fprintf(f, "P6\n%d %d\n255\n", GW, GH);
    for (i = 0; i < GW * GH; i++) {
        uint16_t c = g_be(gfb[i]);
        uint8_t px[3] = {(uint8_t)((c >> 8) & 0xF8), (uint8_t)((c >> 3) & 0xFC), (uint8_t)((c << 3) & 0xF8)};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}

static FILE *wav;
static uint32_t wav_n;
static int32_t L[128], R[128];
static long clip_n, nsamp;
static double sumsq;
static int32_t peak;
static void wav_open(const char *name)
{
    char p[256];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    wav = fopen(p, "wb");
    fseek(wav, 44, SEEK_SET);
    wav_n = 0;
}
static void wav_close(void)
{
    uint32_t v;
    uint16_t h;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav); v = 36 + wav_n * 4; fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav); v = 16; fwrite(&v, 4, 1, wav);
    h = 1; fwrite(&h, 2, 1, wav); h = 2; fwrite(&h, 2, 1, wav);
    v = 44118; fwrite(&v, 4, 1, wav); v = 44118 * 4; fwrite(&v, 4, 1, wav);
    h = 4; fwrite(&h, 2, 1, wav); h = 16; fwrite(&h, 2, 1, wav);
    fwrite("data", 1, 4, wav); v = wav_n * 4; fwrite(&v, 4, 1, wav);
    fclose(wav);
    wav = 0;
}
static void run(uint32_t blocks)
{
    uint32_t b, i;
    for (b = 0; b < blocks; b++) {
        ax_render(L, R, 128);
        for (i = 0; i < 128; i++) {
            int32_t l = L[i] >> 1, r = R[i] >> 1, a = l < 0 ? -l : l;
            if (a > peak) peak = a;
            if (a >= 32700) clip_n++;
            sumsq += (double)l * l;
            nsamp++;
            if (wav) {
                int16_t s[2] = {(int16_t)l, (int16_t)r};
                fwrite(s, 2, 2, wav);
                wav_n++;
            }
        }
        fm1_ms += 3;
        if ((b & 7u) == 0u) {                    /* the main loop's work, now and then */
            ui_frame_logic();
        }
    }
}
static void report(const char *what)
{
    double rms = nsamp ? sumsq / (double)nsamp : 0;
    double r = 0;
    int k;
    r = rms;
    for (k = 0; k < 30 && r > 0; k++) r = 0.5 * (r + rms / r);
    printf("%-36s peak %6d  rms %7.1f (%5.1f dBFS)  clipped %ld\n", what, peak, r, r > 0 ? 20 * __builtin_log10(r / 32768) : -99.0, clip_n);
    peak = 0; sumsq = 0; nsamp = 0; clip_n = 0;
}
static void turn(int enc, int clicks) { int32_t st[7] = {0}; st[enc] = clicks; ui_knobs(st); }
static void press(uint32_t btn) { ui_buttons(1u << btn, 0); ui_buttons(0, 1u << btn); }

static void key(uint32_t k) { ui_key(k, 1); ui_key(k, 0); }
static const uint8_t W16[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
/* PATTERN and PERFORM: switching on the bar, a chain, every effect held for a while (a WAV) */
static void test_pattern_perform(void)
{
    uint32_t b, k, sw_tick = 0, prev = pat_cur;
    printf("--- patterns\n");
    proj_default(); pattern_loaded();
    for (k = 0; k < 16u; k++) PBANK[k] = P;
    ui.bank_used = 0x7;
    grng = 99; gen_all(); PBANK[1] = P; P.bpm = 90; PBANK[1].bpm = 90;   /* pattern 2: other sounds, 90 BPM */
    grng = 7; gen_all(); PBANK[2] = P;
    P = PBANK[0]; P.bpm = 124; pat_cur = 0; pattern_loaded();
    ui.page = PG_HOME; ui.sect[PG_HOME] = 1;
    set_run(1);
    run(300);
    key(W16[1]);                                 /* pattern 2, queued */
    printf("  queued: next %u, still playing %u\n", pat_next + 1, pat_cur + 1);
    for (b = 0; b < 2000u && pat_cur == prev; b++) { ax_render(L, R, 128); fm1_ms += 3; if (pat_cur != prev) sw_tick = ticks; }
    ui_frame_logic();
    printf("  switched to %u at tick %u (a bar is 96: %s), BPM %u (kept from pattern 1)\n", pat_cur + 1, sw_tick - 1,
           (sw_tick - 1) % 96u == 0u ? "on the bar" : "OFF THE BAR", P.bpm);
    /* a chain 1 3 2, each for its LENGTH (2 bars) */
    ui_buttons(1u << BTN_SEL, 0);
    key(W16[0]); key(W16[2]); key(W16[1]);
    ui_buttons(0, 1u << BTN_SEL);
    printf("  chain built: %u steps, on %u\n", chain_n, chain_on);
    {
        uint32_t seen[8], n = 0, last = 0xFF;
        for (b = 0; b < 9000u && n < 7u; b++) {
            ax_render(L, R, 128); fm1_ms += 3;
            if (pat_cur != last) { seen[n++] = pat_cur + 1u; last = pat_cur; }
            ui_frame_logic();
        }
        printf("  chain played:");
        for (k = 0; k < n; k++) printf(" %u", seen[k]);
        printf("\n");
    }
    shot("24-home-pattern");
    /* PERFORM: each effect held for 0.75 s on the default pattern */
    chain_on = 0; pat_next = 0xFF;
    P = PBANK[0]; pat_cur = 0; pattern_loaded(); set_run(1);
    ui.sect[PG_HOME] = 2;
    wav_open("axiom-fm1-v0.2.1-perform.wav");
    run(400);
    for (k = 0; k < PF_N; k++) {
        ui_key(W16[k], 1);
        run(260);
        ui_key(W16[k], 0);
        run(80);
        report(PF_NAME[k]);
    }
    wav_close();
    ui_key(W16[2], 1); ui_key(W16[8], 1); shot("25-home-perform");
    ui_key(W16[2], 0); ui_key(W16[8], 0);
    S.perf_latch = 1; key(W16[13]); printf("  latch: CRUSH on after a tap: %u\n", (pf.on >> PF_CRUSH) & 1u); key(W16[13]);
    printf("  latch: off after a second tap: %u\n", (pf.on >> PF_CRUSH) & 1u); S.perf_latch = 0;
    ui.sect[PG_HOME] = 0;
}
int main(int argc, char **argv)
{
    uint32_t v, e, k, set;
    dir = argc > 1 ? argv[1] : ".";
    set_load();
    theme_apply();
    wt_init();
    master_init();
    ui_boot(0);
    for (v = 0; v <= NT; v++)
        voice_init(v);
    changed();
    shot_splash("01-splash");

    printf("--- engines (the audible check: test note and the range's bottom)\n");
    for (e = 0; e < NENG; e++) {
        trk_p_t t = P.t[3];
        const char *why;
        int32_t rms, pass = 0;
        t.eng = (uint8_t)e;
        t.base = eng_is_drum(e) ? 40 : 48;
        t.range = eng_is_drum(e) ? 0 : 12;
        t.cut = 110; t.res = 10; t.fenv = 20; t.fx_type = FX_OFF;
        t.harm = 40; t.timb = 50; t.morph = 40; t.lfo[0].dest = t.lfo[1].dest = 0;
        rms = gen_check(&t, &why);
        printf("%-11s default %-10s %4d dB", ENG_NAME[e], why, db_of(rms ? rms : 1));
        for (k = 0; k < 6u; k++) {
            trk_p_t c = t;
            gen_sound_params(&c, eng_is_drum(e) ? (int)e : 0);
            c.eng = (uint8_t)e;
            if (gen_check(&c, &why))
                pass++;
        }
        printf("   random settings passing: %d/6\n", pass);
    }
    /* the envelope types, each with and without LOOP, on track 4 (a held key for 0.6 s) */
    printf("--- envelope types (track 4, key held 0.6 s, then 0.6 s more)\n");
    for (k = 0; k < 6u; k++) {
        static const char *const N[6] = {"AD", "AD LOOP", "AR", "AR LOOP", "ADSR", "ADSR LOOP"};
        trk_p_t *t = &P.t[3];
        uint32_t b, on_blocks = 0, tail = 0;
        t->a_type = (uint8_t)(k / 2u); t->a_loop = (uint8_t)(k & 1u); t->a_att = 30; t->a_dec = 70; t->a_sus = 50; t->a_rel = 70;
        voice_init(3);
        rq.aud_note[3] = 57; rq.aud = 1u << 3;
        for (b = 0; b < 414u; b++) {
            if (b == 207u) rq.aud_off = 1u << 3;
            ax_render(L, R, 128);
            if (V[3].a_st) { if (b < 207u) on_blocks++; else tail++; }
        }
        printf("  %-9s sounding while held %3u/207 blocks, after release %3u blocks\n", N[k], on_blocks, tail);
    }
    proj_default(); pattern_loaded();

    /* the default pattern, 8 s */
    set_run(1);
    wav_open("axiom-fm1-v0.2.1-default-pattern.wav");
    run(2760);
    report("default pattern, 8 s");
    wav_close();

    test_pattern_perform();
    set_run(0); proj_default(); pattern_loaded();
    /* screens */
    ui.trk = 3;
    P.t[1].mute = 1; P.t[4].solo = 1;
    ui.page = PG_HOME; shot("02-home-mix");
    P.t[1].mute = 0; P.t[4].solo = 0;
    ui.sect[PG_HOME] = 3; shot("03-home-master"); ui.sect[PG_HOME] = 0;
    ui.page = PG_EDIT; ui.hot = 1; shot("04-edit-timbre"); ui.hot = -1;
    ui.sect[PG_EDIT] = 1; ui.oct = -1; shot("05-edit-pitch"); ui.sect[PG_EDIT] = 0; ui.oct = 0;
    ui.trk = 4; ui.page = PG_SEQ; shot("06-seq-ring");
    ui.sect[PG_SEQ] = 3; shot("07-seq-play"); ui.sect[PG_SEQ] = 0;
    ui.trk = 3; ui.page = PG_ENV; P.t[3].a_type = ET_AD; P.t[3].a_loop = 1; shot("08-env-amp-ad-loop");
    P.t[3].a_type = ET_ADSR; P.t[3].a_loop = 0; shot("09-env-amp-adsr");
    ui.sect[PG_ENV] = 1; shot("10-env-fenv"); ui.sect[PG_ENV] = 0; P.t[3].a_type = ET_AD;
    P.t[3].lfo[0].dest = PD_CUT; P.t[3].lfo[0].depth = 40; P.t[3].lfo[1].dest = 13; P.t[3].lfo[1].depth = 25;
    ui.page = PG_LFO; run(40); shot("11-lfo");
    turn(5, 1); ui.dest_grp = G_AMP; ui.dest_sel = 13; shot("12-lfo-dest"); press(BTN_HOME);
    P.t[3].fx_type = FX_FOLD; P.t[3].fx_amt = 45;
    ui.page = PG_FX; shot("13-fx-insert");
    ui.sect[PG_FX] = 1; shot("14-fx-sends");
    ui.sect[PG_FX] = 2; shot("15-fx-delay");
    ui.sect[PG_FX] = 3; shot("16-fx-reverb"); ui.sect[PG_FX] = 0;
    ui.page = PG_EVO; shot("17-evolve");
    ui.sect[PG_EVO] = 1; shot("18-evolve-per-loop"); ui.sect[PG_EVO] = 0;
    ui.page = PG_GLO; shot("19-glo-tempo");
    ui.sect[PG_GLO] = 3; shot("20-glo-design"); ui.sect[PG_GLO] = 0;
    ui.trk = 4; ui.page = PG_EDIT;
    do_gen_sound(); shot("21-generate"); press(BTN_SEL);
    sv_open(); ui.sv_used = 0x00C7; ui.sv_pat = 6; shot("22-save"); press(BTN_HOME);
    ui_buttons(1u << BTN_SEL, 0); fm1_ms += 600; ui_frame_logic(); shot("23-sel-list"); ui_buttons(0, 1u << BTN_SEL);
    /* the keys on HOME: track 2's black key once (mute), track 5's twice (solo) */
    ui.page = PG_HOME;
    key(3); fm1_ms += 1000; key(10); fm1_ms += 100; key(10);
    printf("--- keys: track 2 muted %u soloed %u, track 5 muted %u soloed %u\n", P.t[1].mute, P.t[1].solo, P.t[4].mute, P.t[4].solo);
    P.t[1].mute = 0; P.t[4].solo = 0;
    /* true pitch: off HOME, key 7 (C4) at OCT 0 and OCT -1 */
    ui.page = PG_EDIT; ui.trk = 3; ui.oct = 0;
    ui_key(7, 1); printf("--- keys: C4 plays MIDI %u at OCT 0", rq.aud_note[3]); ui_key(7, 0);
    ui.oct = -1; ui_key(7, 1); printf(", MIDI %u at OCT -1\n", rq.aud_note[3]); ui_key(7, 0); ui.oct = 0;
    /* the themes and the fonts */
    ui.trk = 1;
    ui.page = PG_SEQ;
    for (k = 0; k < NTHEME; k++) {
        char n[32];
        S.theme = (uint8_t)k;
        theme_apply();
        snprintf(n, sizeof n, "theme-%u-%s", k + 1, T.name);
        shot(n);
    }
    S.theme = 0; S.font = 1; theme_apply(); ui.page = PG_EDIT; shot("font-turret-edit");
    ui.page = PG_HOME; shot("font-turret-home");
    shot_splash("font-turret-splash");
    S.font = 0; S.hue = 9; S.rings = 1; theme_apply(); ui.page = PG_HOME; shot("design-hue-ticks");
    S.hue = 0; S.rings = 2; theme_apply(); ui.page = PG_SEQ; shot("design-bars");
    S.rings = 0; theme_apply();

    for (set = 0; set < 3u; set++) {
        char n[64];
        grng = 0x1234567u + set * 7919u;
        gen_all();
        rates_update();
        printf("--- generated set %u:", set + 1);
        for (v = 0; v < NT; v++)
            printf(" %s/%s/%u", ENG_SHORT[P.t[v].eng], ET_NAME[P.t[v].a_type], P.t[v].pulses);
        printf("\n");
        snprintf(n, sizeof n, "axiom-fm1-v0.2.1-generated-%u.wav", set + 1);
        set_run(1);
        wav_open(n);
        run(2760);
        snprintf(n, sizeof n, "generated set %u, 8 s", set + 1);
        report(n);
        wav_close();
    }
    printf("pattern %u B (+16 B header, slot 512 B), settings %u B\n", (unsigned)sizeof(proj_t), (unsigned)sizeof(set_t));
    return 0;
}
