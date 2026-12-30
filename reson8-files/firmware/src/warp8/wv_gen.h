/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 constrained random sound generation.
 * Each track role has safe parameter ranges and coupling rules (a long kick tail and a big pitch sweep are not
 * allowed together, a hat is always bright, and so on). Every candidate is rendered offline and measured; it is
 * kept only if it is audible, not too hot, and rings and sounds as bright as its role should. Integer only. */
#ifndef WV_GEN_H
#define WV_GEN_H
#include "warp_voice.h"

enum { WVG_KICK, WVG_SNARE, WVG_HAT, WVG_PERC, WVG_BASS, WVG_LEAD, WVG_TEXTURE, WVG_FX, WVG_ROLES };
extern const char *const WVG_ROLE_NAME[WVG_ROLES];

typedef struct { unsigned peak, ring_ms, bright_hz; } wvg_stats_t;   /* bright_hz: zero-crossing rate / 2, a cheap brightness */

/* Render the voice offline (up to 3 s) and measure it. `note` is the pitch it will mostly be played at. */
void wvg_measure(const wv_params_t *p, int note, wvg_stats_t *s);
int wvg_check(unsigned role, const wvg_stats_t *s);                      /* 1 = fits the role */
/* style: 0 BRAINDANCE, 1 IDM, 2 PLAID (same order as the generator). Returns the number of candidates tried; a
 * result of WVG_FALLBACK means none passed and the role's stock sound was used. */
#define WVG_FALLBACK 99u
unsigned wvg_generate(wv_params_t *p, unsigned role, unsigned style, uint32_t seed);
/* re-roll about pct percent of the parameters within the role's ranges; reverts if the result no longer fits the role */
void wvg_mutate(wv_params_t *p, unsigned role, unsigned style, uint32_t seed, unsigned pct);
int wvg_ref_note(unsigned role);
void wvg_stock(wv_params_t *p, unsigned role);                          /* the role's fallback sound (a safe default) */
extern void (*wvg_yield)(void);                                         /* called now and then while measuring: the firmware feeds its watchdog here */

/* ---- virtual analog sounds (engine 1): bass, lead, texture and fx roles; other roles get a lead-like voice */
unsigned wvg_generate_va(wv_params_t *p, unsigned role, unsigned style, uint32_t seed);
void wvg_mutate_va(wv_params_t *p, unsigned role, unsigned style, uint32_t seed, unsigned pct);
void wvg_stock_va(wv_params_t *p, unsigned role);

#endif
