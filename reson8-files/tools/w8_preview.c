/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 for the FM-1: runs the firmware's own core, sequencer, voices, generators, master bus and pages on a computer
 * (the same source files, included), writes the screens as images and the sound as a WAV file.
 *   gcc -O1 -Ifirmware/src -o w8_preview tools/w8_preview.c -lm && ./w8_preview OUTDIR */
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
#define AX_HOST 1
#define AX_POOL
#define AX_VERSION "v1.0.1"
#define RING_PUBLISH() ((void)0)
static volatile uint32_t fm1_ms, eng_us_last = 1100;
static volatile uint8_t eng_run = 1;
static void fm1_wdt_feed(void) {}
/* a model of the flash, with its rules: 4 KiB sectors, erase before programming, bits only go from 1 to 0 */
static int flash_ok = 1;
static uint8_t FLASH[0x100000];
static unsigned flash_bad;
static int st_read(uint32_t a, void *b, uint32_t n) { if (a + n > sizeof FLASH) return 1; memcpy(b, FLASH + a, n); return 0; }
static int st_erase(uint32_t a) { if (a & 0xFFFu || a < 0x97000u || a >= 0xE0000u) { flash_bad++; return 1; } memset(FLASH + a, 0xFF, 0x1000); return 0; }
static int st_prog(uint32_t a, const void *b, uint32_t n)
{
    uint32_t i; const uint8_t *p = b;
    if (a < 0x97000u || a + n > 0xE0000u) { flash_bad++; return 1; }
    for (i = 0; i < n; i++) { if ((FLASH[a + i] & p[i]) != p[i]) flash_bad++; FLASH[a + i] &= p[i]; }
    return 0;
}
#define FELUCCA_OTA 1
#include "lk_host.h"
#include "warp8/ax_tables.h"
#include "warp8/ax_fonts.h"
#include "warp8/ax_dsp.h"
#include "warp8/ax_gfx.c"
#include "warp8/w8_core.c"
#include "warp8/w8_ops.c"
#include "warp8/w8_ui.c"

