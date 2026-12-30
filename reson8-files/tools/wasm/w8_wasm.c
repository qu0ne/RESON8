/* SPDX-License-Identifier: GPL-3.0-only
 * RESON8 in the browser: the firmware's own core, sequencer, voices, effects, pages and store (the same source files,
 * included, as tools/w8_preview.c does), compiled to WebAssembly for docs/play. The page's audio worklet calls
 * w8w_block() every 128 frames (44.1 kHz) and w8w_ui() for the panel; the flash is a 1 MiB array the page keeps in the
 * browser. Built by tools/wasm/build.sh. */
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define AX_HOST 1
#define AX_POOL
#ifndef AX_VERSION
#define AX_VERSION "v1.0"
#endif
#define RING_PUBLISH() ((void)0)
#define W8W_EXPORT(n) __attribute__((export_name(n)))

/* ---- the C library the firmware needs (the empty asm keeps the compiler from turning a loop back into a call to itself) */
#define W8W_KEEP(p) __asm__ volatile("" : "+r"(p) : : "memory")
void *memcpy(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; while (n--) { *a++ = *b++; W8W_KEEP(a); } return d; }
void *memmove(void *d, const void *s, size_t n) { uint8_t *a = d; const uint8_t *b = s; if (a < b) while (n--) { *a++ = *b++; W8W_KEEP(a); } else { a += n; b += n; while (n--) { *--a = *--b; W8W_KEEP(a); } } return d; }
void *memset(void *d, int c, size_t n) { uint8_t *a = d; while (n--) { *a++ = (uint8_t)c; W8W_KEEP(a); } return d; }
int memcmp(const void *x, const void *y, size_t n) { const uint8_t *a = x, *b = y; for (; n; n--, a++, b++) if (*a != *b) return *a - *b; return 0; }
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (uint8_t)*a - (uint8_t)*b; }
int strncmp(const char *a, const char *b, size_t n) { for (; n; n--, a++, b++) { if (*a != *b || !*a) return (uint8_t)*a - (uint8_t)*b; } return 0; }
char *strchr(const char *s, int c) { for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; } }
void *memchr(const void *s, int c, size_t n) { const uint8_t *p = s; for (; n; n--, p++) if (*p == (uint8_t)c) return (void *)p; return 0; }

static volatile uint32_t fm1_ms, eng_us_last = 1100;
static volatile uint8_t eng_run = 0;
static void fm1_wdt_feed(void) {}

/* ---- the flash: 1 MiB, the store's rules kept (erase before programming); the page saves it when it changed */
static int flash_ok = 1;
static uint8_t FLASH[0x100000];
static volatile uint32_t flash_gen;
static int st_read(uint32_t a, void *b, uint32_t n) { if (a + n > sizeof FLASH) return 1; memcpy(b, FLASH + a, n); return 0; }
static int st_erase(uint32_t a) { if (a & 0xFFFu || a < 0x97000u || a >= 0xE0000u) return 1; memset(FLASH + a, 0xFF, 0x1000); flash_gen++; return 0; }
static int st_prog(uint32_t a, const void *b, uint32_t n)
{
    uint32_t i; const uint8_t *p = b;
    if (a < 0x97000u || a + n > 0xE0000u) return 1;
    for (i = 0; i < n; i++) FLASH[a + i] &= p[i];
    flash_gen++;
    return 0;
}
#define FELUCCA_OTA 1
static uint8_t w8w_sx[2048]; static uint32_t w8w_sxn;                    /* the companion link's answers, for the page */
static uint32_t ota_pack7(const uint8_t *in, uint32_t n, uint8_t *out)
{
    uint32_t acc = 0, nb = 0, o = 0;
    while (n--) { acc |= (uint32_t)*in++ << nb; nb += 8u; while (nb >= 7u) { out[o++] = (uint8_t)(acc & 0x7Fu); acc >>= 7; nb -= 7u; } }
    if (nb) out[o++] = (uint8_t)(acc & 0x7Fu);
    return o;
}
static uint32_t ota_unpack7(const uint8_t *in, uint32_t n, uint8_t *out, uint32_t max)
{
    uint32_t acc = 0, nb = 0, o = 0;
    while (n--) { acc |= (uint32_t)(*in++ & 0x7Fu) << nb; nb += 7u; if (nb >= 8u) { if (o < max) out[o] = (uint8_t)acc; o++; acc >>= 8; nb -= 8u; } }
    return o;
}
static int ota_wire_send(const uint8_t *p, uint32_t n) { if (n > sizeof w8w_sx) n = sizeof w8w_sx; memcpy(w8w_sx, p, n); w8w_sxn = n; return 0; }
#include "warp8/ax_tables.h"
#include "warp8/ax_fonts.h"
#include "warp8/ax_dsp.h"
#include "warp8/ax_gfx.c"
#include "warp8/w8_core.c"
#include "warp8/w8_ops.c"
#include "warp8/w8_ui.c"

