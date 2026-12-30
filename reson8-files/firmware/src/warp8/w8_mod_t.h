/* SPDX-License-Identifier: GPL-3.0-only
 * RESON8 modulation: the types and names (the engine is in w8_mod.c). Included before the project struct. */
#define NLFO 4
#define NGENV 2
#define MOD_SLOTS 16
enum { MS_NONE, MS_LFO1, MS_LFO2, MS_LFO3, MS_LFO4, MS_ENV1, MS_ENV2, MS_VEL, MS_RND, MS_N };
enum { MD_LEVEL, MD_PAN, MD_DRIVE, MD_FOLD, MD_BLEVEL, MD_ELEVEL, MD_ECOLOR, MD_CUT, MD_RES, MD_FENV, MD_FM, MD_PITCH, MD_SENDA, MD_SENDB, MD_WAVE, MD_PW, MD_O2PITCH, MD_BAL, MD_DTIME, MD_DFB, MD_DTONE, MD_DRET, MD_RSIZE, MD_RDAMP, MD_RWID, MD_RRET, MD_RATCH, MD_CHANCE, MD_SVEL, MD_GATE,
       /* since 0.8.2 (the numbers above are in saved projects, so new ones only go on the end) */
       MD_BDEC, MD_EDEC, MD_AATT, MD_ADEC, MD_FDEC, MD_VATT, MD_VDEC, MD_VSUS, MD_VREL,
       MD_E1ATT, MD_E1HOLD, MD_E1DEC, MD_E2ATT, MD_E2HOLD, MD_E2DEC, MD_ARPT, MD_ARPR, MD_ARPG, MD_N };
enum { LS_SINE, LS_TRI, LS_SAW, LS_SAWD, LS_SQR, LS_SH, LS_RND, LS_N };
static const char *const MS_NAME[MS_N] = {"NONE", "LFO 1", "LFO 2", "LFO 3", "LFO 4", "ENV 1", "ENV 2", "VELOCITY", "RANDOM"};
static const char *const MD_NAME[MD_N] = {"LEVEL", "PAN", "DRIVE", "FOLD", "BODY LVL", "EXC LVL", "EXC COL", "CUTOFF", "RESO",
                                           "FLT ENV", "FM INDEX", "PITCH", "SEND A", "SEND B", "WAVE", "PW", "OSC2 PIT", "OSC BAL",
                                           "DLY TIME", "DLY FB", "DLY TONE", "DLY RET", "REV SIZE", "REV DAMP", "REV WID", "REV RET",
                                           "RATCHET", "CHANCE", "STEP VEL", "NOTE LEN",
                                           "BODY DEC", "EXC DEC", "AMP ATT", "AMP DEC", "FLT DEC", "VA ATT", "VA DEC", "VA SUS", "VA REL",
                                           "EG1 ATT", "EG1 HOLD", "EG1 DEC", "EG2 ATT", "EG2 HOLD", "EG2 DEC", "ARP TIME", "ARP RNG", "ARP LEN"};
#define MD_FX MD_DTIME                                                                  /* the shared effects, in FX_ order */
#define MD_SHARED(d) ((d) >= MD_FX && (d) <= MD_RRET)
#define MD_ISSEQ(d) ((d) >= MD_RATCH && (d) <= MD_GATE)                                   /* what a track's steps do, as the playhead reaches them */
#define MD_ISENV(d) ((d) >= MD_BDEC && (d) <= MD_VREL)                                    /* a voice's envelopes: taken as the note starts */
#define MD_GLOB(d) (MD_SHARED(d) || (d) >= MD_E1ATT)                                      /* the GLOBAL matrix: the shared effects, the two EGs, the arpeggiator */
/* which destinations each engine has: the matrix offers only those. 1 = the drum engine, 2 = the virtual analog */
static const uint8_t MD_ENG[MD_N] = {3, 3, 3, 3, 1, 1, 1, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2,
                                     1, 1, 1, 1, 3, 2, 2, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3, 3};
/* the order each matrix shows them in */
static const uint8_t MD_TORD[] = {MD_LEVEL, MD_PAN, MD_DRIVE, MD_FOLD, MD_BLEVEL, MD_ELEVEL, MD_ECOLOR, MD_FM, MD_WAVE, MD_PW, MD_O2PITCH, MD_BAL, MD_PITCH,
                                  MD_CUT, MD_RES, MD_FENV, MD_SENDA, MD_SENDB, MD_BDEC, MD_EDEC, MD_AATT, MD_ADEC, MD_VATT, MD_VDEC, MD_VSUS, MD_VREL, MD_FDEC,
                                  MD_RATCH, MD_CHANCE, MD_SVEL, MD_GATE};
static const uint8_t MD_GORD[] = {MD_DTIME, MD_DFB, MD_DTONE, MD_DRET, MD_RSIZE, MD_RDAMP, MD_RWID, MD_RRET,
                                  MD_E1ATT, MD_E1HOLD, MD_E1DEC, MD_E2ATT, MD_E2HOLD, MD_E2DEC, MD_ARPT, MD_ARPR, MD_ARPG};
_Static_assert(sizeof MD_TORD + sizeof MD_GORD == MD_N, "every destination is on one of the two pages");
static const char *const LS_NAME[LS_N] = {"SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE", "S&H", "SMOOTH"};
#define LSYNCS 14
static const char *const LSYNC_NAME[LSYNCS] = {"4 BAR", "2 BAR", "1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32", "1/4 T", "1/8 T", "1/16 T", "1/4 DOT", "1/8 DOT", "1/16 DOT"};
static const uint16_t LSYNC_LEN[LSYNCS] = {1536, 768, 384, 192, 96, 48, 24, 12, 64, 32, 16, 144, 72, 36};      /* cycle length in 1/96 of a whole note */
typedef struct { uint8_t shape, rate, sync, depth, restart, clk; } lfo_t;            /* rate 0..100 = free (Hz); clk = 1: follow the tempo, sync = the note length (LSYNC_NAME) */
typedef struct { uint8_t on, att, hold, dec, mask, amp, spare[2]; } genv_t;          /* mask: tracks it follows; amp: it also gates their level */
typedef struct { uint8_t src, dst, trk; int8_t amt; } mslot_t;                       /* trk 0..7, 8 = all tracks */

