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
#define AX_VERSION "v0.1.0"
#define RING_PUBLISH() ((void)0)
static volatile uint32_t fm1_ms, eng_us_last = 1100;
static volatile uint8_t eng_run = 1;
static void fm1_wdt_feed(void) {}
#include "warp8/ax_tables.h"
#include "warp8/ax_fonts.h"
#include "warp8/ax_dsp.h"
#include "warp8/ax_gfx.c"
#include "warp8/w8_core.c"
#include "warp8/w8_ops.c"
#include "warp8/w8_ui.c"


static int32_t L[128], R[128];
static void blocks(uint32_t n) { while (n--) { ax_render(L, R, 128); fm1_ms += 3; ui_frame_logic(); } }
static double lvl_l, lvl_r;
static void meas(uint32_t n) { uint32_t b, i; lvl_l = lvl_r = 0; for (b = 0; b < n; b++) { ax_render(L, R, 128); fm1_ms += 3; for (i = 0; i < 128; i++) { lvl_l += L[i] < 0 ? -L[i] : L[i]; lvl_r += R[i] < 0 ? -R[i] : R[i]; } } }
int main(void)
{
    uint32_t t, s, k, n;
    fm1_ms = 5000; core_reset(); master_init(); ui_boot(0); ui.batt = 3;
    /* A. pan: the same sound at pan -50, 0, +50 through the whole chain (master level, limiter and EQ off) */
    P.master = 100; P.limit = 0; P.comp = 0; P.rev_ret = 0; P.dly_ret = 0;
    for (k = 0; k < 2; k++) {
        static const int pans[5] = {-50, -25, 0, 25, 50};
        t = k ? 5u : 0u;
        for (n = 0; n < 5; n++) {
            core_reset(); rq.run = 0; P.master = 100; P.limit = 0; P.comp = 0; P.rev_ret = 0; P.dly_ret = 0;
            P.kit[t].pan = (int8_t)pans[n]; P.kit[t].level = 90; P.kit[t].send_a = P.kit[t].send_b = 0;
            w8_voice_hit(t, k ? 48 : 36, 110, 0); meas(60);
            printf("pan %s pan %+3d : L %8.0f  R %8.0f  (L+R power %.0f)\n", k ? "VA   " : "drum ", pans[n], lvl_l, lvl_r, lvl_l * lvl_l + lvl_r * lvl_r);
        }
    }
    /* B. REC: arm, run a kick pattern, turn the knob that is in view on every step, count the locks that end up in the pattern */
    core_reset(); P.master = 85;
    for (s = 0; s < 16; s += 4) { P.pat.t[0].step[s].vel = 100; P.pat.t[0].step[s].note = 36; }
    ui.page = PG_SOUND; ui.sect[PG_SOUND] = 1; ui.trk = 0; ui.ov = OV_NONE;
    rec_toggle(); printf("REC armed: %u\n", ui.rec_arm);
    rq.run = 1; rq.start_req = 1;
    for (n = 0; n < 400; n++) {
        int32_t st[16] = {0};
        if (n % 20 == 0) { st[3] = 1; ui_knobs(st); }
        blocks(1);
    }
    { uint32_t locks = 0; for (s = 0; s < WS_STEPS; s++) { uint8_t li = P.pat.t[0].step[s].lock; if (li) { locks++; printf("  step %u lock slot %u: p %u v %u\n", s, li, P.pat.t[0].lock[li - 1].p[0], P.pat.t[0].lock[li - 1].v[0]); } }
      printf("REC result: %u steps got a lock (ui.rec_id %u)\n", locks, ui.rec_id); }
    /* C. solo on a VA track while the other VA tracks have patterns */
    core_reset(); rq.run = 0;
    for (t = 4; t < 8; t++) for (s = 0; s < 16; s += 2) { P.pat.t[t].step[s].vel = 100; P.pat.t[t].step[s].note = (uint8_t)(48 + t); P.pat.t[t].step[s].gate = 50; }
    P.pat.t[5].solo = 1;
    rq.run = 1; rq.start_req = 1;
    { uint32_t own[8] = {0}; for (n = 0; n < 600; n++) { blocks(1); { uint32_t j; for (j = 0; j < NVA; j++) if (VAV[j].active) own[w8_vaown[j]]++; } }
      printf("solo on track 6: blocks with an active VA voice by owner track:"); for (t = 0; t < 8; t++) printf(" %u", own[t]); printf("\n"); }
    return 0;
}
