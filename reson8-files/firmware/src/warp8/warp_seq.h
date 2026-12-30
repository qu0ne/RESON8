/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 step sequencer core. Pure integer (the FM-1 core has no FPU), no allocation, no I/O,
 * so it builds on a PC for testing and drops into the firmware's audio ISR unchanged.
 *
 * Time is counted in ticks at WS_PPQN per quarter note. 960 divides by 3 and 5 as well as 2, so
 * triplets, quintuplets, ratchets and microtiming all land on whole ticks.
 * The driver calls ws_tick() once per tick; events come out through the callback. */
#ifndef WARP_SEQ_H
#define WARP_SEQ_H
#include <stdint.h>

#define WS_TRACKS 8
#define WS_STEPS 64
#define WS_LOCKS 32                 /* lock slots per track; slot 0 = none */
#define WS_PPQN 960u
#define WS_QCAP 24                  /* pending hits per track (a step's ratchets + the next step) */
#define WS_SWING_MAX 25             /* points above 50 %: 25 = 75 % */

/* time divisions: ticks per step, ascending. Names are fractions of a whole note. */
#define WS_DIVS 14
extern const uint16_t WS_DIV_TICKS[WS_DIVS];
extern const char *const WS_DIV_NAME[WS_DIVS];
enum { WS_DIV_1_16 = 6 };

enum {                              /* conditional triggers */
    WS_C_ALWAYS,
    WS_C_1_2, WS_C_2_2,
    WS_C_1_3, WS_C_2_3, WS_C_3_3,
    WS_C_1_4, WS_C_2_4, WS_C_3_4, WS_C_4_4,
    WS_C_FILL, WS_C_NOTFILL,        /* the global FILL flag */
    WS_C_FIRST, WS_C_NOTFIRST,      /* first pass of the track's loop */
    WS_C_PRE, WS_C_NOTPRE,          /* the track's previous conditional step passed / failed */
    WS_C_N4_4,                      /* every loop except each 4th: pairs with 4:4 for a fill that replaces a hit */
    WS_C_8_8, WS_C_N8_8,            /* only on each 8th loop / on every other loop */
    WS_C_N
};
extern const char *const WS_COND_NAME[WS_C_N];

enum { WS_RATCH_FLAT, WS_RATCH_DECAY, WS_RATCH_RISE };
enum { WS_F_FREEZE = 1, WS_F_CHORD_SHIFT = 4 };   /* flag bits 4..7: the step's chord type */           /* step flag: the generator and MUTATE leave this step alone */
enum { WS_TF_FREEZE = 1 };          /* track flag: ... and this whole track */
enum { WS_PERS_RHYTHMIC, WS_PERS_MELODIC, WS_PERS_HARMONIC, WS_PERS_TEXTURAL, WS_PERS_GENPERC,
       WS_PERS_EXPERIMENTAL, WS_PERS_N };

typedef struct {
    uint8_t note;                   /* MIDI note */
    uint8_t vel;                    /* 0 = empty step */
    uint8_t prob;                   /* 0..100 percent; 100 = always */
    uint8_t cond;                   /* WS_C_* */
    uint8_t ratchet;                /* bits 0-3: hits 1..8 (0 = 1); bits 4-5: WS_RATCH_* shape */
    int8_t micro;                   /* -50..+50 percent of the step, early / late */
    uint8_t lock;                   /* 0 = none, else index into the track's lock table */
    uint8_t gate;                   /* percent of the step (or of a ratchet hit); 0 = 50 */
    uint8_t flags;                  /* WS_F_* */
} ws_step_t;

#define WS_NLOCK 4                  /* parameter locks per step */
typedef struct { uint8_t p[WS_NLOCK], v[WS_NLOCK]; } ws_lock_t;   /* parameter locks; p = 0 means unused */

typedef struct {
    uint8_t len;                    /* 1..64 */
    uint8_t div;                    /* index into WS_DIV_TICKS */
    uint8_t swing;                  /* 0..WS_SWING_MAX, added to the global swing */
    uint8_t mute, solo, enabled;
    uint8_t personality;            /* WS_PERS_* (read by the generator) */
    uint8_t tflags;                 /* WS_TF_* */
    uint32_t seed;                  /* this track's random stream: mixed with the pattern seed */
    ws_step_t step[WS_STEPS];
    ws_lock_t lock[WS_LOCKS];
} ws_track_t;

typedef struct {
    ws_track_t t[WS_TRACKS];
    uint8_t gswing;                 /* global swing, 0..WS_SWING_MAX (shown as 50..75 %) */
    uint8_t fill;                   /* the FILL flag */
    uint32_t seed;                  /* the pattern's seed: the same seed replays the same chances */
} ws_pattern_t;

typedef struct {
    uint32_t tick;                  /* when to sound it */
    uint32_t gate_ticks;            /* how long to hold it */
    uint8_t track, note, vel;
    uint8_t hit, hits;              /* ratchet position: hit 0 of hits */
    uint8_t chord;                  /* chord type of the step (VA tracks), from the step's flag bits 4..7 */
    uint8_t step;                   /* step index in the track */
    uint8_t lp[WS_NLOCK], lv[WS_NLOCK];   /* parameter locks of the step (p = 0: none) */
} ws_event_t;

typedef void (*ws_cb)(void *ctx, const ws_event_t *e);
typedef struct { int32_t hits, prob, vel, gate; } ws_smod_t;        /* what a step is about to do: a modulator may change it before it is decided */
typedef void (*ws_mod_cb)(void *ctx, unsigned track, ws_smod_t *m);

typedef struct {
    uint8_t idx, pre, qn;
    uint32_t abs_step, cycle, prep_grid, rng;
    ws_event_t q[WS_QCAP];
    uint8_t used[WS_QCAP];
    uint8_t nq;                                     /* how many are used (nothing waiting: nothing to look through) */
} ws_trk_run_t;

typedef struct {
    const ws_pattern_t *p;
    uint32_t now;
    ws_trk_run_t r[WS_TRACKS];
    ws_cb cb;
    void *ctx;
    ws_mod_cb mod;                  /* 0 = none. ws_start clears it: set it afterwards */
} ws_t;

void ws_pattern_init(ws_pattern_t *p);                 /* 16 steps of 1/16, all empty, 4 tracks on */
void ws_start(ws_t *w, const ws_pattern_t *p, ws_cb cb, void *ctx);
void ws_tick(ws_t *w);                                 /* advance one tick, emit what is due */
uint32_t ws_rand(uint32_t *state);                     /* the sequencer's random stream (xorshift32) */
uint32_t ws_mix(uint32_t x);                           /* integer hash, never 0 */
unsigned ws_swing_total(const ws_pattern_t *p, unsigned track);
unsigned ws_pattern_used_steps(const ws_pattern_t *p); /* steps with a note: sizes a sparse save */

#endif
