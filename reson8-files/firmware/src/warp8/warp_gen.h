/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 generator: one framework, many composition styles.
 *
 * A style is a table of weights and rules; the eight controls below steer every style. All randomness comes
 * from a seed, so the same seed, style and controls always produce the same pattern.
 *   GENERATE  makes a new pattern.        EVOLVE  drifts one slowly, keeping its identity.
 *   MUTATE    changes a share of it while protecting frozen steps and tracks.
 * Integer only; no allocation. */
#ifndef WARP_GEN_H
#define WARP_GEN_H
#include "warp_seq.h"

/* Composition profiles, inspired by the structural habits of the artists named, not copies of any music:
 *   BRAINDANCE  chopped-break skeletons with pull-and-push timing, rolls and fills, a restless melody (Aphex Twin-inspired)
 *   IDM         a simple core rhythm bent by displacement, dropouts and shape-keeping odd-length loops (Autechre-inspired)
 *   PLAID       swung syncopated drums under a bright, interlocking, arpeggiated melody (Plaid-inspired)  */
/* more styles (RESON8-SEQ): each is a table row of tempo, controls, drum cores, hats and pitch pools, not a copy of any music:
 *   GLITCH      sparse clicks and cuts, high chaos, odd gaps            BREAKCORE  fast chopped breaks, constant rolls and displacements
 *   2-STEP      swung two-step kick pattern, skipping snares            ACID       straight kick, a bass line that leaps octaves
 *   ELECTRO     machine-funk kick figures and clipped snares           DUB TECHNO four on the floor, offbeat hats, long chord washes
 *   AMBIENT     very sparse: single hits, slow evolving notes  */
enum { WG_BRAINDANCE, WG_IDM, WG_PLAID, WG_GLITCH, WG_BREAKCORE, WG_2STEP, WG_ACID, WG_ELECTRO, WG_DUBTECHNO, WG_AMBIENT, WG_STYLES };
extern const char *const WG_STYLE_NAME[WG_STYLES];

typedef struct {                    /* each 0..100 */
    uint8_t complexity;             /* rhythmic and melodic intricacy: odd lengths, divisions, ratchets, conditions */
    uint8_t density;                /* how many events */
    uint8_t variation;              /* how far notes and accents move */
    uint8_t syncopation;            /* off-beat activity */
    uint8_t chaos;                  /* unpredictability: probabilities, odd placements */
    uint8_t groove;                 /* swing and microtiming */
    uint8_t evolution;              /* how fast EVOLVE drifts */
    uint8_t tonality;               /* how strongly notes follow the scale */
} wg_ctrl_t;

enum { WG_SC_MINOR, WG_SC_DORIAN, WG_SC_PHRYGIAN, WG_SC_WHOLE, WG_SC_CHROMATIC, WG_SCALES };
extern const char *const WG_SCALE_NAME[WG_SCALES];
int wg_scale_step(int root, int scale, int note, int deg);   /* the note deg scale degrees away, in the key */
typedef struct { uint8_t root, scale; } wg_key_t;           /* root: 0..11 (0 = C) */

/* track roles follow the track index: 0 kick, 1 snare, 2 hat, 3 perc, 4 bass, 5 lead, 6 texture, 7 fx */
#define WG_DRUMS 0x0Fu
#define WG_MELODY 0x30u
#define WG_ALL 0xFFu

void wg_style_defaults(unsigned style, wg_ctrl_t *c);
unsigned wg_style_tempo(unsigned style, uint32_t seed);      /* a suggested BPM for the style; the seed picks within its range */
void wg_setup_tracks(ws_pattern_t *p);                       /* personality and enable per track role */
void wg_generate(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t seed, unsigned mask);
/* change about `pct` percent of the steps of the tracks in `mask`; 100 = regenerate them. Frozen steps stay. */
void wg_mutate(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t seed, unsigned mask,
               unsigned pct);
/* one gentle drift step; call once per loop. *state counts the calls (and seeds them). */
void wg_evolve(ws_pattern_t *p, unsigned style, const wg_ctrl_t *c, wg_key_t key, uint32_t *state);
int wg_in_scale(int note, wg_key_t key);

#endif