/* ---- the page's side */
static int32_t L[128], R[128];
static uint32_t master_q12 = 3200;              /* the MASTER pot (Q12, square law on the unit); the page's slider */
static float OUT[256];                           /* 128 frames, left then right */
static uint32_t ms_frac, held_btn, held_keys, last_draw, booted;
static uint32_t ev_press, ev_rel;
static int32_t ev_enc[7];
static uint32_t led_lo, led_hi, dim_lo, dim_hi;
static uint8_t key_q[64]; static uint32_t key_w, key_r;

W8W_EXPORT("w8w_flash") uint8_t *w8w_flash(void) { return FLASH; }
W8W_EXPORT("w8w_flash_gen") uint32_t w8w_flash_gen(void) { return flash_gen; }
W8W_EXPORT("w8w_fb") uint16_t *w8w_fb(void) { return gfb; }
W8W_EXPORT("w8w_out") float *w8w_out(void) { return OUT; }
W8W_EXPORT("w8w_leds") uint32_t w8w_leds(uint32_t i) { return i == 0 ? led_lo : i == 1 ? led_hi : i == 2 ? dim_lo : dim_hi; }
W8W_EXPORT("w8w_version") const char *w8w_version(void) { return AX_VERSION; }

W8W_EXPORT("w8w_boot") void w8w_boot(uint32_t blank)   /* blank: the flash the page gave is empty (a new FM-1) */
{
    if (blank) memset(FLASH, 0xFF, sizeof FLASH);
    flash_ok = 1;
    set_load();
    S.boots++;
    set_touch();
    proj_default();
    theme_apply();
    master_init();
    ax_splash();
    ui_boot(0);
    ui.batt = 3;                                 /* the battery reads full: the browser runs on mains */
    core_reset();
    changed();
    eng_run = 1;
    rq.run = 0;
    booted = 1;
}
W8W_EXPORT("w8w_button") void w8w_button(uint32_t b, uint32_t down)
{
    if (b >= 14u) return;
    if (down) { ev_press |= 1u << b; held_btn |= 1u << b; } else { ev_rel |= 1u << b; held_btn &= ~(1u << b); }
}
W8W_EXPORT("w8w_enc") void w8w_enc(uint32_t k, int32_t d) { if (k < 7u) ev_enc[k] += d; }   /* 0 SELECT, 1 ALGO, 2..5 K1..K4, 6 PRESET */
W8W_EXPORT("w8w_key") void w8w_key(uint32_t k, uint32_t down)                               /* 0..26: F3 to G5 */
{
    if (k >= 27u || (uint32_t)(key_w - key_r) >= sizeof key_q) return;
    key_q[key_w++ % sizeof key_q] = (uint8_t)(k | (down ? 0x80u : 0u));
    if (down) held_keys |= 1u << k; else held_keys &= ~(1u << k);
}
W8W_EXPORT("w8w_master") void w8w_master(uint32_t q12) { master_q12 = q12 > 4088u ? 4088u : q12; }
W8W_EXPORT("w8w_midi") void w8w_midi(uint32_t st, uint32_t d1, uint32_t d2)                  /* a MIDI message from the page */
{
    if (!booted) return;
    mi_at = fm1_ms;
    midi_take((st & 0xFFu) << 8 | (d1 & 0x7Fu) << 16 | (d2 & 0x7Fu) << 24);
}
W8W_EXPORT("w8w_sysex") uint32_t w8w_sysex(uint8_t *f, uint32_t n)                          /* the companion link: F0 7D ... F7 in, its answer's length out */
{
    w8w_sxn = 0;
    if (booted && n >= 6u && f[0] == 0xF0u && f[1] == 0x7Du) lk_frame(f + 1, n - 2u);
    return w8w_sxn;
}
W8W_EXPORT("w8w_sysex_buf") uint8_t *w8w_sysex_buf(void) { static uint8_t b[1100]; return b; }
W8W_EXPORT("w8w_sysex_out") uint8_t *w8w_sysex_out(void) { return w8w_sx; }