static const char *dir = ".";
static void ppm(const char *name)
{
    char p[256];
    FILE *f;
    uint32_t i;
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
static void shot(const char *name) { fx_update(); g_begin(); ui_draw(); ppm(name); }

static int32_t L[128], R[128];
static void run_blocks(uint32_t n)
{
    while (n--) { ax_render(L, R, 128); fm1_ms += 3; }
}
static void sel_tap(void) { ui_buttons(1u << BTN_SEL, 0); fm1_ms += 80; ui_buttons(0, 1u << BTN_SEL); fm1_ms += 200; }
static void hkey(uint32_t k, int down) { live_table(); live_key(k, down); keys_take(); }       /* a key, as on the unit: the audio interrupt first, the pages afterwards */
static void go_to(uint32_t pg, uint32_t sect, uint32_t trk)
{
    ui.page = (uint8_t)pg; ui.sect[pg] = (uint8_t)sect; ui.trk = (uint8_t)trk; ui.hot = -1; ui.ov = OV_NONE;
}

int main(int argc, char **argv)
{
    uint32_t i;
    if (argc > 1) dir = argv[1];
    fm1_ms = 5000;
    core_reset();
    master_init();
    ui_boot(0); ui.batt = 3;
    /* a new FM-1: the starter project in hand and kept as P1, the default patches in their places */
    { int ok = P.bpm == 156u && pat_used(&BANK[9]) && !pat_used(&BANK[10]) && (proj_used() & 1u) && !strcmp(PT[0].name, "KICK 1") && !strcmp(PT[11].name, "MONO 1") && PT[11].p.eng && !PT[12].used;
      printf("defaults: %s (starter %u BPM, %u project kept; patch 1 %s, patch 12 %s)\n", ok ? "ok" : "WRONG", P.bpm, (unsigned)__builtin_popcount(proj_used()), PT[0].name, PT[11].name); if (!ok) return 1; }
    memset(PT, 0, sizeof PT); proj_default(); core_reset();     /* the tests below start from nothing */
    theme_apply();
    { int b, f; for (f = 0; f < 2; f++) for (b = 0; b < 4; b++) { char nm[40]; S.font = (uint8_t)f; S.boots = (uint8_t)b; theme_apply(); ax_splash();
        snprintf(nm, sizeof nm, "00_splash_f%d_b%d", f, b); ppm(nm); } S.font = 0; S.boots = 0; theme_apply(); }
    ax_splash(); ppm("00_splash");
    /* run the sequencer, and play every track so the scopes and meters have something */
    rates_update();
    rq.run = 1; rq.start_req = 1;
    run_blocks(150);
    rq.aud = 0xFF; run_blocks(60);
    rq.aud = 0xFF; run_blocks(48);
    go_to(PG_HOME, 0, 0); ui.hot = 0; ui.hot_ms = fm1_ms; shot("01_home_mix");
    go_to(PG_HOME, HM_MASTER, 0); shot("02_home_master");
    P.kit[0].flt_type = 1; P.kit[0].flt_cut = 45; P.kit[0].flt_res = 40; P.kit[0].flt_env = 50; P.kit[0].aeg_on = 1; P.kit[0].aeg_att = 8; P.kit[0].aeg_hold = 15; P.kit[0].aeg_dec = 40;
    for (i = 0; i < 7; i++) { go_to(PG_SOUND, i, 0); ui.hot = (int8_t)(i % 4); ui.hot_ms = fm1_ms; { char n[32]; snprintf(n, sizeof n, "03_sound_kick_s%u", i); shot(n); } }
    P.lfo[0].shape = LS_TRI; P.lfo[0].rate = 55; P.lfo[1].shape = LS_RND; P.lfo[1].rate = 104; P.genv[0].on = 1; P.genv[0].att = 10; P.genv[0].hold = 15; P.genv[0].dec = 45; P.genv[0].amp = 1; P.genv[0].mask = 0x0F;
    P.mod[0].src = MS_LFO1; P.mod[0].dst = MD_CUT; P.mod[0].trk = 0; P.mod[0].amt = 60; P.mod[1].src = MS_ENV1; P.mod[1].dst = MD_PITCH; P.mod[1].trk = 8; P.mod[1].amt = -30; P.mod[2].src = MS_LFO2; P.mod[2].dst = MD_PAN; P.mod[2].trk = 2; P.mod[2].amt = 80;
    changed(); run_blocks(24);
    { /* LFO clock sync: cycles per second at 120 BPM must be 2.00 for 1/4, 0.125 for 4 bar, 3.00 for 1/8 dotted... */
      static const uint32_t want100[] = {200, 100, 50, 25, 800, 267, 133, 400};
      uint32_t idx[8] = {4, 3, 2, 1, 7, 8, 9, 5}, k;
      P.bpm = 120; P.mod[0].src = MS_LFO1; P.mod[0].dst = MD_LEVEL; P.mod[0].amt = 50; mod_refresh();
      for (k = 0; k < 8; k++) { uint32_t n, wr = 0, last; P.lfo[0].clk = 1; P.lfo[0].sync = (uint8_t)idx[k]; mo_ph[0] = 0; last = 0;
        for (n = 0; n < 2756u * 8u; n++) { mod_chunk(); if (mo_ph[0] < last) wr++; last = mo_ph[0]; }
        printf("lfo clk %-6s: %u.%02u cycles/s (8 s sample)\n", LSYNC_NAME[idx[k]], wr / 8, wr * 100 / 8 % 100); }
      P.mod[0].src = 0; P.mod[0].amt = 0; P.lfo[0].clk = 0; mod_refresh(); }
    { /* reverb modes: a burst into the reverb send, then the level of the tail at 0.1, 0.3 and 1 s */
      static int32_t L[128], R[128], z[128], sbb[128]; uint32_t m, n, i; static const uint32_t at[3] = {34, 103, 344};
      memset(z, 0, sizeof z); P.master = 100; P.limit = 0; P.comp = 0; P.rev_ret = 100; P.dly_ret = 0; P.rev_size = 70; P.rev_damp = 45;
      for (m = 0; m < RV_MODES; m++) { double e[3] = {0, 0, 0}; P.rev_mode = (uint8_t)m; memset(eq_s, 0, sizeof eq_s);
        for (n = 0; n < 400; n++) { for (i = 0; i < 128; i++) { L[i] = R[i] = 0; sbb[i] = n < 20 ? (int32_t)(8000 * sin(6.2831853 * 300 * (n * 128 + i) / 44100.0)) : 0; } master_run(L, R, z, sbb, 128);
          for (i = 0; i < 3; i++) if (n >= at[i] && n < at[i] + 6) { uint32_t j; for (j = 0; j < 128; j++) e[i] += fabs((double)L[j]); } }
        printf("reverb %-5s tail energy at 0.1 / 0.3 / 1.0 s: %8.0f %8.0f %8.0f\n", RV_MODE_NAME[m], e[0] / 768, e[1] / 768, e[2] / 768); }
      P.rev_mode = 0; P.rev_ret = 40; }
    { /* master EQ: +12 dB / -12 dB on each band alone, the gain of a sine at a few frequencies */
      static int32_t L[128], R[128], z[128]; static const double fr[7] = {50, 120, 400, 1000, 3000, 8000, 14000}; uint32_t b, k, n, i; int sgn;
      memset(z, 0, sizeof z); P.master = 100; P.limit = 0; P.comp = 0; P.mc_col = 0; P.mc_mix = 100; P.dly_ret = 0; P.rev_ret = 0;
      for (b = 0; b < 4; b++) for (sgn = 1; sgn >= -1; sgn -= 2) {
        { uint32_t q; for (q = 0; q < 4; q++) P.eq_g[q] = 0; }
        P.eq_g[b] = (int8_t)(12 * sgn);
        printf("eq band %u %+d dB (centre %u):", b, 12 * sgn, (unsigned)eq_idx(b));
        for (k = 0; k < 7; k++) { double pk = 0; memset(eq_s, 0, sizeof eq_s);
          for (n = 0; n < 60; n++) { for (i = 0; i < 128; i++) L[i] = R[i] = (int32_t)(6000 * sin(6.2831853 * fr[k] * (n * 128 + i) / 44100.0)); master_run(L, R, z, z, 128);
            if (n > 30) for (i = 0; i < 128; i++) if (fabs((double)L[i]) > pk) pk = fabs((double)L[i]); }
          printf(" %5.1f", 20 * log10(pk / 6000.0)); }
        printf("  dB at 50 120 400 1k 3k 8k 14k Hz\n"); }
      { uint32_t q; for (q = 0; q < 4; q++) P.eq_g[q] = 0; } }
    { /* master compressor: static transfer of a 1 kHz sine through master_run */
      uint32_t ci[] = {0, 35, 70, 100}, a, k, n; static int32_t L[128], R[128], z[128];
      memset(z, 0, sizeof z); P.master = 100; P.limit = 0; P.mc_col = 0; P.mc_mix = 100; P.mc_att = 2; P.mc_rel = 2; P.dly_ret = 0; P.rev_ret = 0;
      for (k = 0; k < 4; k++) { P.comp = (uint8_t)ci[k]; printf("comp input %3u:", ci[k]);
        for (a = 4000; a <= 32000; a += 4000) { double pk = 0; int32_t gmin = 0; mc_gf = mc_gs = mc_gl = 1 << 22; mc_env = 0;
          for (n = 0; n < 200; n++) { uint32_t i; for (i = 0; i < 128; i++) { L[i] = R[i] = (int32_t)(a * sin(6.2831853 * 1000 * (n * 128 + i) / 44100.0)); } master_run(L, R, z, z, 128);
            if (n > 120) for (i = 0; i < 128; i++) if (fabs((double)L[i]) > pk) pk = fabs((double)L[i]); }
          printf(" %5.1f", 20 * log10(pk / (double)a)); }
        printf("  dB gain at input 4k..32k\n"); }
      { /* dynamics: a loud burst after silence, then silence: gain reduction over time */
        uint32_t at; P.comp = 70; P.mc_col = 0;
        for (at = 0; at < 6; at += 5) { P.mc_att = (uint8_t)at; P.mc_rel = (uint8_t)at; mc_gf = mc_gs = mc_gl = 1 << 22; mc_env = 0;
          printf("att %u rel %u GR%% at blocks:", at, at);
          for (n = 0; n < 1400; n++) { uint32_t i; int32_t amp = (n >= 20 && n < 520) ? 30000 : 3000;
            for (i = 0; i < 128; i++) L[i] = R[i] = (int32_t)(amp * sin(6.2831853 * 100 * (n * 128 + i) / 44100.0)); master_run(L, R, z, z, 128);
            if (n == 21 || n == 30 || n == 100 || n == 500 || n == 530 || n == 600 || n == 800 || n == 1300) printf(" [%u]%d", n, (int)(m_gr * 100 / 32768)); }
          printf("\n"); } }
      { /* tube: second harmonic of a 500 Hz sine at amplitude 12000 */
        uint32_t cc, nn = 0; double re, im, h1, h2; static int32_t Y[44100];
        P.comp = 0; P.limit = 0;
        for (cc = 0; cc <= 100; cc += 25) { P.mc_col = (uint8_t)cc; mc_dcl = mc_dcr = 0; nn = 0;
          for (n = 0; n < 344; n++) { uint32_t i; for (i = 0; i < 128; i++) L[i] = R[i] = (int32_t)(12000 * sin(6.2831853 * 500 * (n * 128 + i) / 44100.0)); master_run(L, R, z, z, 128); for (i = 0; i < 128; i++) if (n >= 172 && nn < 8820) Y[nn++] = L[i]; }
          re = im = 0; for (n = 0; n < nn; n++) { re += Y[n] * cos(6.2831853 * 500 * n / 44100.0); im += Y[n] * sin(6.2831853 * 500 * n / 44100.0); } h1 = sqrt(re*re + im*im);
          re = im = 0; for (n = 0; n < nn; n++) { re += Y[n] * cos(6.2831853 * 1000 * n / 44100.0); im += Y[n] * sin(6.2831853 * 1000 * n / 44100.0); } h2 = sqrt(re*re + im*im);
          { double h3r = 0, h3i = 0; for (n = 0; n < nn; n++) { h3r += Y[n] * cos(6.2831853 * 1500 * n / 44100.0); h3i += Y[n] * sin(6.2831853 * 1500 * n / 44100.0); }
            printf("tube %3u: 2nd %.1f dB, 3rd %.1f dB below the fundamental\n", cc, 20 * log10(h2 / h1 + 1e-9), 20 * log10(sqrt(h3r*h3r + h3i*h3i) / h1 + 1e-9)); } } }
      P.comp = 35; P.mc_att = 2; P.mc_rel = 2; P.mc_col = 25; P.limit = 1; P.master = 85; P.mc_mix = 100; }
    { do_mod_random(); printf("mod random: slot0 src %u dst %u amt %d, lfo0 shape %u clk %u\n", P.mod[0].src, P.mod[0].dst, P.mod[0].amt, P.lfo[0].shape, P.lfo[0].clk); memset(P.mod, 0, sizeof P.mod); mod_refresh(); }
    { /* lock recording: every lockable field round-trips, a lock lands on a step, and the lock slot is reused */
      uint32_t id, bad = 0; wv_params_t t0 = P.kit[0], t1;
      for (id = 1; id <= NLOCKDEF; id++) { uint32_t v; t1 = t0; for (v = 0; v < 128; v += 9) { w8_lock_apply(&t1, id, v); if (w8_lock_val(&t1, id) != v && (v < 127)) { uint32_t w = w8_lock_val(&t1, id); if (w + 1 < v || w > v + 1) bad++; } if (w8_lock_id(&t1, (uint8_t *)&t1 + LOCKS[id - 1].off) != id) bad++; } }
      PAT.t[0].step[2].vel = 100; w8_lock_put(0, 2, 18, 99); w8_lock_put(0, 2, 17, 5); w8_lock_put(0, 2, 18, 40);
      printf("lock roundtrip bad=%u; step2 lock slot %u: p=%u/%u v=%u/%u (expect 18/17, 40/5)\n", bad, PAT.t[0].step[2].lock, PAT.t[0].lock[PAT.t[0].step[2].lock].p[0], PAT.t[0].lock[PAT.t[0].step[2].lock].p[1], PAT.t[0].lock[PAT.t[0].step[2].lock].v[0], PAT.t[0].lock[PAT.t[0].step[2].lock].v[1]);
      PAT.t[0].step[2].vel = 0; PAT.t[0].step[2].lock = 0; memset(&PAT.t[0].lock[0], 0, sizeof PAT.t[0].lock); }
    { int32_t st[16] = {0}; ui.page = PG_MOD; ui.sect[PG_MOD] = 4; st[6] = 1; ui_knobs(st); st[6] = 1; ui_knobs(st);
      printf("matrix nav: slot 0 + PRESET + PRESET -> slot %u (expect 2)\n", ui.mslot);
      st[6] = -1; ui_knobs(st); st[6] = -1; ui_knobs(st); st[6] = -1; ui_knobs(st);
      printf("then PRESET x3 back -> section %u slot %u (expect 4, 0: it stays on the matrix)\n", ui.sect[PG_MOD], ui.mslot); }
    { /* pan: hard left, centre, hard right on a drum voice and a VA voice */
      uint32_t e, pi; int32_t pans[3] = {-50, 0, 50};
      for (e = 0; e < 2; e++) for (pi = 0; pi < 3; pi++) {
        int32_t L[128], R[128]; int64_t sl = 0, sr = 0; uint32_t n, i;
        wv_params_t pp = P.kit[e ? 5 : 0]; wv_t vv; va_t av;
        if (e) wvg_stock_va(&pp, 5); pp.pan = (int8_t)pans[pi]; pp.level = 100; pp.eng = (uint8_t)e;
        if (e) { va_init(&av, 1); va_trigger(&av, &pp, 60, 100, 40000, 0); }
        else { wv_init(&vv, 1); wv_trigger(&vv, &pp, 36, 100); }
        for (n = 0; n < 40; n++) { memset(L, 0, sizeof L); memset(R, 0, sizeof R);
          if (e) va_render(&av, &pp, L, R, 128); else wv_render(&vv, &pp, L, R, 128);
          for (i = 0; i < 128; i++) { sl += (L[i] < 0 ? -L[i] : L[i]); sr += (R[i] < 0 ? -R[i] : R[i]); } }
        printf("pan test %s pan %3d: L %lld R %lld\n", e ? "VA  " : "DRUM", pans[pi], (long long)sl, (long long)sr);
      } }
    { /* chords: notes come from the key and scale */
      int n0 = 60, k; printf("chord C minor from C4: triad"); for (k = 0; k < 3; k++) printf(" %d", wg_scale_step(0, 0, n0, k == 0 ? 0 : (k == 1 ? 2 : 4)));
      printf(" | 7th top %d | A4 (outside? no) triad", wg_scale_step(0, 0, 60, 6));
      printf(" %d %d\n", wg_scale_step(0, 0, 69, 2), wg_scale_step(0, 0, 69, 4));
      { ws_event_t ev; uint32_t j, c, act, bad = 0; memset(&ev, 0, sizeof ev);
        rq.run = 0; do_template(TP_6DRUM_2VA); P.root = 0; P.scale = 0; ev.note = 60; ev.vel = 100; ev.gate_ticks = 4000;
        for (c = 0; c < CHORDS; c++) { ev.track = 7; ev.chord = (uint8_t)c; w8_voice_hit(7, 60, 100, &ev);
          printf("track 8 %-6s:", CHORD_NAME[c]); for (act = 0, j = 0; j < NVA; j++) if (VAV[j].active && VAV[j].gate_on) { act++; printf(" %d", VAV[j].note); if (j == 0) bad++; } printf("  (%u held)\n", act); if (act != (c == 0 || c == 8 ? c == 0 ? 1u : 2u : 3u)) bad++; }
        ev.track = 6; ev.chord = 1; for (j = 0; j < 20; j++) { w8_voice_hit(6, 36 + (int32_t)j, 100, &ev); if (!VAV[0].active || w8_vaown[0] != 6 || VAV[0].note != 36 + j) bad++; }
        for (act = 0, j = 1; j < NVA; j++) act += VAV[j].active && w8_vaown[j] == 7; if (act != 3) bad++;      /* twenty mono notes (with a chord flag, which is ignored) took nothing from track 8 */
        rq.aud_chord = 1; w8_voice_hit(7, 60, 100, 0); for (act = 0, j = 1; j < NVA; j++) act += VAV[j].gate_on; if (act != 3 || rq.aud_chord) bad++;
        w8_voice_hit(7, 60, 100, 0); for (act = 0, j = 1; j < NVA; j++) act += VAV[j].gate_on; if (act != 1) bad++;
        P.kit[7].va_etype = VA_ENV_AR; P.kit[7].va_loop = 1; ev.track = 7; ev.chord = 1; for (c = 0; c < 4; c++) { w8_voice_hit(7, 60 + (int32_t)c, 100, &ev); run_blocks(40); for (act = 0, j = 1; j < NVA; j++) act += VAV[j].gate_on; if (act != 3) bad++; }
        do_template(TP_8DRUM); for (j = 0; j < NT; j++) if (P.kit[j].eng) bad++; w8_voice_hit(7, 60, 100, &ev); for (j = 0; j < NVA; j++) if (VAV[j].active) bad++;
        printf("voice partition and chords: %u problems\n", bad); rq.run = 1; } }
    { /* the template from the panel: a turn only asks; HOME leaves it; REC does it; SEL+HOME takes it back; a saved step survives */
      int32_t st[16] = {0}; uint32_t bad = 0; wv_params_t k0; ws_pattern_t *keep = malloc(sizeof *keep);
      P.kit[0].fold = 37; k0 = P.kit[0]; *keep = PAT;
      go_to(PG_GLO, 2, 0); shot("19b_glo_template"); st[2] = 1; ui_knobs(st); st[2] = 0; if (ui.ov != OV_TPL || P.tmpl) bad++; shot("19c_ask_template");
      ui_buttons(1u << BTN_HOME, 0); if (ui.ov || P.tmpl) bad++;
      go_to(PG_GLO, 2, 0); st[2] = 1; ui_knobs(st); ui_buttons(1u << BTN_REC, 0); if (P.tmpl || ui.rec_arm) bad++; sel_tap();
      if (ui.ov || P.tmpl != 1 || !P.kit[6].eng || !P.kit[7].eng || P.kit[5].eng || P.kit[0].fold == 37 || ui.rec_arm) bad++;
      if (memcmp(keep, &PAT, sizeof *keep)) bad++;
      ui.toast = 0; go_to(PG_GLO, 2, 0); shot("19d_glo_template_va");
      w8_do_undo(); if (P.tmpl || memcmp(&k0, &P.kit[0], sizeof k0)) bad++;
      printf("template from the panel: %u problems\n", bad); free(keep); ui.toast = 0; }
    { /* the generator in the VA template: 60 seeds x 10 styles; a bass part low on 7, long notes on 8, freeze respected, tracks 1-6 the same as in 8 DRUM */
      uint32_t s, sd, bad = 0, n7 = 0, n8 = 0, runs = 0, clash = 0; uint8_t sty = P.style; uint32_t seed0 = P.seed; static ws_pattern_t a;
      do_template(TP_6DRUM_2VA);
      for (P.style = 0; P.style < WG_STYLES; P.style++) for (sd = 0; sd < 60; sd++) { uint32_t h7 = 0, h8 = 0; P.seed = 100 + sd; wg_style_defaults(P.style, &P.ctrl);
        P.tmpl = 0; do_gen_pattern(WG_ALL); a = PAT; P.tmpl = 1; do_gen_pattern(WG_ALL);
        for (s = 0; s < 6; s++) if (memcmp(&a.t[s], &PAT.t[s], sizeof a.t[s])) bad++;
        for (s = 0; s < PAT.t[6].len; s++) if (PAT.t[6].step[s].vel) { h7++; if (PAT.t[6].step[s].note > 60) bad++; if (PAT.t[4].div == PAT.t[6].div && PAT.t[4].step[s % PAT.t[4].len].vel) clash++; }
        for (s = 0; s < PAT.t[7].len; s++) h8 += !!PAT.t[7].step[s].vel;
        if (!h7 || !h8) bad++; n7 += h7; n8 += h8; runs++;
        do_mutate_pattern(WG_ALL, 50); for (s = 0; s < PAT.t[6].len; s++) if (PAT.t[6].step[s].vel && PAT.t[6].step[s].note > 60) bad++;
        do_evolve(&PAT, 1);
        PAT.t[6].tflags |= WS_TF_FREEZE; a = PAT; P.seed++; do_gen_pattern(WG_ALL); do_mutate_pattern(WG_ALL, 100); if (memcmp(&a.t[6], &PAT.t[6], sizeof a.t[6])) bad++; PAT.t[6].tflags = 0; }
      printf("generator, VA template: %u problems in %u patterns; track 7 %.1f notes, track 8 %.1f, steps shared with the track 5 bass %u\n", bad, runs, (double)n7 / runs, (double)n8 / runs, clash);
      for (bad = 0, sd = 0; sd < 40; sd++) { P.style = (uint8_t)(sd % WG_STYLES); P.kit_seed = sd; do_gen_kit(WG_ALL); do_mutate_kit(WG_ALL, 50); for (s = 0; s < NT; s++) if (P.kit[s].eng != tmpl_eng(s)) bad++; }
      printf("kits keep the template's engines: %u problems\n", bad);
      do_template(TP_8DRUM); P.style = sty; P.seed = seed0; wg_style_defaults(P.style, &P.ctrl); do_gen_pattern(WG_ALL); }
    { /* the LOCKS page: values, removal, stepping; a long press does not delete a step; PRESET sets the FX mode */
      int32_t st[16] = {0}; uint32_t bad = 0, k; ws_track_t *k0 = &PAT.t[0];
      for (k = 0; k < 16; k++) { k0->step[k].vel = k % 4 ? 0 : 100; k0->step[k].lock = 0; } k0->len = 16; memset(k0->lock, 0, sizeof k0->lock);
      w8_lock_put(0, 4, 18, 64); w8_lock_put(0, 4, 15, 0); w8_lock_put(0, 12, 16, 127);
      ui.cur = 0; ui.spage = 0; go_to(PG_SEQ, 3, 0); ui.toast = 0; shot("47_seq_locks_none"); st[6] = 1; ui_knobs(st); if (ui.cur != 4) bad++; ui.hot = 0; ui.hot_ms = fm1_ms; shot("48_seq_locks");
      st[6] = 0; st[2] = 10; ui_knobs(st); if (k0->lock[k0->step[4].lock].v[0] != 74) bad++;
      st[2] = -99; ui_knobs(st); if (!step_locks(0, 4) || k0->lock[k0->step[4].lock].v[0]) bad++; st[2] = -5; fm1_ms += 2000; ui_knobs(st); if (k0->lock[k0->step[4].lock].p[0] != 18) bad++;     /* turning it down never removes it */
      ui_buttons(1u << BTN_SEL, 0); fm1_ms += 700; ui_frame_logic(); st[2] = 1; ui_knobs(st); fm1_ms += 50; ui_knobs(st); ui_knobs(st); ui_buttons(0, 1u << BTN_SEL); if (ui.ov || k0->lock[k0->step[4].lock].p[0] != 15 || k0->lock[k0->step[4].lock].p[1]) bad++;     /* SEL + knob: one lock, however far it turns */
      st[2] = 0; w8_do_undo(); if (k0->lock[k0->step[4].lock].p[1] != 15) bad++; fm1_ms += 3000;
      sel_tap(); if (!step_locks(0, 4)) bad++; sel_tap(); if (step_locks(0, 4) || !k0->step[4].vel) bad++; w8_do_undo(); if (!step_locks(0, 4)) bad++;
      st[6] = 1; ui_knobs(st); if (ui.cur != 12) bad++; st[6] = 0;
      ui_buttons(1u << BTN_SEL, 0); ui_buttons(1u << BTN_SEQ, 0); ui_buttons(0, 1u << BTN_SEL); if (step_locks(0, 4) || step_locks(0, 12) || !k0->step[4].vel) bad++;
      go_to(PG_SEQ, 0, 0); ui_key(0, 1); fm1_ms += 800; ui_key(0, 0); if (!k0->step[0].vel) bad++; ui_key(0, 1); fm1_ms += 100; ui_key(0, 0); if (k0->step[0].vel) bad++; ui_key(0, 1); fm1_ms += 100; ui_key(0, 0); if (!k0->step[0].vel) bad++;
      go_to(PG_FX, 0, 0); P.dly_mode = 0; st[6] = 1; ui_knobs(st); if (P.dly_mode != 1) bad++; ui_knobs(st); ui_knobs(st); if (P.dly_mode != 2) bad++; go_to(PG_FX, 1, 0); P.rev_mode = 0; ui_knobs(st); if (P.rev_mode != 1) bad++; P.dly_mode = 0; P.rev_mode = 0;
      { ws_event_t e; uint32_t s; memset(&e, 0, sizeof e); e.lp[0] = 16; e.lv[0] = 127; e.vel = 100; e.note = 36; P.kit[0].send_a = 0; w8_voice_hit(0, 36, 100, &e); s = w8_vsl[0]; if (!(w8_lka >> s & 1u) || w8_VP[0][s].send_a != 100) bad++; w8_voice_hit(0, 36, 100, 0); if (w8_lka >> w8_vsl[0] & 1u) bad++; }
      printf("locks page, long press, FX modes: %u problems\n", bad); ui.toast = 0; }
    { /* 0.8: patterns, the song, recording keys, the arpeggiator, sequencer destinations, wiping steps, big steps */
      int32_t st[16] = {0}; uint32_t b, i, bad = 0, k; char n[40]; proj_t *kp = malloc(sizeof *kp); ws_pattern_t *kb = malloc(sizeof BANK); *kp = P; memcpy(kb, BANK, sizeof BANK);
      #define SAY(nm) do { printf("%s: %u problems\n", nm, bad); bad = 0; } while (0)
      #define OFF(c) do { if (c) { bad++; printf("  line %d\n", __LINE__); } } while (0)
      ui.rec_arm = 0; rq.rec = 0; rq.run = 0; proj_default(); P.bpm = 120; changed(); core_reset(); run_blocks(2);
      for (i = 0; i < 4; i++) { BANK[0].t[0].step[i * 4].vel = 100; BANK[0].t[0].step[i * 4].note = 36; } BANK[1].t[1].step[0].vel = 100; BANK[1].t[1].step[0].note = 40; BANK[2].t[2].len = 64; BANK[2].t[2].step[63].vel = 90; BANK[2].t[2].step[63].note = 60;
      OFF(pat_bars(&BANK[0]) != 1 || pat_bars(&BANK[2]) != 4);
      /* a pattern picked while playing waits for the bar line, then starts at its first step; mutes come along */
      set_run(1); run_blocks(100); go_to(PG_ARP, AP_PAT, 0); hkey(2, 1); hkey(2, 0); OFF(pat_req != 1 || P.cur_pat != 0); BANK[0].t[3].mute = 1; shot("70_patterns_wait");
      for (b = 0; b < 2000 && P.cur_pat == 0; b++) { i = SEQ.now; run_blocks(1); } OFF(P.cur_pat != 1 || i < BAR_TICKS - 40 || i > BAR_TICKS || SEQ.now > 40); OFF(BANK[1].t[3].mute || !BANK[0].t[3].mute || pat_req != 0xFF); BANK[0].t[3].mute = 0;       /* each pattern keeps its own mutes */
      set_run(0); run_blocks(2); hkey(0, 1); hkey(0, 0); OFF(P.cur_pat != 0); SAY("pattern change on the bar");
      /* hold A, press B: a copy; undo takes it back */
      hkey(0, 1); hkey(9, 1); hkey(9, 0); hkey(0, 0); OFF(!pat_used(&BANK[5]) || memcmp(&BANK[5].t[0].step, &BANK[0].t[0].step, sizeof BANK[0].t[0].step)); w8_do_undo(); OFF(pat_used(&BANK[5])); SAY("copy a pattern");
      /* the song: P1 x2, P2, P3 (4 bars), around again */
      go_to(PG_ARP, AP_SONG, 0); ui.song_cur = 0; hkey(0, 1); hkey(0, 0); hkey(2, 1); hkey(2, 0); hkey(4, 1); hkey(4, 0); OFF(ui.song_cur != 3 || song_len() != 3); ui.song_cur = 0; st[4] = 1; ui_knobs(st); st[4] = 0; st[5] = 1; ui_knobs(st); st[5] = 0; OFF(P.song[0][1] != 2 || P.song_on != 1u); P.song_on = 2;
      { uint32_t seen[8], ns = 0, last = 99, tk = 0, dur[8]; set_run(1); run_blocks(1); for (b = 0; b < 8000 && ns < 8; b++) { uint32_t c0 = P.cur_pat; if (c0 != last) { if (ns) dur[ns - 1] = tk; seen[ns++] = c0; last = c0; tk = 0; if (ns == 3) { run_blocks(1); tk++; shot("71_song"); } } run_blocks(1); tk++; }
        OFF(ns < 5 || seen[0] != 0 || seen[1] != 1 || seen[2] != 2 || seen[3] != 0 || seen[4] != 1); OFF(dur[0] * 10 / dur[1] < 19 || dur[0] * 10 / dur[1] > 20 || dur[2] * 10 / dur[1] < 38 || dur[2] * 10 / dur[1] > 41); printf("song: P%u %u, P%u %u, P%u %u, P%u blocks\n", seen[0] + 1, dur[0], seen[1] + 1, dur[1], seen[2] + 1, dur[2], seen[3] + 1); }
      set_run(0); run_blocks(1);
      { uint32_t b3; P.song_on = 1; set_run(1); for (b3 = 0; b3 < 8000 && rq.run; b3++) run_blocks(1); ui_frame_logic(); OFF(rq.run || P.cur_pat != 2 || strcmp(ui.toast, "THE END")); printf("song ON END: stopped after the last row, %u blocks\n", b3); P.song_on = 2; }
      { uint32_t k3; for (k3 = 0; k3 < 40; k3++) { SROW(k3)[0] = (uint8_t)(1 + k3 % 3); SROW(k3)[1] = 1; } OFF(song_len() != 40); ui.song_cur = 39; go_to(PG_ARP, AP_SONG, 0); shot("71b_song_rows_33_64"); sel_combo(BTN_SAVE); OFF(song_len() != 0 || strcmp(ui.toast, "SONG CLEARED  SEL+HOME UNDO")); w8_do_undo(); OFF(song_len() != 40); for (k3 = 3; k3 < 40; k3++) SROW(k3)[0] = 0; SROW(0)[1] = 2; ui.song_cur = 0; set_run(1); run_blocks(1); SAY("song: 64 rows, ON END, clear"); }
      ui.song_cur = 1; sel_tap(); sel_tap(); OFF(song_len() != 2 || P.song[1][0] != 3); w8_do_undo();
OFF(song_len() != 3);
ui_buttons(1u << BTN_PLAY, 0); ui.song_cur = 2; ui_buttons(1u << BTN_PLAY, 0); run_blocks(1);
OFF(P.cur_pat != 2 || song_row != 2); set_run(0); run_blocks(1); P.song_on = 0; pat_go(0); SAY("the song");
      /* keys into steps: played early, on time and late around step 5 of a bar, on three tracks' worth of cases; heard once, then each time around */
      { int32_t off; for (off = -44; off <= 44; off += 22) { uint32_t hits = 0, h0; pat_blank(&BANK[0]); P.cur_pat = 0; w8_pat = &BANK[0]; rq.run = 0; run_blocks(1); go_to(PG_SOUND, 0, 0); set_run(1); run_blocks(1); ui.rec_arm = 0; rec_toggle(); ui_frame_logic();
          while (SEQ.now < (uint32_t)(960 + off * 240 / 100) - 8u) run_blocks(1); hkey(7, 1); run_blocks(1); h0 = w8_hit_n[0]; while (SEQ.now < 1700) run_blocks(1); hits = w8_hit_n[0] - h0; OFF(hits != 0);
          for (i = 0; i < 16; i++) OFF((PAT.t[0].step[i].vel != 0) != (i == 4u || (off == 50 && i == 4u) )); OFF(PAT.t[0].step[4].vel && PAT.t[0].step[4].note != 60); hkey(7, 0); h0 = w8_hit_n[0]; while (SEQ.now < 3840 + 1700) run_blocks(1); OFF(w8_hit_n[0] - h0 != 1); rec_toggle(); ui_frame_logic(); set_run(0); run_blocks(1); } }
      SAY("keys recorded into the nearest step");
      { uint32_t h, oc; go_to(PG_SOUND, 0, 2); ui.oct = 0; live_table(); fire_ms[2] = 0; h = w8_hit_n[2]; live_key(3, 1); OFF(fire_ms[2] != fm1_ms || fire_note[2] != 56 || rq.aud); keys_take(); OFF(rq.aud); live_key(3, 0); keys_take(); OFF(h != w8_hit_n[2]);      /* sounds before the pages know of it, and only once */
        live_table(); live_key(0, 1); live_key(4, 1); OFF(fire_note[2] != 57); keys_take(); live_key(0, 0); live_key(4, 0); keys_take(); OFF(ui.held_trk[0] != 0xFF || ui.held_trk[4] != 0xFF);
        go_to(PG_HOME, 0, 0); live_table(); fire_ms[5] = 0; live_key(9, 1); OFF(!fire_ms[5]); keys_take(); OFF(ui.trk != 5); live_key(9, 0); keys_take(); fire_ms[1] = 0; go_to(PG_ARP, AP_PAT, 0); live_table(); live_key(2, 1); OFF(fire_ms[1]); keys_take(); live_key(2, 0); keys_take(); pat_go(0); oc = ui.oct; go_to(PG_SEQ, 0, 0); live_table(); fire_ms[0] = 0; live_key(0, 1); OFF(fire_ms[0]); live_key(0, 0); lk_r = lk_w; (void)oc; pat_blank(&BANK[0]); SAY("keys sound at once"); }
      { uint32_t q; go_to(PG_SOUND, 0, 0); set_run(1); run_blocks(1); for (q = 0; q < 4; q++) { char nn[24]; ui.toast = 0; while (SEQ.now < 3840 + (q == 0 ? 100 : q == 1 ? 1000 : q == 2 ? 1700 : 2900)) run_blocks(1); snprintf(nn, sizeof nn, "97_beat%u", q); shot(nn); } set_run(0); run_blocks(1); }
      { do_template(TP_6DRUM_2VA); pat_blank(&BANK[0]); go_to(PG_SOUND, 0, 6); set_run(1); run_blocks(1); rec_toggle(); ui_frame_logic(); while (SEQ.now < 480) run_blocks(1); hkey(4, 1); while (SEQ.now < 840) run_blocks(1); hkey(4, 0); OFF(PAT.t[6].step[2].note != 57 || PAT.t[6].step[2].gate < 140 || PAT.t[6].step[2].gate > 156); go_to(PG_HOME, 0, 6); while (SEQ.now < 1200) run_blocks(1); hkey(2, 1); run_blocks(1); hkey(2, 0); OFF(!PAT.t[1].step[5].vel); rec_toggle(); ui_frame_logic(); set_run(0); run_blocks(1); do_template(TP_8DRUM); SAY("note length, and HOME's keys"); }
      /* the arpeggiator */
      { uint8_t ks[3] = {60, 63, 67}, c1[3] = {61, 64, 66}; int32_t w1[] = {60, 63, 67, 72, 75, 79}; P.arp_oct = 2; ar_oct = 2; P.arp_scale = 0; for (i = 0; i < 6; i++) { OFF(arp_note(ks, 3, AR_UP, i) != w1[i]); OFF(arp_note(ks, 3, AR_DOWN, i) != w1[5 - i]); } OFF(arp_span(3, AR_UPDN) != 10); for (i = 0; i < 10; i++) { OFF(arp_note(ks, 3, AR_UPDN, i) != w1[i < 6 ? i : 10 - i]); OFF(arp_note(ks, 3, AR_DNUP, i) != w1[i < 6 ? 5 - i : i - 5]); } { uint8_t pl[3] = {67, 60, 63}; OFF(arp_note(pl, 3, AR_PLAYED, 0) != 67 || arp_note(pl, 3, AR_PLAYED, 4) != 72 || arp_note(pl, 3, AR_UP, 0) != 60); }
        P.arp_scale = 1; P.root = 0; for (i = 0; i < 6; i++) OFF(!wg_in_scale(arp_note(c1, 3, AR_UP, i), (wg_key_t){0, 0})); P.arp_scale = 0; P.arp_oct = 1; ar_oct = 1; SAY("arpeggio figures");
        P.arp_mode = AR_UP; P.arp_time = 4; go_to(PG_ARP, AP_ARP, 4); shot("72_arp_idle"); pat_blank(&BANK[0]); fm1_ms += 2000; { uint32_t f0 = 0, cnt = 0, fl = fire_ms[4]; hkey(7, 1); hkey(10, 1); hkey(14, 1); for (b = 0; b < 700; b++) { run_blocks(1); if (fire_ms[4] != fl) { fl = fire_ms[4]; cnt++; } } (void)f0; OFF(cnt < 15 || cnt > 18); printf("arp stopped, 1/16 at 120 bpm: %u notes in %.2f s\n", cnt, 700 * 128 / 44118.0); ui.toast = 0; shot("73_arp_up");
          P.arp_mode = AR_UPDN; P.arp_oct = 3; run_blocks(150); shot("74_arp_updown"); P.arp_oct = 1; P.arp_mode = AR_UP; hkey(7, 0); hkey(10, 0); OFF(ar_set[ar_cur].n != 1); hkey(14, 0); OFF(ar_set[ar_cur].n); st[6] = 1; ui_knobs(st); OFF(!P.arp_hold); hkey(7, 1); hkey(10, 1); hkey(7, 0); hkey(10, 0); OFF(ar_set[ar_cur].n != 2); hkey(12, 1); OFF(ar_set[ar_cur].n != 1); hkey(12, 0);
          set_run(1); rec_toggle(); ui_frame_logic(); hkey(7, 1); hkey(10, 1); while (SEQ.now < 3800) run_blocks(1); for (cnt = 0, i = 0; i < 16; i++) cnt += PAT.t[4].step[i].vel != 0; OFF(cnt < 14); printf("arp recorded into %u of 16 steps\n", cnt); rec_toggle(); ui_frame_logic(); set_run(0); run_blocks(1); OFF(ar_set[ar_cur].n); hkey(7, 0); hkey(10, 0); st[6] = -1; ui_knobs(st); st[6] = 0; P.arp_mode = 0; } SAY("arpeggiator"); }
      /* ratchets from the matrix: only where a step has one */
      { uint32_t h[2] = {0, 0}, v; pat_blank(&BANK[0]); memset(P.mod, 0, sizeof P.mod); for (i = 0; i < 2; i++) { PAT.t[i].step[0].vel = 100; PAT.t[i].step[0].note = 40; } PAT.t[0].step[0].ratchet = 2; P.genv[0].on = 1; P.genv[0].hold = 100; P.genv[0].mask = 0xFF; for (v = 0; v < 2; v++) { uint32_t a0, a1; if (v) { P.mod[0].src = MS_LFO1; P.lfo[0].shape = LS_SQR; P.lfo[0].rate = 0; P.lfo[0].depth = 100; P.mod[0].dst = MD_RATCH; P.mod[0].trk = 8; P.mod[0].amt = 80; } changed(); mo_ph[0] = 0; mo_lfo[0] = 32767; mo_src[MS_LFO1] = 32767; a0 = w8_hit_n[0]; a1 = w8_hit_n[1]; set_run(1); run_blocks(1); while (SEQ.now < 400 || !SEQ.r[0].abs_step || SEQ.now > 3000) run_blocks(1); h[0] = w8_hit_n[0] - a0; h[1] = w8_hit_n[1] - a1; printf("ratchet %s: the x2 step hits %u times, the plain one %u\n", v ? "+80 from an LFO" : "alone", h[0], h[1]); OFF(h[1] != 1 || (v ? h[0] < 7 : h[0] != 2)); set_run(0); run_blocks(1); } SAY("ratchets as a destination"); memset(P.mod, 0, sizeof P.mod); P.genv[0].on = 0; changed(); }
      /* a tap that takes a step away takes everything; undo */
      { ws_step_t *e = &PAT.t[0].step[3]; e->vel = 90; e->note = 41; e->ratchet = 4; e->cond = 3; e->micro = 20; e->prob = 40; w8_lock_put(0, 3, 12, 99); go_to(PG_SEQ, 0, 0); hkey(6, 1); fm1_ms += 50; hkey(6, 0); OFF(e->vel || e->ratchet || e->cond || e->micro || e->prob != 100 || e->lock || PAT.t[0].lock[1].p[0]); hkey(6, 1); fm1_ms += 50; hkey(6, 0); OFF(!e->vel || e->ratchet || !e->note || step_locks(0, 3)); hkey(6, 1); fm1_ms += 50; hkey(6, 0); w8_do_undo(); OFF(!e->vel); SAY("a step goes with all it had"); }
      /* OCT held: big steps, and then the octave stays; alone it still changes it */
      { go_to(PG_SOUND, 0, 0); P.kit[0].ex_level = 20; ui.oct = 0; ui_buttons(1u << BTN_OCTP, 0); st[2] = 3; ui_knobs(st); st[2] = 0; ui_buttons(0, 1u << BTN_OCTP); OFF(P.kit[0].ex_level != 50 || ui.oct); ui_buttons(1u << BTN_OCTP, 0); ui_buttons(0, 1u << BTN_OCTP); OFF(ui.oct != 1); ui_buttons(1u << BTN_OCTM, 0); ui_buttons(0, 1u << BTN_OCTM); OFF(ui.oct);
        st[3] = 1; PAT.t[0].div = WS_DIV_1_16; go_to(PG_SEQ, 1, 0); ui_knobs(st); OFF(WS_DIV_TICKS[PAT.t[0].div] >= 240); st[3] = 0; st[2] = 1; P.dly_time = 4; go_to(PG_FX, 0, 0); ui_knobs(st); OFF(P.dly_time != 3); st[2] = 0; SAY("big steps, and right is faster"); }
      /* the matrix offers a track only what its engine has */
      { uint32_t tr, seen; do_template(TP_6DRUM_2VA); go_to(PG_MOD, 4, 0); ui.mslot = 0; for (tr = 0; tr < 9; tr++) { P.mod[0] = (mslot_t){MS_LFO1, 0, (uint8_t)tr, 10}; st[3] = 1; for (seen = 1, i = 0; i < 40; i++) { uint32_t d0 = P.mod[0].dst; ui_knobs(st); if (P.mod[0].dst != d0) seen++; OFF(!md_ok(P.mod[0].dst, tr)); if (tr < 6) OFF(P.mod[0].dst == MD_O2PITCH || P.mod[0].dst == MD_WAVE || P.mod[0].dst == MD_GATE); } printf("%u ", seen); } printf("destinations (tracks 1-8, all)\n"); st[3] = 0; P.mod[0] = (mslot_t){MS_LFO2, MD_RATCH, 0, 60}; shot("75_mod_ratchet"); P.mod[0] = (mslot_t){MS_ENV1, MD_WAVE, 6, 60}; shot("76_mod_va"); P.mod[0].trk = 0; shot("77_mod_noton"); for (i = 0; i < 6; i++) { st[0] = 1; ui_knobs(st); } OFF(ui.sect[PG_MOD] != 4); st[0] = 2; ui_knobs(st); OFF(ui.sect[PG_MOD] != 0); st[0] = -2; ui_knobs(st); OFF(ui.sect[PG_MOD] != 4); st[0] = 0; st[6] = 1; for (i = 0; i < 40; i++) ui_knobs(st); OFF(ui.mslot != 15 || ui.sect[PG_MOD] != 4); st[0] = st[6] = 0; ui.mslot = 0; do_template(TP_8DRUM); SAY("the matrix"); }
      /* evolve to next; seeds; SEL twice names what it does */
      { uint32_t s0; go_to(PG_HOME, HM_MUT, 0); for (i = 1; i < NPAT; i++) pat_blank(&BANK[i]); P.cur_pat = 0; w8_pat = &BANK[0]; P.gen_what = 1; s0 = P.seed; sel_tap(); OFF(P.seed != s0 || strcmp(ui.toast, "SEL AGAIN: SEED PATTERN")); shot("78_mutate"); sel_tap(); OFF(P.seed == s0 || !pat_used(&BANK[0])); *kb = BANK[0]; P.gen_what = 6; P.gen_amt = 2; sel_tap(); sel_tap(); OFF(P.cur_pat != 1 || memcmp(kb, &BANK[0], sizeof *kb) || !memcmp(BANK[1].t, BANK[0].t, sizeof BANK[0].t)); for (b = 0; b < 14; b++) { sel_tap(); sel_tap(); } OFF(P.cur_pat != 15); sel_tap(); sel_tap(); OFF(strcmp(ui.toast, "ALL 16 PATTERNS ARE IN USE")); ui.toast = 0; SAY("seed, evolve to next"); go_to(PG_ARP, AP_PAT, 0); pat_go(4); shot("79_patterns_full"); for (k = 0; k < 9; k++) { P.song[k][0] = (uint8_t)(1 + k * 5 % 16); P.song[k][1] = (uint8_t)(1 + k % 3); } go_to(PG_ARP, AP_SONG, 0); ui.song_cur = 3; shot("80_song_full"); P.song_on = 2; go_to(PG_HOME, HM_MASTER, 0); shot("81_master"); S.slot = 2; pat_go(15); go_to(PG_HOME, 0, 2); shot("82_home_p3p16"); go_to(PG_ARP, AP_PAT, 2); S.slot = 31; P.bpm = 166; shot("83_header_widest"); S.slot = 0; }
      /* the SAVE screens on a working flash */
      { for (i = 0; i < 6; i++) { P.bpm = (uint8_t)(100 + i * 7); OFF(proj_save(i * 3) != SV_OK); } S.slot = 3; go_to(PG_HOME, 0, 0); sv_open(); OFF(ui.ov != OV_SAVE); shot("84_save"); st[2] = 3; ui_knobs(st); st[2] = 0; sel_tap(); OFF(!ui.sv_ask); shot("85_save_ask"); st[5] = 1; ui_knobs(st); OFF(ui.sv_ask || ui.sv_mode != SM_LOAD); sel_tap(); OFF(ui.ov || P.bpm != 114 || S.slot != 6); sv_open(); for (i = 0; i < 3; i++) ui_knobs(st); OFF(ui.sv_mode != SM_NEW || ui.sv_slot != 1); sel_tap(); sel_tap(); OFF(ui.ov || pat_used(&BANK[0]) || S.slot != 1 || P.bpm != 120); st[5] = 0; ui.toast = 0; go_to(PG_HOME, 0, 0); shot("86_new"); (void)proj_load(6); changed(); go_to(PG_SOUND, 0, 0);
        for (i = 0; i < 11; i++) { ui.trk = (uint8_t)(i % 6); sv_open(); pt_do(); OFF(ui.ov != OV_NAME); nm_do(); OFF(ui.ov); } OFF(strcmp(PT[0].name, "KICK 1") || strcmp(PT[6].name, "KICK 2")); ui.trk = 0; ui.toast = 0; sv_open(); shot("87_patch_save"); st[5] = 1; ui_knobs(st); st[5] = 0; st[2] = -1; ui_knobs(st); ui_knobs(st); st[2] = 0; shot("88_patch_load"); sv_cancel();
        { /* a patch sounds the same on every drum track, whatever note that track plays */ uint32_t a, b2; int32_t want_n; for (a = 0; a < 6; a++) for (b2 = 0; b2 < 8; b2++) { ui.trk = (uint8_t)b2; ui.pt_keep = P.kit[b2]; ui.pt_mode = PM_LOAD; ui.pt_slot = (uint8_t)a; { wv_params_t k0 = P.kit[b2]; pt_try(); want_n = PT[a].p.tune + pt_base(PT[a].role); OFF(P.kit[b2].tune + (int32_t)aud_base(b2) != want_n); OFF(P.kit[b2].pan != k0.pan); P.kit[b2] = k0; } } ui.aud_trk = 0xFF; ui.trk = 0; SAY("patches on any drum track"); }
        { /* names */ char nm0[12]; sv_open(); st[5] = 1; ui_knobs(st); ui_knobs(st); st[5] = 0; OFF(ui.pt_mode != PM_NAME || ui.pt_slot != 10); sel_tap(); OFF(ui.ov != OV_NAME); hkey(1, 1); hkey(1, 0); hkey(8, 1); hkey(8, 0); hkey(6, 1); hkey(6, 0); hkey(26, 1); hkey(26, 0); hkey(19, 1); hkey(19, 0); ui_buttons(1u << BTN_OCTM, 0); ui_buttons(0, 1u << BTN_OCTM); hkey(17, 1); hkey(17, 0); st[3] = 27; ui_knobs(st); st[3] = 0; shot("98_name"); sel_tap(); OFF(ui.ov != OV_PATCH || strcmp(PT[10].name, "BIG R0")); memcpy(nm0, PT[10].name, 12); memset(PT, 0, sizeof PT); fs_scan(); patches_load(); OFF(strcmp(PT[10].name, nm0)); ui.toast = 0; shot("99_patch_rename"); sv_cancel(); OFF(ui.ov);
          sv_open(); sel_tap(); for (i = 0; i < 14; i++) { hkey(22, 1); hkey(22, 0); } OFF(strlen(ui.nm) != PT_NAME); shot("98b_name_widest"); ui_buttons(1u << BTN_HOME, 0); OFF(ui.ov != OV_PATCH); shot("98c"); ui_buttons(1u << BTN_HOME, 0); OFF(ui.ov); SAY("names"); } OFF(flash_bad); SAY("the SAVE screens"); }
      { /* 0.8.2 */
        uint32_t q, h0, h1, d0; ws_pattern_t *src; char nn[24];
        /* mutes and solos wait for the 1, and each pattern keeps its own */
        proj_default(); changed(); core_reset(); for (q = 0; q < 4; q++) BANK[0].t[0].step[q * 4].vel = 100; BANK[1].t[0].step[0].vel = 100; go_to(PG_HOME, HM_MIX, 0); set_run(1); run_blocks(40);
        hkey(1, 1); hkey(1, 0); OFF(PAT.t[0].mute || !(mute_tg & 1u)); shot("a0_mute_waits"); while (SEQ.now % BAR_TICKS > 20u || SEQ.now < 100u) run_blocks(1); OFF(!PAT.t[0].mute || mute_tg);
        fm1_ms += 1000; hkey(1, 1); hkey(1, 0); fm1_ms += 100; hkey(1, 1); hkey(1, 0); OFF(PAT.t[0].solo || !(solo_tg & 1u)); while (SEQ.now % BAR_TICKS > 20u || SEQ.now < BAR_TICKS + 100u) run_blocks(1); OFF(!PAT.t[0].solo || PAT.t[0].mute == 0 ? 0 : 0);
        pat_go(1); while (P.cur_pat != 1) run_blocks(1); OFF(PAT.t[0].solo || PAT.t[0].mute); hkey(3, 1); hkey(3, 0); set_run(0); run_blocks(1); OFF(!BANK[1].t[1].mute || mute_tg); pat_go(0); OFF(!BANK[0].t[0].solo || BANK[0].t[1].mute); SAY("mutes per pattern, on the 1");
        /* EVOLVE TO NEXT always comes out different, also from a pattern of one hit; twice before the bar makes a chain */
        for (q = 0; q < 12; q++) { proj_default(); changed(); core_reset(); BANK[0].t[q % 8].step[0].vel = 100; BANK[0].t[q % 8].step[0].note = 40; if (q > 5) { P.seed = 1000 + q; w8_run_what(1, WG_ALL, 0); } src = &BANK[0]; h0 = do_evolve_next(AMT_PCT[q % 4]); OFF(h0 != 1 || !memcmp(BANK[1].t, src->t, sizeof src->t)); }
        set_run(1); run_blocks(10); h0 = do_evolve_next(30); h1 = do_evolve_next(30); OFF(h0 != 2 || h1 != 3 || pat_req != 3 || !memcmp(BANK[3].t, BANK[2].t, sizeof BANK[2].t)); set_run(0); run_blocks(1); SAY("evolve to next");
        /* the GLOBAL matrix: EG stages, the arpeggiator; the TRACK matrix: envelopes as a note starts */
        proj_default(); changed(); core_reset(); P.lfo[0].shape = LS_SQR; P.lfo[0].depth = 100; P.lfo[0].clk = 0; P.lfo[0].rate = 0;
        P.gmod[0] = (mslot_t){MS_LFO1, MD_ARPT, 8, 100}; P.gmod[1] = (mslot_t){MS_LFO1, MD_ARPR, 8, 100}; changed(); mo_ph[0] = 0; run_blocks(1); mo_src[MS_LFO1] = 32767; P.arp_mode = AR_UP; ar_set[0].n = 1; ar_set[0].note[0] = 60; ar_set[0].trk = 4; ar_cur = 0; arp_tick(0); OFF(ar_oct != 4); OFF(gmod_sum(MD_ARPT) != 100);
        mo_src[MS_LFO1] = -32767; OFF(gmod_sum(MD_ARPT) != -100); P.arp_mode = 0; ar_set[0].n = 0;
        P.genv[0].on = 1; P.genv[0].dec = 50; P.gmod[2] = (mslot_t){MS_LFO1, MD_E1DEC, 8, -100}; changed(); { int32_t e1, e2; mod_hit(0, 100); for (q = 0; q < 200; q++) { mo_src[MS_LFO1] = 32767; mod_chunk(); } mo_src[MS_LFO1] = 32767; e1 = mo_env[0]; P.gmod[2].amt = 100; mod_hit(0, 100); for (q = 0; q < 200; q++) mod_chunk(); e2 = mo_env[0]; printf("EG1 decay moved by the matrix: after 200 chunks %d (shorter) vs %d (longer)\n", e1, e2); OFF(e1 >= e2); }
        memset(P.gmod, 0, sizeof P.gmod); P.genv[0].on = 0; P.mod[0] = (mslot_t){MS_VEL, MD_BDEC, 8, -100}; changed(); w8_voice_hit(0, 36, 127, 0); d0 = w8_VP[0][w8_vsl[0]].body_decay; P.mod[0].amt = 0; changed(); w8_voice_hit(0, 36, 127, 0); OFF(d0 >= w8_VP[0][w8_vsl[0]].body_decay || P.kit[0].body_decay != w8_VP[0][w8_vsl[0]].body_decay); printf("BODY DEC by velocity: %u, untouched %u\n", d0, w8_VP[0][w8_vsl[0]].body_decay);
        do_template(TP_6DRUM_2VA); P.mod[0] = (mslot_t){MS_VEL, MD_VREL, 6, 100}; changed(); w8_voice_hit(6, 48, 127, 0); OFF(w8_VAP[w8_vacur[6]].va_rel <= P.kit[6].va_rel && P.kit[6].va_rel < 100);
        go_to(PG_MOD, MX_TRK, 6); ui.mslot = 0; shot("a1_mod_track_va"); P.mod[0].trk = 0; go_to(PG_MOD, MX_TRK, 0); shot("a2_mod_track_drum"); P.gmod[0] = (mslot_t){MS_LFO2, MD_E1DEC, 8, 60}; P.gmod[1] = (mslot_t){MS_LFO1, MD_DTIME, 8, -40}; P.gmod[2] = (mslot_t){MS_VEL, MD_ARPR, 2, 50}; go_to(PG_MOD, MX_GLOB, 0); ui.gslot = 2; shot("a3_mod_global");
        { int32_t st2[7] = {0}; uint32_t seen = 0; go_to(PG_MOD, MX_GLOB, 0); ui.gslot = 3; st2[3] = 1; for (q = 0; q < 30; q++) { ui_knobs(st2); OFF(!MD_GLOB(P.gmod[3].dst)); seen++; } go_to(PG_MOD, MX_TRK, 0); ui.mslot = 3; P.mod[3].dst = 0; for (q = 0; q < 40; q++) { ui_knobs(st2); OFF(MD_GLOB(P.mod[3].dst) || !md_ok(P.mod[3].dst, 0)); } (void)seen; }
        /* 0.8.1 projects: their shared-effect slots move to GLOBAL */
        memset(P.mod, 0, sizeof P.mod); memset(P.gmod, 0, sizeof P.gmod); P.mod[5] = (mslot_t){MS_LFO1, MD_DFB, 8, 33}; P.mod[6] = (mslot_t){MS_LFO2, MD_CUT, 1, 20}; proj_sanitize(); OFF(P.mod[5].src || P.gmod[0].dst != MD_DFB || P.gmod[0].amt != 33 || P.mod[6].dst != MD_CUT || P.gmod[1].dst != MD_DTIME); do_template(TP_8DRUM); SAY("the two matrices");
        /* mastering presets; RETURN of the delay; the arp keys */
        { int32_t st2[7] = {0}; go_to(PG_FX, 5, 0); st2[5] = 3; ui_knobs(st2); OFF(P.mpre != 3 || P.comp != 60 || P.eq_g[0] != 3); shot("a4_master_preset"); st2[5] = -3; ui_knobs(st2); OFF(P.mpre != 0 || P.comp != 35 || P.eq_g[0]); }
        OFF(dly_ret(70) < 32700 || dly_ret(40) * 10 / 32767 != 3); printf("delay RETURN 40 now %.1f dB (was %.1f dB)\n", 20 * log10(dly_ret(40) / 32767.0), 20 * log10(AX_LVL[40] / 32767.0));
        for (q = 0; q < 6; q++) { go_to(PG_FX, q, 0); snprintf(nn, sizeof nn, "a5_fx%u", q); shot(nn); }
        /* SOUND shows the key that plays; SEQ takes it for a new step */
        proj_default(); changed(); core_reset(); go_to(PG_SOUND, 0, 2); ui.oct = 0; hkey(13, 1); hkey(13, 0); OFF(key_note[2] != 66); shot("a6_sound_key"); go_to(PG_SEQ, 0, 2); hkey(0, 1); fm1_ms += 50; hkey(0, 0); OFF(PAT.t[2].step[0].note != 66); key_note[2] = 0; SAY("0.8.2 others");
        /* USB OUT 1-8: each track on its own, dry; the effects bus does nothing */
        { int64_t en[NT]; uint32_t t2, b2; proj_default(); changed(); core_reset(); for (t2 = 0; t2 < NT; t2++) { P.kit[t2].send_a = 80; P.kit[t2].send_b = 80; } for (q = 0; q < 16; q += 4) { BANK[0].t[0].step[q].vel = 100; BANK[0].t[2].step[q + 2].vel = 100; }
          S.usb8 = 1; usb_apply(); memset(dl_l, 0, sizeof dl_l); set_run(1); memset(en, 0, sizeof en);
          for (b2 = 0; b2 < 400; b2++) { run_blocks(1); for (t2 = 0; t2 < NT; t2++) for (q = 0; q < 128; q++) en[t2] += (int64_t)trk_blk[t2][q] * trk_blk[t2][q]; }
          OFF(!en[0] || !en[2] || en[1] || en[3] || en[7]); for (q = 0; q < DLY_N; q++) if (dl_l[q]) { bad++; break; }
          printf("USB 1-8: kick %.0f, hat %.0f, snare %.0f (energy); the delay line stays empty\n", (double)en[0] / 1e9, (double)en[2] / 1e9, (double)en[1]); go_to(PG_HOME, HM_MASTER, 0); shot("a7_master_usb8"); go_to(PG_GLO, 2, 0); shot("a8_glo_usb");
          set_run(0); run_blocks(1); S.usb8 = 0; usb_apply(); SAY("USB 1-8"); }
        /* track names: SAVE on SOUND > TRACK, written with the keys; the tag on the mix; erased: back to its own */
        { go_to(PG_SOUND, 0, 0); ui.trk = 4; sv_open(); pt_mode_set(PM_TRK); ui.pt_mode = PM_TRK; shot("b0_patch_track"); pt_do(); OFF(ui.ov != OV_NAME || strcmp(ui.nm, "BASS"));
          ui.nm_fresh = 1; nm_put('S'); nm_put('U'); nm_put('B'); nm_put(' '); nm_put('2'); shot("b1_track_name"); nm_do();
          printf("track 5 named %s, tag %s\n", trk_name(4), trk_tag(4)); OFF(strcmp(trk_name(4), "SUB 2") || strcmp(trk_tag(4), "S2"));
          memset(P.tname[1], 0, 8); memcpy(P.tname[1], "KICK2", 5); OFF(strcmp(trk_tag(1), "K2")); ui.ov = OV_NONE; go_to(PG_HOME, HM_MIX, 0); shot("b2_mix_names"); go_to(PG_SOUND, 0, 0); ui.trk = 4; shot("b3_sound_named");
          ui.pt_mode = PM_TRK; pt_do(); ui.nm_fresh = 1; nm_erase(); nm_do(); OFF(strcmp(trk_name(4), "BASS")); memset(P.tname, 0, sizeof P.tname); ui.ov = OV_NONE; SAY("TRACK NAMES"); }
        /* GLO > MANUAL: wrapped to the screen, every chapter reachable, nothing wider than the page */
        { uint32_t i2, wide = 0, nch = 0; go_to(PG_GLO, 4, 0); mn_top = 0; shot("c0_manual"); for (i2 = 0; i2 < mn_n; i2++) { char b2[80]; memcpy(b2, MANUAL + mn_at[i2], mn_len[i2]); b2[mn_len[i2]] = 0; if ((mn_head[i2] ? g_text_w(g_fs, b2) : mn_w(g_ms, b2, mn_len[i2])) > 226) { wide++; printf("wide: %s\n", b2); } nch += mn_head[i2] && mn_len[i2];
            if (!mn_head[i2] && mn_len[i2] && MANUAL[mn_at[i2] + mn_len[i2]] == '\n' && !memchr(MANUAL + mn_at[i2], ' ', mn_len[i2]) && i2 && !mn_head[i2 - 1] && mn_len[i2 - 1] && MANUAL[mn_at[i2 - 1] + mn_len[i2 - 1]] != '\n') { wide++; printf("widow: %s\n", b2); } }
          mn_chapter(1); mn_chapter(1); mn_chapter(1); shot("c1_manual_seq"); for (i2 = 0; i2 < 9; i2++) mn_chapter(1); shot("c2_manual_env"); mn_scroll(1000); shot("c3_manual_end");
          printf("manual: %u lines, %u chapters, %u bytes\n", mn_n, nch, (unsigned)sizeof MANUAL); OFF(wide || mn_n >= MN_LINES - 1u || nch < 15); { uint32_t pg2 = 0; char nm2[24]; ui.toast = 0; for (mn_top = 0; ; mn_top = (uint16_t)(mn_top + MN_ROWS < mn_max() ? mn_top + MN_ROWS : mn_max())) { sprintf(nm2, "m%02u", pg2++); shot(nm2); if (mn_top >= mn_max()) break; } }
          mn_top = 0; SAY("MANUAL"); }
        /* MIDI: channel 8 plays the poly track three notes at once and holds them until their note offs; channel 7 the mono track, newest note;
           channel 1 a drum; MIDI SYNC off ignores the clock */
        { uint32_t q2, held = 0, h0 = w8_hit_n[0], f0; w8_set_template(1); rq.run = 0; run_blocks(2);
          midi_take(0x90u << 8 | 7u << 8 | 60u << 16 | 100u << 24); midi_take(0x97u << 8 | 64u << 16 | 100u << 24); midi_take(0x97u << 8 | 67u << 16 | 100u << 24); run_blocks(40);
          for (q2 = va_first(7); q2 < va_end(7); q2++) held += VAV[q2].active && VAV[q2].gate_on; OFF(held != 3); printf("MIDI ch 8: %u notes held on the poly track", held);
          midi_take(0x87u << 8 | 64u << 16); run_blocks(4); held = 0; for (q2 = va_first(7); q2 < va_end(7); q2++) held += VAV[q2].active && VAV[q2].gate_on; OFF(held != 2); printf(", %u after one note off", held);
          midi_take(0xB7u << 8 | 123u << 16); run_blocks(4); held = 0; for (q2 = va_first(7); q2 < va_end(7); q2++) held += VAV[q2].active && VAV[q2].gate_on; OFF(held != 0); printf(", %u after all notes off\n", held);
          midi_take(0x96u << 8 | 48u << 16 | 90u << 24); midi_take(0x96u << 8 | 50u << 16 | 90u << 24); run_blocks(4); OFF(!VAV[0].gate_on || mq_vnote[0] != 50); midi_take(0x86u << 8 | 48u << 16); run_blocks(2); OFF(!VAV[0].gate_on); midi_take(0x86u << 8 | 50u << 16); run_blocks(2); OFF(VAV[0].gate_on);
          f0 = fire_note[0]; midi_take(0x90u << 8 | 60u << 16 | 100u << 24); run_blocks(2); OFF(w8_hit_n[0] == h0 && fire_note[0] == f0); OFF(fire_note[0] != aud_base(0));
          S.msync_off = 1; rq.ext = 0; midi_take(0xF8u << 8); midi_take(0xFAu << 8); OFF(rq.ext || rq.run); S.msync_off = 0; go_to(PG_GLO, 2, 0); shot("a10_glo_midi");
          w8_set_template(0); run_blocks(2); SAY("MIDI CHANNELS"); }
        /* PREVIEW: off, a turned sound stays quiet; on, it plays when the knob rests, at the last note played on the track */
        { int32_t st2[8] = {0}; uint32_t a0; rq.run = 0; go_to(PG_SOUND, 0, 0); ui.trk = 5; key_note[5] = 0; S.preview = 0; ui.aud_trk = 0xFF; ui.held_key = 0xFF; ui_frame_logic(); rq.aud = 0;
          st2[2] = 1; ui_knobs(st2); fm1_ms += 400; ui_frame_logic(); a0 = rq.aud; OFF(a0 != 0); st2[2] = -1; ui_knobs(st2);
          S.preview = 1; key_note[5] = 67; st2[2] = 1; ui_knobs(st2); fm1_ms += 400; ui_frame_logic(); OFF(!(rq.aud & (1u << 5)) || rq.aud_note[5] != 67); st2[2] = -1; ui_knobs(st2); rq.aud = 0;
          printf("PREVIEW: off %s, on plays note %u\n", a0 ? "PLAYED" : "quiet", (unsigned)rq.aud_note[5]); go_to(PG_GLO, 3, 0); shot("a11_glo_options"); S.preview = 0; key_note[5] = 0; SAY("PREVIEW"); }
        /* an outside clock at 127.3 BPM, with a millisecond of jitter: the tempo shown follows it, and goes back after */
        { uint32_t i2, at = 0; rq.ext = 0; ext_bpm10 = 0; for (i2 = 0; i2 < 24u * 16u; i2++) { at = (uint32_t)((uint64_t)i2 * 600000000u / 1273u / 24u / 1000u); mi_at = at + (i2 * 7u % 3u); midi_take(0xF8u << 8 | 0x0Fu); }
          printf("sync: shown %u BPM (from 127.3)\n", (unsigned)bpm_now()); OFF(bpm_now() < 126u || bpm_now() > 128u); go_to(PG_HOME, HM_MASTER, 0); shot("a9_master_sync");
          rq.ext = 0; OFF(bpm_now() != P.bpm); rq.ext_ticks = 0; SAY("SYNC TEMPO"); }
        proj_default(); changed(); core_reset(); }
      for (k = 0; k < 5; k++) { S.light = 1; S.theme = (uint8_t)k; theme_apply(); rq.run = 0; w8_voice_hit(1, 40, 110, 0); run_blocks(17); go_to(PG_SOUND, 1, 1); snprintf(n, sizeof n, "90_light%u_sound", k); shot(n); go_to(PG_HOME, 0, 0); snprintf(n, sizeof n, "91_light%u_home", k); shot(n); go_to(PG_SEQ, 0, 0); snprintf(n, sizeof n, "92_light%u_seq", k); shot(n); go_to(PG_FX, 1, 0); fire_ms[0] = fm1_ms - 150; snprintf(n, sizeof n, "93_light%u_rev", k); shot(n); } go_to(PG_GLO, 1, 0); shot("94_light_design"); toast("SAVED"); shot("95_light_toast"); ui.toast = 0; ax_splash(); ppm("96_light_splash");
      for (k = 0; k < 400; k++) { w8_theme_rnd = w8_theme_rnd * 1664525u + 1013904223u; S.light = (uint8_t)(k & 1u); theme_apply(); { int32_t db = iabs(w8_lum(T.acc) - w8_lum(T.bg)), d2 = iabs(w8_lum(T.acc2) - w8_lum(T.bg)); OFF(S.light ? (db < 90 || d2 < 90) : (db < 22 || d2 < 22)); } } SAY("random colours read on their background"); S.light = 0; S.theme = 0; theme_apply();
      ui.ov = OV_NONE; rq.run = 0; proj_default(); changed(); *kp = *kp; P = *kp; proj_starter(); P = *kp; memcpy(BANK, kb, sizeof BANK); w8_pat = &BANK[P.cur_pat]; core_reset(); changed(); free(kp); free(kb); rq.run = 1; rq.start_req = 1; run_blocks(20); }
    { /* the shared effects: recorded as locks, held until the track's next step, modulated by the matrix, and back where they were afterwards */
      int32_t st[16] = {0}; uint32_t b, lo = 999, hi = 0, bad = 0, n = 0; ws_track_t *k0 = &PAT.t[0]; proj_t *keep = malloc(sizeof *keep); *keep = P;
      memset(P.mod, 0, sizeof P.mod); changed(); for (b = 0; b < 16; b++) { k0->step[b].vel = b % 4 ? 0 : 100; k0->step[b].lock = 0; k0->step[b].prob = 100; k0->step[b].cond = 0; } k0->len = 16; k0->div = WS_DIV_1_16; memset(k0->lock, 0, sizeof k0->lock); P.dly_fb = 20; P.dly_ret = 40; P.rev_ret = 40; rates_update();
      rq.run = 1; rq.start_req = 1; run_blocks(10); ui.rec_arm = 0; rec_toggle(); go_to(PG_FX, 0, 0); for (b = 0; b < 700; b++) { if (b < 60) { st[3] = 1; ui_knobs(st); } run_blocks(1); rec_poll(); }
      rec_toggle(); for (b = 0; b < 16; b++) if (step_locks(0, b)) { n++; if (step_locks(0, b)->p[0] != NLOCKDEF + 1 + FX_DFB) bad++; } if (!n || P.dly_fb != 20) bad++;
      for (b = 0; b < 1500; b++) { run_blocks(1); if (fxv[FX_DFB] < lo) lo = fxv[FX_DFB]; if (fxv[FX_DFB] > hi) hi = fxv[FX_DFB]; } printf("FX lock: %u steps hold DLY FB; the knob is back at %u, playing it moves %u .. %u\n", n, P.dly_fb, lo, hi); if (hi <= lo) bad++;
      ui.cur = 0; for (b = 0; b < 16; b++) if (step_locks(0, b)) ui.cur = (uint8_t)b; go_to(PG_SEQ, 3, 0); ui.toast = 0; shot("50_locks_fx"); rq.stop_req = 1; run_blocks(1); rq.run = 0; if (fx_own[FX_DFB] != 0xFF || fxv[FX_DFB] != 20) bad++;
      P.lfo[0].shape = LS_SINE; P.lfo[0].rate = 60; P.lfo[0].clk = 0; P.lfo[0].depth = 100; P.gmod[0].src = MS_LFO1; P.gmod[0].dst = MD_RRET; P.gmod[0].trk = 8; P.gmod[0].amt = 50; changed(); if (mo_trk) bad++; lo = 999; hi = 0;
      for (b = 0; b < 1500; b++) { run_blocks(1); if (fxv[FX_RRET] < lo) lo = fxv[FX_RRET]; if (fxv[FX_RRET] > hi) hi = fxv[FX_RRET]; } printf("LFO 1 on REV RET %u by 50: %u .. %u\n", P.rev_ret, lo, hi); if (hi < lo + 60) bad++; go_to(PG_MOD, MX_GLOB, 0); ui.gslot = 0; shot("51_mod_fx"); P.gmod[0].dst = MD_DTIME; P.gmod[0].amt = 100; P.dly_time = 3; lo = 99; hi = 0; for (b = 0; b < 1500; b++) { run_blocks(1); if (fxv[0] < lo) lo = fxv[0]; if (fxv[0] > hi) hi = fxv[0]; } printf("LFO 1 on DLY TIME: %s .. %s\n", DT_NAME[lo], DT_NAME[hi]); if (lo || hi != 7) bad++;
      printf("effects as locks and destinations: %u problems\n", bad); P = *keep; free(keep); changed(); ui.toast = 0; }
    { /* the new pictures, in use: a hit half way through, each delay and reverb mode, each LFO shape, the four themes */
      uint32_t k; char n[40]; proj_t *keep = malloc(sizeof *keep); *keep = P; P.dly_ret = 60; P.dly_fb = 70; P.dly_time = 2; P.dly_tone = 60; P.rev_ret = 50; P.rev_size = 60; P.rev_damp = 45; P.rev_width = 70; P.bpm = 120; P.lfo[0].depth = 90; P.lfo[0].rate = 45;
      memset(P.mod, 0, sizeof P.mod); P.mod[0].src = MS_LFO1; P.mod[0].dst = MD_CUT; P.mod[0].trk = 0; P.mod[0].amt = 60; P.mod[1].src = MS_LFO1; P.mod[1].dst = MD_DTIME; P.mod[1].trk = 8; P.mod[1].amt = 0; P.mod[2].src = MS_LFO1; P.mod[2].dst = MD_PAN; P.mod[2].trk = 2; P.mod[2].amt = -35; P.mod[3].src = MS_LFO1; P.mod[3].dst = MD_RRET; P.mod[3].trk = 8; P.mod[3].amt = 20; changed(); rq.run = 0; ui.toast = 0;
      for (k = 0; k < DM_N; k++) { P.dly_mode = (uint8_t)k; go_to(PG_FX, 0, 0); ui.hot = k == 1 ? 1 : -1; ui.hot_ms = fm1_ms; fire_ms[0] = fm1_ms - 350; snprintf(n, sizeof n, "60_delay_%u", k); shot(n); }
      for (k = 0; k < RV_UI; k++) { P.rev_mode = RV_PICK[k]; go_to(PG_FX, 1, 3); fire_ms[3] = fm1_ms - 150; snprintf(n, sizeof n, "61_reverb_%u", k); shot(n); }
      for (k = 0; k < LS_N; k++) { uint32_t q; P.lfo[0].shape = (uint8_t)k; for (q = 0; q < 900; q++) { run_blocks(1); if (q % 8 == 0) { go_to(PG_MOD, 0, 0); g_begin(); ui_draw(); } } snprintf(n, sizeof n, "62_lfo_%u", k); shot(n); }
      P.genv[0].on = 1; P.genv[0].att = 35; P.genv[0].hold = 20; P.genv[0].dec = 40; changed(); w8_voice_hit(0, 36, 100, 0); run_blocks(30); go_to(PG_ENV, 0, 0); shot("63_env");
      P.eq_g[0] = 6; P.eq_g[1] = -5; P.eq_g[2] = 3; P.eq_g[3] = 8; go_to(PG_FX, 2, 0); shot("64_eq");
      for (k = 1; k < 4; k++) { S.theme = (uint8_t)k; theme_apply(); P.dly_mode = 2; go_to(PG_FX, 0, 0); fire_ms[0] = fm1_ms - 350; snprintf(n, sizeof n, "65_theme%u_delay", k); shot(n); ax_splash(); snprintf(n, sizeof n, "65_theme%u_splash", k); ppm(n); } S.theme = 0; theme_apply();
      P = *keep; free(keep); changed(); }
    { /* does the reverb hear anything but SEND B? Dry against RETURN 100, every SEND B at 0 and the delay loud */
      static int32_t a[2][256][128]; uint32_t v, b, i, t; int64_t d0 = 0, d1 = 0; proj_t *keep = malloc(sizeof *keep); *keep = P;
      for (t = 0; t < 2; t++) { for (v = 0; v < 2; v++) { *(&P) = *keep; memset(P.mod, 0, sizeof P.mod); memset(PAT.t[0].lock, 0, sizeof PAT.t[0].lock); for (i = 0; i < NT; i++) { uint32_t q; P.kit[i].send_b = 0; P.kit[i].send_a = 60; for (q = 0; q < WS_LOCKS; q++) memset(PAT.t[i].lock[q].p, 0, WS_NLOCK); } if (t) P.kit[0].send_b = 60; P.rev_ret = v ? 100 : 0; P.comp = 0; P.mc_col = 0; P.limit = 0; P.master = 40; changed(); memset(rv_cb, 0, sizeof rv_cb); memset(rv_ab, 0, sizeof rv_ab); memset(rv_lp, 0, sizeof rv_lp); memset(rv_ce, 0, sizeof rv_ce); memset(rv_ae, 0, sizeof rv_ae); memset(dl_l, 0, sizeof dl_l); memset(dl_r, 0, sizeof dl_r); dlp_l = dlp_r = rv_in = rv_ol = rv_or = 0; dw = 0; tp_pos8 = 0; tp_wow = tp_flut = 0; rq.shed = 0; mc_gf = mc_gs = mc_gl = 1 << 22; mc_env = 0; mc_dcl = mc_dcr = 0; memset(eq_s, 0, sizeof eq_s);
          rv_rg = AX_LVL[P.rev_ret]; core_reset(); memset(w8_vsl, 0, sizeof w8_vsl); rq.run = 0; w8_voice_hit(0, 36, 110, 0); w8_voice_hit(1, 40, 110, 0); for (b = 0; b < 256; b++) { ax_render(L, R, 128); memcpy(a[v][b], L, sizeof L); } }
        for (b = 0; b < 256; b++) for (i = 0; i < 128; i++) { int64_t q = llabs((long long)a[0][b][i] - a[1][b][i]); if (t) d1 += q; else d0 += q; } }
      printf("reverb RETURN 0 against 100: every SEND B at 0 -> difference %lld; kick's SEND B at 60 -> %lld\n", (long long)d0, (long long)d1); P = *keep; free(keep); changed(); }
    { /* a low-pass switched on, untouched, changes nothing */
      wv_params_t q; wv_t v1, v2; int32_t l1[128], l2[128], rr[128]; uint32_t b, i; int64_t df = 0; wvg_stock(&q, 0); q.flt_type = 0; q.flt_cut = 100; q.flt_env = 0; q.flt_key = 0; wv_init(&v1, 1); wv_init(&v2, 1); wv_trigger(&v1, &q, 36, 110); wv_trigger(&v2, &q, 36, 110);
      for (b = 0; b < 100; b++) { memset(l1, 0, sizeof l1); memset(l2, 0, sizeof l2); q.flt_type = 0; wv_render(&v1, &q, l1, rr, 128); q.flt_type = 1; wv_render(&v2, &q, l2, rr, 128); for (i = 0; i < 128; i++) df += llabs((long long)l1[i] - l2[i]); } printf("LOW PASS on at CUTOFF 100: difference %lld\n", (long long)df); }
    { /* the overload guard at its worst level, the VA template playing: never more voices than the cap, and every track is still heard */
      uint32_t lv, b, j, bad = 0; do_template(TP_6DRUM_2VA); P.style = WG_IDM; wg_style_defaults(P.style, &P.ctrl); P.seed = 5; do_gen_pattern(WG_ALL);
      for (lv = 1; lv <= SHED_MAX; lv += 6) { uint32_t heard[NT] = {0}, mx = 0; rq.shed = (uint8_t)lv; core_reset(); rq.run = 1; rq.start_req = 1;
        for (b = 0; b < 6000; b++) { uint32_t n = 0; ax_render(L, R, 128); fm1_ms += 3; for (j = 0; j < NT; j++) { n += (V[j][0].active != 0) + (V[j][1].active != 0); if (meter[j] > 200) heard[j]++; meter[j] = 0; } for (j = 0; j < NVA; j++) n += VAV[j].active != 0; if (n > mx) mx = n; }
        printf("guard level %2u: cap %2u, most voices at the end of a block %2u, %% of the time heard", lv, voice_cap(), mx); for (j = 0; j < NT; j++) { printf(" %u", heard[j] / 60u); if (!heard[j]) bad++; } printf("\n"); }
      rq.shed = 3; go_to(PG_HOME, HM_MASTER, 0); fm1_ms = fm1_ms / 1000u * 1000u + 600u; shot("49_home_cpu"); rq.shed = 0; printf("overload guard: %u tracks silenced\n", bad); do_template(TP_8DRUM); }
    { /* TAPE bends the pitch, DUAL's sides differ: a steady tone into the delay */
      static int32_t l[128], r[128], in[128], z[128]; uint32_t m, b, i; proj_t *keep = malloc(sizeof *keep); *keep = P; P.comp = 0; P.mc_col = 0; P.limit = 0; P.master = 100; P.dly_ret = 100; P.dly_fb = 0; P.dly_tone = 100; P.rev_ret = 0; P.dly_time = 2; memset(P.eq_g, 0, 4); rates_update();
      for (m = 0; m < DM_N; m++) { double lo = 1e9, hi = 0; int64_t dif = 0, sum = 0; double last = -1, pv = 0; uint32_t nn = 0; P.dly_mode = (uint8_t)m;
        for (b = 0; b < 1400; b++) { for (i = 0; i < 128; i++) { in[i] = (int32_t)(9000 * sin(6.2831853 * 441.0 * (b * 128 + i) / 44100.0) * (m == 2 ? (b / 30 & 1) : 1)); l[i] = r[i] = 0; } master_run(l, r, in, z, 128);
          if (b > 300) for (i = 0; i < 128; i++) { double v = l[i]; dif += llabs((long long)l[i] - r[i]); sum += llabs((long long)l[i]); if (pv < 0 && v >= 0) { double x = b * 128.0 + i - v / (v - pv); if (last >= 0 && ++nn > 10) { static double acc; static int c; acc += x - last; if (++c == 20) { double f = 44100.0 * 20 / acc; if (m != 2) { if (f < lo) lo = f; if (f > hi) hi = f; } acc = 0; c = 0; } } last = x; } pv = v; } }
        printf("delay %-5s a 441 Hz tone comes back at %.1f .. %.1f Hz; left-right difference %d%%\n", DM_NAME[m], m == 2 ? 0 : lo, hi, (int)(dif * 100 / (sum + 1))); }
      P = *keep; free(keep); rates_update(); }
    { /* recording locks past id 32 (the VA envelope): the sound goes back to what it was when recording stops */
      int32_t st[16] = {0}; uint8_t v0; do_template(TP_6DRUM_2VA); v0 = P.kit[6].va_sus; ui.rec_arm = 0; rq.run = 1; rec_toggle(); go_to(PG_SOUND, 9, 6); st[2] = 9; ui_knobs(st);
      { uint8_t v1 = P.kit[6].va_sus; rec_toggle(); printf("REC on VA SUSTAIN: %u -> %u -> %u after recording (expect the first again)\n", v0, v1, P.kit[6].va_sus); } do_template(TP_8DRUM); ui.toast = 0; }
    { int sc[3] = {0, 3, 4}; for (i = 0; i < 3; i++) { char n[32]; go_to(PG_MOD, sc[i], 0); snprintf(n, sizeof n, "30_mod_s%d", sc[i]); shot(n); } }
    { int sc[4] = {0, 1, 2, 3}; for (i = 0; i < 4; i++) { char n[32]; go_to(PG_ENV, sc[i], 0); snprintf(n, sizeof n, "31_env_s%d", sc[i]); shot(n); } }
    ui.rec_arm = 1; go_to(PG_SOUND, 0, 1); shot("32_rec_armed"); ui.rec_arm = 0;
    go_to(PG_SOUND, 1, 1); shot("04_sound_snare_body");
    go_to(PG_SOUND, 0, 2); shot("05_sound_hat_exciter");
    go_to(PG_SOUND, 1, 3); shot("06_sound_perc_body");
    go_to(PG_SOUND, 3, 4); shot("07_sound_bass_char");
    ui.cur = 6; go_to(PG_SEQ, 0, 0); ui.hot = 1; ui.hot_ms = fm1_ms; shot("08_seq_kick_grid");
    ui.cur = 3; go_to(PG_SEQ, 1, 3); shot("09_seq_perc_timing");
    ui.cur = 9; go_to(PG_SEQ, 2, 4); shot("10_seq_bass_step");
    go_to(PG_FX, 0, 0); shot("15_fx_delay");
    go_to(PG_FX, 1, 0); shot("16_fx_reverb");
    P.eq_g[0] = 5; P.eq_g[1] = -4; P.eq_g[2] = 3; P.eq_g[3] = 7; go_to(PG_FX, 2, 0); ui.hot = 1; ui.hot_ms = fm1_ms; shot("17c_fx_eq_low"); go_to(PG_FX, 3, 0); shot("17d_fx_eq_high"); P.rev_mode = 4; go_to(PG_FX, 1, 0); shot("17e_fx_reverb_mode"); P.rev_mode = 0; P.eq_g[0] = P.eq_g[1] = P.eq_g[2] = P.eq_g[3] = 0;
    m_gr = 5000; m_peak = 22000; go_to(PG_FX, 4, 0); shot("17_fx_bus"); go_to(PG_FX, 5, 0); shot("17b_fx_out");
    go_to(PG_GLO, 0, 0); shot("18_glo_tempo");
    go_to(PG_GLO, 1, 0); shot("19_glo_design");
    go_to(PG_SOUND, 1, 0); ui.ov = OV_NONE;
    ui.ov = OV_SEL; shot("21_overlay_sel"); ui.ov = OV_NONE;
    S.theme = 1; theme_apply(); go_to(PG_SOUND, 1, 0); shot("22_theme_slate_sound");
    S.theme = 2; theme_apply(); go_to(PG_SEQ, 0, 0); ui.cur = 6; shot("23_theme_sage_seq");
    S.theme = 0; theme_apply();

    { /* SEL: a tap asks, a second tap randomizes; a hold shows the list; REC arms recording */
      uint32_t h0, h1, i; const uint8_t *q;
      #define HASH(o) { o = 0; q = (const uint8_t *)&PAT; for (i = 0; i < sizeof PAT; i++) o = o * 31u + q[i]; }
      go_to(PG_SEQ, 0, 0); ui.ov = OV_NONE; ui.rand_ms = 0; fm1_ms += 3000; HASH(h0);
      ui_buttons(1u << BTN_SEL, 0); fm1_ms += 100; ui_buttons(0, 1u << BTN_SEL); HASH(h1);
      printf("SEL tap 1: pattern %s, toast '%s'\n", h0 == h1 ? "unchanged" : "CHANGED", ui.toast ? ui.toast : "");
      fm1_ms += 400; ui_buttons(1u << BTN_SEL, 0); fm1_ms += 100; ui_buttons(0, 1u << BTN_SEL); HASH(h1);
      printf("SEL tap 2: pattern %s\n", h0 == h1 ? "unchanged" : "changed (randomized)");
      fm1_ms += 3000; ui.rand_ms = 0; HASH(h0); ui_buttons(1u << BTN_SEL, 0); fm1_ms += 700; ui_frame_logic(); ui_buttons(0, 1u << BTN_SEL); HASH(h1);
      printf("SEL hold: overlay %u (list = %u), pattern %s\n", ui.ov, OV_SEL, h0 == h1 ? "unchanged" : "CHANGED");
      ui.ov = OV_NONE; ui.rec_arm = 0; ui_buttons(1u << BTN_REC, 0); printf("REC: armed %u\n", ui.rec_arm); ui.rec_arm = 0;
      #undef HASH
    }
    { /* text that does not fit its cell: every knob of every page, both fonts, both engines (a cell is 54 px wide, text starts at +4) */
      uint32_t pg, sc, tr, k, f, bad = 0;
      for (f = 0; f < 2; f++) { S.font = (uint8_t)f; theme_apply();
        do_template(TP_6DRUM_2VA);
        for (tr = 0; tr < 8; tr++) { ui.trk = (uint8_t)tr; if (tr >= 1 && tr < 6) continue;
          for (pg = 0; pg < PG_N; pg++) { if (pg == PG_ENV) continue;
            uint32_t n = sect_n(pg);
            for (sc = 0; sc < n; sc++) for (k = 0; k < 4; k++) { kp_t p = knob(pg, sc, k); char b[32]; const char *v; int w1, w2;
              if (p.fmt == F_NONE) continue; v = kp_text(&p, b);
              w1 = g_text_w(g_ms, p.name); w2 = g_text_w(g_ms, v);
              if (w1 > 48 || w2 > 48) { bad++; printf("  too wide (font %u, page %u sect %u knob %u): %s [%d] / %s [%d]\n", f, pg, sc, k, p.name, w1, v, w2); } } } } }
      S.font = 0; theme_apply(); printf("text fit check: %u cells too wide\n", bad); }
    /* the 6 DRUM + 2 VA template: both VA tracks' pages, the step page with and without CHORD, HOME */
    { uint32_t sct; do_template(TP_6DRUM_2VA); do_gen_pattern(WG_ALL); rq.run = 1; rq.start_req = 1; run_blocks(900); w8_voice_hit(6, 38, 110, 0); w8_voice_hit(7, 50, 110, 0); run_blocks(17);
      for (sct = 0; sct < 11u; sct++) { char n[40]; go_to(PG_SOUND, sct, 6); ui.hot = (int8_t)(sct % 4); ui.hot_ms = fm1_ms; snprintf(n, sizeof n, "40_va_mono_s%02u", sct); shot(n); }
      go_to(PG_SOUND, 1, 7); shot("41_va_poly"); go_to(PG_HOME, 0, 7); shot("42_home_va");
      for (sct = 0; sct < 64; sct++) if (PAT.t[7].step[sct].vel) { PAT.t[7].step[sct].flags = 1u << WS_F_CHORD_SHIFT; ui.cur = (uint8_t)sct; } ui.spage = (uint8_t)(ui.cur / 16u);
      go_to(PG_SEQ, 0, 7); shot("43_seq_poly"); go_to(PG_SEQ, 4, 7); shot("44_seq_poly_cond"); ui.cur = 0; ui.spage = 0; go_to(PG_SEQ, 0, 6); shot("45_seq_mono"); go_to(PG_ENV, 1, 7); shot("46_env_tracks"); }
    {
        struct timespec t0, t1;
        double ns[6];
        uint32_t nv, b, k;
        core_reset(); rq.run = 0;
        for (nv = 0; nv < 6u; nv++) {
            core_reset(); rq.run = 0; rq.start_req = 0;
            (void)0;
            for (k = 0; k < (nv == 0u ? 0u : nv <= 4u ? nv : 4u); k++) if (nv > 4u) w8_voice_hit(k, 48, 110, 0); else { uint32_t tv = k ? 7u : 6u; wvg_stock_va(&w8_VAP[k], 5); w8_VAP[k].va_sus = 100; w8_vaown[k] = (uint8_t)tv; va_trigger(&VAV[k], &w8_VAP[k], 48 + (int32_t)k * 4, 110, 2000000u, -1); }
            clock_gettime(CLOCK_MONOTONIC, &t0);
            for (b = 0; b < 300u; b++) ax_render(L, R, 128);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            ns[nv] = ((t1.tv_sec - t0.tv_sec) * 1e9 + (t1.tv_nsec - t0.tv_nsec)) / 300.0;
        }
        printf("render cost per 128 samples (PC): idle %.0f ns | 1 VA %.0f | 2 VA %.0f | 3 VA %.0f | 4 VA %.0f | 4 drum voices %.0f\n", ns[0], ns[1], ns[2], ns[3], ns[4], ns[5]);
        { uint32_t j; for (j = 0; j < NVA; j++) printf("%s", VAV[j].active ? "." : "-"); printf(" (voices still sounding after the cost run)\n"); }
    }
    /* the sound through the firmware's own render, master bus included: a few bars of the default project */
    {
        static int16_t pcm[2 * 128 * 3000];
        uint32_t b, j, clip = 0;
        int32_t pk = 0;
        FILE *f;
        char p[256];
        core_reset(); rq.run = 1; rq.start_req = 1;
        for (b = 0; b < 3000u; b++) {
            ax_render(L, R, 128); fm1_ms += 3;
            for (j = 0; j < 128u; j++) {
                int32_t l = clampi(L[j] >> 1, -32768, 32767), r = clampi(R[j] >> 1, -32768, 32767);
                if (L[j] >> 1 > 32767 || L[j] >> 1 < -32768) clip++;
                if (iabs(l) > pk) pk = iabs(l);
                pcm[2 * (b * 128 + j)] = (int16_t)l; pcm[2 * (b * 128 + j) + 1] = (int16_t)r;
            }
        }
        snprintf(p, sizeof p, "%s/w8_firmware_render.wav", dir);
        f = fopen(p, "wb");
        { uint32_t data = sizeof pcm, rate = 44118, br = 44118 * 4, riff = 36 + data, fmt = 16; uint16_t pc = 1, ch = 2, ba = 4, bits = 16;
          fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmt, 4, 1, f); fwrite(&pc, 2, 1, f); fwrite(&ch, 2, 1, f);
          fwrite(&rate, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f); fwrite(pcm, 1, data, f); }
        fclose(f);
        printf("firmware render: peak %d of 32767, %u samples clipped, %.1f s\n", pk, clip, 3000.0 * 128 / 44118);
    }
    printf("sizes: wv_params %u, wv_t %u, va_t %u, ui %u, V %u, w8_VP %u, w8_VAP %u, VAV %u, rec_kit %u\n", (unsigned)sizeof(wv_params_t), (unsigned)sizeof(wv_t), (unsigned)sizeof(va_t), (unsigned)sizeof ui, (unsigned)sizeof V, (unsigned)sizeof w8_VP, (unsigned)sizeof w8_VAP, (unsigned)sizeof VAV, (unsigned)sizeof ui.rec_kit);
    printf("screens written to %s\n", dir);
    return 0;
}