W8W_EXPORT("w8w_block") void w8w_block(void)     /* 128 frames of sound: the keys first, as the audio interrupt takes them */
{
    uint32_t i;
    if (!booted) { memset(OUT, 0, sizeof OUT); return; }
    while (key_r != key_w) { uint8_t e = key_q[key_r++ % sizeof key_q]; live_key(e & 0x7Fu, (e & 0x80u) != 0); }
    ax_render(L, R, 128);
    for (i = 0; i < 128u; i++) {
        float m = (float)master_q12 / 4096.0f;
        OUT[i] = (float)L[i] * m * (1.0f / 65536.0f);
        OUT[128 + i] = (float)R[i] * m * (1.0f / 65536.0f);
    }
    ms_frac += 128u * 1000u;                     /* the clock: 128 frames at 44.1 kHz */
    while (ms_frac >= 44100u) { ms_frac -= 44100u; fm1_ms++; }
    lk_poll();
}
W8W_EXPORT("w8w_ui") uint32_t w8w_ui(void)       /* the panel, as the main loop's ui_poll: 1 when the screen was drawn again */
{
    static const uint8_t WK[NT] = {0, 2, 4, 6, 7, 9, 11, 12}, BK[NT] = {1, 3, 5, 8, 10, 13, 15, 17};
    static const uint8_t W16[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
    uint64_t want, dim = 0;
    uint32_t k;
    int32_t st[7];
    if (!booted) return 0;
    if (fm1_ms < 3000u) { ev_press = ev_rel = 0; memset(ev_enc, 0, sizeof ev_enc); return 0; }   /* the splash stays 3 s */
    for (k = 0; k < 7u; k++) { st[k] = ev_enc[k]; ev_enc[k] = 0; }
    keys_take();
    ui_buttons(ev_press, ev_rel); ev_press = ev_rel = 0;
    ui_knobs(st);
    ui_frame_logic();
    live_table();
    want = (uint64_t)held_btn | ((uint64_t)held_keys << 14);
    if (!S.btn_off) want |= 0x3FFFull;
    if (!S.btn_off && ui.rec_arm && !(fm1_ms & 256u)) want &= ~(1ull << BTN_REC);
    if (rq.run) {
        uint32_t now = SEQ.now % BAR_TICKS;
        if (now < WS_PPQN || now % WS_PPQN < WS_PPQN / 5u) want |= 1ull << BTN_PLAY; else { want &= ~(1ull << BTN_PLAY); if (!S.btn_off) dim |= 1ull << BTN_PLAY; }
    }
    if (S.btn_off) want &= ~0x3FFFull;
    if (ui.page == PG_SEQ) {
        const ws_track_t *tk = &PAT.t[ui.trk];
        for (k = 0; k < 16u; k++) {
            uint32_t s = ui.spage * 16u + k;
            if (s < tk->len && (tk->step[s].vel || (rq.run && s == step_now(ui.trk)))) want |= 1ull << (14u + W16[k]);
            else if (s < tk->len && k % 4u == 0u) dim |= 1ull << (14u + W16[k]);
        }
    }
    if (ui.page == PG_ARP && ui.sect[PG_ARP] != AP_ARP)
        for (k = 0; k < 16u; k++) {
            if (k == P.cur_pat || (k == pat_req && (fm1_ms & 256u))) want |= 1ull << (14u + W16[k]);
            else if (pat_used(&BANK[k])) dim |= 1ull << (14u + W16[k]);
        }
    if (ui.page != PG_HOME && ui.page != PG_SEQ) {
        uint32_t v[4], n = 0, q, t = ui.trk;
        if (fm1_ms - fire_ms[t] < 100u) v[n++] = fire_note[t];
        if (P.kit[t].eng) for (q = va_first(t); q < va_end(t) && n < 4u; q++) if (VAV[q].active && VAV[q].gate_on) v[n++] = VAV[q].note;
        for (q = 0; q < n; q++) {
            int32_t x = (int32_t)v[q] - 53 - ui.oct * 12;
            if (x >= 0 && x < 27) { want |= 1ull << (14 + x); continue; }
            while (x < 0) x += 12;
            while (x >= 27) x -= 12;
            dim |= 1ull << (14 + x);
        }
    }
    for (k = 0; k < NT; k++) {
        if (ui.page == PG_HOME && (fm1_ms - fire_ms[k] < 80u || (k == ui.trk && (fm1_ms & 512u)))) want |= 1ull << (14u + WK[k]);
        if (ui.page == PG_HOME && ((mute_tg | solo_tg) >> k & 1u ? (fm1_ms & 128u) : (PAT.t[k].mute || (PAT.t[k].solo && (fm1_ms & 256u))))) want |= 1ull << (14u + BK[k]);
    }
    led_lo = (uint32_t)want; led_hi = (uint32_t)(want >> 32); dim_lo = (uint32_t)dim; dim_hi = (uint32_t)(dim >> 32);
    if (fm1_ms - last_draw < 40u) return 0;
    last_draw = fm1_ms;
    fx_update();
    g_begin();
    ui_draw();
    return 1;
}
