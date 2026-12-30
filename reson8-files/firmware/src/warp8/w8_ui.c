/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8 for the M-VAVE FM-1. Built on AXIOM's drivers and graphics (Stephen, GPL-3.0).
 * w8_ui.c: the look, the pages (HOME, SOUND, SEQ, GEN, FX, GLO), the overlays (SAVE, the SEL list), the controls
 * and the keys, the slots in the flash, the settings record, MIDI in.
 * The look: charcoal and warm grey, acid yellow, muted orange, electric blue and a little red; condensed technical
 * lettering with a mono readout; the signal path drawn as it is built (exciter, body, character, output).
 * Every page is split into sections: SELECT moves between them (the dots at the bottom right count them), ALGO picks
 * the track, K1..K4 do what the cells above them name, PRESET browses. Integer maths throughout. */
#include "w8_fonts.h"
#include "w8_fonts_ui.h"

/* the buttons, as the drivers number them (bit n of the pressed / released words) */
#define BTN_OCTM 0u
#define BTN_OCTP 1u
#define BTN_FX 2u
#define BTN_SEL 3u
#define BTN_ENV 4u
#define BTN_LFO 5u
#define BTN_EDIT 6u
#define BTN_GLO 7u
#define BTN_HOME 8u
#define BTN_SAVE 9u
#define BTN_ARP 10u
#define BTN_SEQ 11u
#define BTN_PLAY 12u
#define BTN_REC 13u

/* ================================================================== settings: kept apart from the projects */
typedef struct {
    uint32_t magic;
    uint8_t slot, theme, accent, grain;        /* grain: not used since 0.8 */
    uint8_t usb, midi, font;                   /* font: 0 Agdasima, 1 Nova Square */
    uint8_t boots;                             /* counts power-ons (wraps): picks the splash */
    uint8_t light, btn_off;                    /* dark on light; the button lights off (for a dark room) */
    uint8_t usb8;                              /* USB OUT: 0 the stereo mix, 1 tracks 1-8 dry */
    uint8_t msync_off;                         /* MIDI SYNC off: clock, start and stop from outside are not followed (a sound module) */
    uint8_t preview;                           /* PREVIEW on: stopped, a sound you turn plays when the knob rests, at the last note played on its track */
    uint8_t spare[11];
    uint32_t crc;
} set_t;
#define SET_MAGIC 0x31385357u                    /* "WS81" */
static set_t S;
static uint8_t set_dirty;
static uint32_t set_dirty_ms;

/* ================================================================== themes */
typedef struct { const char *name; uint32_t bg, panel, line, dim, text, acc, acc2, acc3, red; } theme_def_t;
#define NTHEME 5u                                  /* four fixed themes, then RANDOM: new colours each time it is chosen or the unit starts */
static const theme_def_t THEMES[NTHEME] = {
    {"WARP", 0x050504, 0x14140F, 0x3A3930, 0xA6A390, 0xF6F2E0, 0xE6F02A, 0xFF7A1A, 0x2F7BFF, 0xFF3B2B},
    {"SLATE", 0x03050A, 0x0F141C, 0x2B3644, 0x8E9BAA, 0xE8EEF4, 0x3D80FF, 0xFF7A1A, 0xE6F02A, 0xFF3B2B},
    {"VOID", 0x000000, 0x0C0C0C, 0x333333, 0xA0A0A0, 0xFFFFFF, 0xFF5A00, 0x00D2FF, 0xE6F02A, 0xFF2A2A},
    {"ACID", 0x020402, 0x0D140B, 0x2E4527, 0x8FB083, 0xEFFFE4, 0x9CFF1E, 0xFF2D95, 0x1ED2FF, 0xFF3B2B},
    {"RANDOM", 0x000000, 0x0C0C0C, 0x333333, 0xA0A0A0, 0xFFFFFF, 0xFF5A00, 0x00D2FF, 0xE6F02A, 0xFF2A2A},
};
static const theme_def_t THEMES_L[NTHEME] = {       /* the same five, dark on light (DESIGN > SHADE) */
    {"WARP", 0xF1EEE2, 0xE2DECE, 0xBDB8A2, 0x6A6654, 0x14130E, 0xD43D00, 0x1F5BD8, 0x867200, 0xC8102E},
    {"SLATE", 0xE8EDF2, 0xD8E0E8, 0xAEBBC8, 0x586572, 0x0E1620, 0x1650E0, 0xC84E00, 0x00785A, 0xC8102E},
    {"VOID", 0xFFFFFF, 0xECECEC, 0xBEBEBE, 0x626262, 0x000000, 0xE04400, 0x0077AA, 0x7A6A00, 0xD00000},
    {"ACID", 0xEDF5E4, 0xDDE8D4, 0xB2C4A4, 0x566A4A, 0x0C1608, 0x2A8200, 0xC4107A, 0x0070A8, 0xC8102E},
    {"RANDOM", 0xF4F4F0, 0xE4E4DE, 0xBABAB2, 0x62625A, 0x0A0A08, 0xE04400, 0x0077AA, 0x7A6A00, 0xD00000},
};
static struct { const char *name; uint16_t bg, panel, line, dim, text, acc, acc2, acc3, red, ink; } T;
#define HX(x) RGB(((x) >> 16) & 255u, ((x) >> 8) & 255u, (x) & 255u)
static const ax_font_t *g_ms, *g_mm;             /* the mono readout fonts */
static uint16_t w8_mix8(uint16_t a, uint16_t b, uint32_t t)          /* RGB565 blend, t 0..255 toward b */
{
    uint32_t ar = a >> 11, ag = (a >> 5) & 63u, ab = a & 31u, br = b >> 11, bg = (b >> 5) & 63u, bb = b & 31u;
    uint32_t r = (ar * (255u - t) + br * t) / 255u, g = (ag * (255u - t) + bg * t) / 255u, bl = (ab * (255u - t) + bb * t) / 255u;
    return (uint16_t)(r << 11 | g << 5 | bl);
}
static uint16_t hsv(int32_t h, int32_t s, int32_t v)          /* h 0..359, s and v 0..100 */
{
    int32_t c = v * s * 255 / 10000, hm = h % 120 - 60, x, m = v * 255 / 100 - c, r, g, b;
    x = c * (60 - (hm < 0 ? -hm : hm)) / 60;
    if (h < 60) { r = c; g = x; b = 0; }
    else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; }
    else { r = c; g = 0; b = x; }
    return RGB(r + m, g + m, b + m);
}
static uint32_t w8_theme_rnd = 0x9E3779B9u;           /* reseeded when RANDOM is chosen and at start */
static int32_t w8_lum(uint16_t c) { return (int32_t)((c >> 11) * 8u * 77u + ((c >> 5) & 63u) * 4u * 150u + (c & 31u) * 8u * 29u) >> 8; }       /* 0..255 */
static uint16_t hue(uint32_t h)                          /* a strong colour of that hue, that reads on the background in use */
{
    int32_t v = 100;
    uint16_t c = hsv((int32_t)(h % 360u), 90, v);
    while (S.light && w8_lum(c) > 96 && v > 30) { v -= 4; c = hsv((int32_t)(h % 360u), 100, v); }
    return c;
}
static void theme_apply(void)
{
    const theme_def_t *d = S.light ? &THEMES_L[S.theme % NTHEME] : &THEMES[S.theme % NTHEME];
    T.name = d->name;
    T.bg = HX(d->bg); T.panel = HX(d->panel); T.line = HX(d->line); T.dim = HX(d->dim); T.text = HX(d->text);
    T.acc = HX(d->acc); T.acc2 = HX(d->acc2); T.acc3 = HX(d->acc3); T.red = HX(d->red);
    if (S.theme % NTHEME == NTHEME - 1u) {                       /* RANDOM: three bright, saturated hues on black, never dull */
        uint32_t h = w8_theme_rnd % 360u;
        T.acc = hue(h);
        T.acc2 = hue(h + 150u + (w8_theme_rnd >> 9) % 60u);
        T.acc3 = hue(h + 215u + (w8_theme_rnd >> 15) % 60u);
        if (S.light) { T.bg = hsv((int32_t)((h + 40u) % 360u), 6, 96); T.panel = hsv((int32_t)((h + 40u) % 360u), 8, 90); T.line = hsv((int32_t)((h + 40u) % 360u), 14, 74); }      /* paper with a breath of colour */
    }
    if (S.accent)
        T.acc = hue(((uint32_t)S.accent - 1u) * 15u);
    T.ink = w8_lum(T.acc) > 110 ? RGB(6, 6, 5) : RGB(255, 255, 255);          /* lettering on the accent colour */
    if (S.font == 1u) { g_fs = &NV_S; g_fm = &NV_M; g_fl = &NV_L; g_fx = &NV_X; }
    else { g_fs = &AG_S; g_fm = &AG_M; g_fl = &AG_L; g_fx = &AG_X; }
    g_ms = &MN_S; g_mm = &MN_M;
}

/* ================================================================== UI state */
enum { PG_HOME, PG_SOUND, PG_SEQ, PG_ARP, PG_FX, PG_GLO, PG_MOD, PG_ENV, PG_N };
static const uint8_t PG_SECTS[PG_N] = {3, 7, 4, 3, 6, 5, 6, 4};
enum { HM_MIX, HM_MASTER, HM_MUT };                             /* HOME's sections */
enum { AP_PAT, AP_SONG, AP_ARP };
/* mastering presets for the bus (FX > OUTPUT, K4): EQ, compressor, tube, parallel mix and limiter together. Starting points, from the usual moves on electronic music */
typedef struct { const char *name; uint8_t f[4]; int8_t g[4]; uint8_t comp, att, rel, col, mix, lim; } mpre_t;
static const mpre_t MPRE[] = {
    {"RESET",  {35, 40, 50, 60}, {0, 0, 0, 0},   35, 2, 2, 25, 100, 1},     /* as a new project has it */
    {"GLUE",   {35, 40, 50, 60}, {0, 0, 0, 1},   30, 4, 3, 15, 100, 1},     /* slow attack, medium release: holds the mix together, lets the hits through */
    {"PUNCH",  {30, 45, 55, 65}, {2, -1, 0, 1},  45, 5, 1, 20,  70, 1},     /* the slowest attack and a fast release, part parallel: the transients jump */
    {"CLUB",   {25, 40, 55, 70}, {3, -1, 1, 2},  60, 2, 2, 30, 100, 1},     /* low end up, a smile, harder into the limiter: loud */
    {"WARM",   {35, 35, 50, 60}, {1, 1, 0, -2},  35, 3, 3, 60, 100, 1},     /* more tube, the top rolled off */
    {"AIR",    {35, 35, 60, 75}, {0, -2, 1, 4},  25, 3, 2, 10, 100, 1},     /* mud out, the top lifted */
    {"NY PARA",{30, 40, 50, 60}, {1, 0, 0, 1},   85, 0, 1, 20,  45, 1},     /* squashed hard, blended in under the dry mix */
    {"GENTLE", {35, 40, 50, 60}, {0, 0, 0, 0},   15, 3, 4, 10, 100, 1},     /* barely there */
    {"BYPASS", {35, 40, 50, 60}, {0, 0, 0, 0},    0, 2, 2,  0, 100, 0},     /* nothing on the bus at all */
};
#define NMPRE (sizeof MPRE / sizeof MPRE[0])
static void mpre_apply(uint32_t i)
{
    const mpre_t *m = &MPRE[i % NMPRE];
    uint32_t b;
    for (b = 0; b < 4u; b++) { P.eq_f[b] = m->f[b]; P.eq_g[b] = m->g[b]; }
    P.comp = m->comp; P.mc_att = m->att; P.mc_rel = m->rel; P.mc_col = m->col; P.mc_mix = m->mix; P.limit = m->lim;
    P.mpre = (uint8_t)(i % NMPRE);
}                                /* the ARP button's: the patterns, the song, the arpeggiator */
enum { MX_TRK = 4, MX_GLOB };                                    /* MOD: after the four LFOs, the two matrices */
static const char *const PG_TITLE[PG_N] = {"HOME", "SOUND", "SEQ", "ARP", "FX", "GLO", "MOD", "ENV"};
static const char *const SECT_NAME[PG_N][8] = {
    {"MIX", "MASTER", "MUTATE"}, {"EXCITER", "BODY", "BODY 2", "CHARACTER", "FILTER", "FILTER ENV", "OUTPUT"}, {"GRID", "TIMING", "STEP", "LOCKS", "CONDITION"},
    {"PATTERNS", "SONG", "ARP"}, {"DELAY", "REVERB", "EQ LOW", "EQ HIGH", "COMP", "OUTPUT"}, {"TEMPO", "DESIGN", "SETUP", "OPTIONS", "MANUAL"}, {"LFO 1", "LFO 2", "LFO 3", "LFO 4", "TRACK", "GLOBAL"}, {0}};
static const char *const VA_SECT[11] = {"PITCH", "OSC 1", "OSC 2", "OSC 2 MODE", "MIXER", "FILTER", "FILTER ENV", "CHARACTER", "ENVELOPE", "ENVELOPE 2", "OUTPUT"};
static const uint8_t VA_PANEL[11] = {0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 4};             /* left to right, never back */
enum { OV_NONE, OV_SAVE, OV_SEL, OV_TPL, OV_PATCH, OV_NAME };
enum { SM_SAVE, SM_LOAD, SM_DEL, SM_NEW };
enum { PM_SAVE, PM_LOAD, PM_NAME, PM_DEL, PM_TRK };   /* the patches' own list; TRACK: the track's own name */         /* the patches' own list */
static struct {
    uint8_t page, sect[PG_N], trk, cur, spage;
    uint8_t aud_note;                            /* the note an edited step auditions (0 = the track's own) */
    uint32_t held_ms, lock_ms;                   /* when that key went down; when a lock was last turned */
    uint8_t held_key, held_edit;                 /* SEQ: the step key held down (0xFF none), and whether a knob edited it */
    int8_t hot;
    uint32_t hot_ms;
    const char *toast;
    char toast_buf[40];
    uint32_t toast_ms;
    uint8_t ov;
    uint8_t sv_slot, sv_mode, sv_ask;              /* sv_ask: something would be lost, SEL once more does it */
    uint32_t sv_used, sv_np, sv_bpm;               /* which projects there are; the one in view: its patterns and tempo */
    char nm[14]; uint8_t nm_at, nm_fresh, nm_max;          /* a name being written; fresh: the first letter typed replaces what was suggested */
    uint8_t pt_slot, pt_mode;                      /* the sound patches: the one in view */
    wv_params_t pt_keep;                           /* the track's sound as it was before patches were tried on it */
    uint8_t song_cur, mslot, gslot;                       /* the song's row and the matrix slot in hand */
    uint8_t pk_held, seen_pat;                     /* PATTERNS: the key held down (0xFF none) */
    uint8_t oct_down, oct_used;                    /* OCT held: a knob turns in big steps, and then the octave stays */
    uint8_t held_note[27], ar_down;
    uint8_t key_done;                              /* the key in hand was played by the audio interrupt */
    uint8_t sel_down, sel_used;
    uint32_t sel_ms, rand_ms;                      /* rand_ms: when a SEL tap asked (a second tap within 2 s confirms) */
    uint8_t tpl_pick;                              /* the template offered in the overlay */
    uint8_t rec_arm;                               /* REC is armed: knob moves while playing become parameter locks */
    uint8_t rec_id;                                /* the lock id being turned (0 = none) */
    uint32_t rec_ms, rec_mask[NT][2], rec_seen[NT];      /* rec_mask: a bit per lock id (there are more than 32) */
    uint8_t rec_fx[NFX];                           /* and the shared effects */
    wv_params_t rec_kit[NT];                       /* the sounds as they were when recording was armed */
    int8_t oct;
    uint8_t held_trk[27];
    uint8_t last_black;
    uint32_t last_black_ms;
    uint8_t batt;
    uint8_t aud_trk;                             /* a sound just edited: play it once the knob rests */
    uint32_t edit_ms;
    uint16_t mdisp[NT];                          /* the meters as drawn */
    uint8_t flash_pg;
} ui = {.hot = -1, .batt = 0xFF, .aud_trk = 0xFF, .held_key = 0xFF, .pk_held = 0xFF};

static uint32_t mi_at, ext_t0, ext_n, ext_bpm10;     /* MIDI clock in: arrival time, two-beat window, its tempo x10 */
static uint32_t bpm_now(void)                    /* the tempo playing: the outside clock's while one runs, else the project's */
{
    return rq.ext && ext_bpm10 ? (ext_bpm10 + 5u) / 10u : P.bpm;
}
static void usb_apply(void)                      /* GLO > SETUP > USB OUT */
{
#if FELUCCA_UAC
    usb_out8(S.usb8);
#else
    usb8 = S.usb8;
#endif
}
#ifndef FM1_TICKS_PER_US
#define FM1_TICKS_PER_US 24u
#endif
static volatile uint32_t usb_tk;                 /* time spent on USB (the TIMER5 interrupt), for HOME > MASTER */
static uint32_t step_note(uint32_t t) { return key_note[t] ? key_note[t] : aud_base(t); }      /* a new step: the note last played on the keys */
static mslot_t *mx_slot(void)                    /* the slot in hand, on the matrix page in view */
{
    return ui.sect[PG_MOD] == MX_GLOB ? &P.gmod[ui.gslot % MOD_SLOTS] : &P.mod[ui.mslot % MOD_SLOTS];
}
static int md_ok(uint32_t dst, uint32_t trk)     /* has that track's engine this destination? All tracks: has any of them? */
{
    uint32_t have = trk < NT ? (tmpl_eng(trk) ? 2u : 1u) : P.tmpl == TP_6DRUM_2VA ? 3u : 1u;
    return dst < MD_N && (MD_ENG[dst] & have) != 0u;
}
static uint32_t sect_n(uint32_t pg) { if (pg == PG_SEQ) return trk_chord(ui.trk) ? 5u : 4u; return pg == PG_SOUND && P.kit[ui.trk].eng ? 11u : PG_SECTS[pg]; }
static void toast(const char *t) { ui.toast = t; ui.toast_ms = fm1_ms; }
static void w8_toastf(const char *a, int32_t v, const char *b)
{
    char *d = g_put(ui.toast_buf, a);
    d = g_int(d, v);
    g_put(d, b);
    toast(ui.toast_buf);
}

/* ================================================================== the controls */
enum { F_NONE, F_NUM, F_PCT, F_BI, F_EXT, F_BODY, F_DIVN, F_COND, F_STYLE, F_SCALE, F_ROOT, F_DM, F_DT, F_ONOFF, F_NOTE, F_SWING,
       F_BPM, F_LEN, F_SEED, F_ACTION, F_AMT, F_SCOPE, F_THEME, F_NOISE, F_HITS, F_SHAPE, F_MICRO, F_SEMI, F_HUE, F_FONT, F_FLT, F_LSHAPE, F_LRATE, F_MSRC, F_MDST, F_MTRK, F_FOLLOW, F_LDIV, F_MATT, F_MREL, F_TMPL, F_WAVE, F_VAENV, F_SUBW, F_DB, F_EQF, F_RVM, F_CHORD, F_LOCK, F_PAT, F_SPAT, F_REPS, F_ARM, F_ART, F_ARS, F_OCTS, F_SHADE, F_ROW, F_LEDS, F_MPRE, F_USB, F_SONGM, F_MSYNC };
typedef struct { const char *name; uint8_t *u; int8_t *s; uint32_t *w; int16_t lo, hi; uint8_t fmt; uint8_t mask, shift; uint8_t aux; } kp_t;
static const char *const EXT_NAME[3] = {"NOISE", "CLICK", "FM BURST"};
static const char *const BODY_NAME[3] = {"SINE", "FM", "MODAL"};
static const char *const SCALE_NAME[5] = {"MINOR", "DORIAN", "PHRYGIAN", "WHOLE", "CHROM"};
static const char *const ROOT_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const DM_NAME[3] = {"TAPE", "PING", "DUAL"};
static const char *const ACT_NAME[8] = {"", "SEED PATTERN", "SEED KIT", "MUTATE PATTERN", "MUTATE KIT", "CLEAR MODULATION", "EVOLVE TO NEXT", "RANDOM MODULATION"};
static const char *const AR_NAME[AR_N] = {"OFF", "UP", "DOWN", "UP-DOWN", "DOWN-UP", "PLAYED", "RANDOM"};
static const char *const AR_TIME[AR_TIMES] = {"1/4", "1/4 T", "1/8", "1/8 T", "1/16", "1/16 T", "1/32", "1/32 T", "1/64"};
static const char *const SCOPE_NAME[4] = {"ALL", "DRUMS", "MELODY", "THIS TRACK"};
static const uint8_t AMT_PCT[4] = {10, 25, 50, 100};
static const char *const CHORD_NAME[CHORDS] = {"OFF", "TRIAD", "7TH", "SUS2", "SUS4", "5TH", "ADD9", "6TH", "OCTAVE"};
static const char *const RSHAPE[3] = {"FLAT", "DECAY", "RISE"};
static const char *const ACT_SHORT[8] = {"", "SEED PAT", "SEED KIT", "MUT PAT", "MUT KIT", "CLR MOD", "EVOLVE", "RND MOD"};
static const char *const SCOPE_SHORT[4] = {"ALL", "DRUMS", "MELODY", "TRACK"};

/* the names of the lockable parameters, in the order of LOCKS (w8_core.c) */
static const char *const LOCK_NAME[] = {"EXC LVL", "EXC DEC", "EXC COL", "BODY LVL", "BODY DEC", "DAMPING", "SPREAD", "FM INDEX", "TUNE", "SWEEP", "SWP TIME", "DRIVE", "FOLD", "LEVEL", "PAN",
    "SEND A", "SEND B", "CUTOFF", "RESO", "KEYTRK", "FLT ENV", "FLT DEC", "OSC1 WAV", "OSC1 PW", "OSC2 WAV", "OSC2 PW", "OSC2 SEM", "OSC2 DET", "OSC FM", "BALANCE", "SUB", "NOISE", "SATUR",
    "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "GLIDE"};
_Static_assert(sizeof LOCK_NAME / sizeof LOCK_NAME[0] == sizeof LOCKS / sizeof LOCKS[0], "a name for every lockable parameter");
static ws_lock_t *step_locks(uint32_t t, uint32_t s)             /* the step's locks, or 0 when it has none */
{
    ws_step_t *e = &PAT.t[t].step[s & 63u];
    ws_lock_t *l = &PAT.t[t].lock[e->lock < WS_LOCKS ? e->lock : 0u];
    uint32_t q;
    if (!e->vel || !e->lock || e->lock >= WS_LOCKS) return 0;
    for (q = 0; q < WS_NLOCK; q++) if (l->p[q]) return l;
    return 0;
}
static void lock_remove(uint32_t t, uint32_t s, uint32_t k)       /* takes one lock off the step; the last one frees its place */
{
    ws_lock_t *l = step_locks(t, s);
    uint32_t q;
    if (!l) return;
    for (q = k; q + 1u < WS_NLOCK; q++) { l->p[q] = l->p[q + 1u]; l->v[q] = l->v[q + 1u]; }
    l->p[WS_NLOCK - 1u] = 0; l->v[WS_NLOCK - 1u] = 0;
    if (!step_locks(t, s)) PAT.t[t].step[s & 63u].lock = 0;
}
static ws_step_t *w8_cur_step(void) { return &PAT.t[ui.trk].step[ui.cur & 63u]; }
static kp_t knob(uint32_t pg, uint32_t sect, uint32_t k)
{
    kp_t p = {"", 0, 0, 0, 0, 0, F_NONE, 0xFF, 0};
    wv_params_t *w = &P.kit[ui.trk];
    ws_track_t *tk = &PAT.t[ui.trk];
    ws_step_t *st = w8_cur_step();
#define U(nm, f, a, b, ft) do { p.name = nm; p.u = &(f); p.lo = a; p.hi = b; p.fmt = ft; } while (0)
#define SN(nm, f, a, b, ft) do { p.name = nm; p.s = &(f); p.lo = a; p.hi = b; p.fmt = ft; } while (0)
    switch (pg) {
    case PG_HOME:
        if (sect == HM_MIX) {
            switch (k) { case 0: U("LEVEL", w->level, 0, 100, F_PCT); break; case 1: SN("PAN", w->pan, -50, 50, F_BI); break;
                         case 2: U("SEND A", w->send_a, 0, 100, F_PCT); break; default: U("SEND B", w->send_b, 0, 100, F_PCT); break; }
        } else if (sect == HM_MUT) {
            switch (k) { case 0: U("ACTION", P.gen_what, 1, 7, F_ACTION); break; case 1: U("AMOUNT", P.gen_amt, 0, 3, F_AMT); break;
                         case 2: U("SCOPE", P.gen_scope, 0, 3, F_SCOPE); break;
                         default: p.name = "FREEZE"; p.u = &tk->tflags; p.lo = 0; p.hi = 1; p.fmt = F_ONOFF; p.mask = 1; p.shift = 0; break; }
        } else {
            switch (k) { case 0: U("BPM", P.bpm, 40, 240, F_BPM); break; case 1: U("MASTER", P.master, 0, 100, F_PCT); break;
                         case 2: U("COMP", P.comp, 0, 100, F_PCT); break; default: U("LIMIT", P.limit, 0, 1, F_ONOFF); break; }
        }
        break;
    case PG_SOUND:
        if (w->eng) {
            switch (sect) {
            case 0: switch (k) { case 0: SN("TUNE", w->tune, -24, 24, F_SEMI); break; case 1: U("GLIDE", w->va_glide, 0, 100, F_PCT); break;
                                 case 2: U("PH RESET", w->va_phase, 0, 1, F_ONOFF); break; default: break; } break;
            case 1: switch (k) { case 0: U("WAVE", w->va_o1w, 0, 100, F_WAVE); break; case 1: U("PULSE W", w->va_o1pw, 0, 100, F_PCT); break;
                                 case 2: U("SUB", w->va_sub, 0, 100, F_PCT); break; default: U("SUB WAV", w->va_subw, 0, 1, F_SUBW); break; } break;
            case 2: switch (k) { case 0: U("WAVE", w->va_o2w, 0, 100, F_WAVE); break; case 1: U("PULSE W", w->va_o2pw, 0, 100, F_PCT); break;
                                 case 2: SN("SEMI", w->va_o2semi, -48, 48, F_SEMI); break; default: SN("DETUNE", w->va_o2det, -50, 50, F_BI); break; } break;
            case 3: p.u = &w->va_o2flags; p.lo = 0; p.hi = 1; p.fmt = F_ONOFF; p.mask = 1; p.shift = (uint8_t)k;
                    p.name = k == 0u ? "KEYTRACK" : k == 1u ? "SYNC" : k == 2u ? "RING MOD" : "NOISE"; break;
            case 4: switch (k) { case 0: U("BALANCE", w->va_bal, 0, 100, F_PCT); break; case 1: U("FM", w->va_fm, 0, 100, F_PCT); break;
                                 case 2: U("NOISE", w->va_noise, 0, 100, F_PCT); break; default: U("N COLOR", w->va_ncol, 0, 100, F_PCT); break; } break;
            case 5: switch (k) { case 0: U("TYPE", w->flt_type, 0, 3, F_FLT); break; case 1: U("CUTOFF", w->flt_cut, 0, 100, F_PCT); break;
                                 case 2: U("RESO", w->flt_res, 0, 100, F_PCT); break; default: U("KEYTRK", w->flt_key, 0, 100, F_PCT); break; } break;
            case 6: switch (k) { case 0: SN("AMOUNT", w->flt_env, -100, 100, F_BI); break; case 1: U("DECAY", w->flt_dec, 0, 100, F_PCT); break; default: break; } break;
            case 7: switch (k) { case 0: U("SWEEP", w->pe_amt, 0, 100, F_PCT); break; case 1: U("SWP TIME", w->pe_time, 0, 100, F_PCT); break;
                                 case 2: U("DRIVE", w->drive, 0, 100, F_PCT); break; default: U("FOLD", w->fold, 0, 100, F_PCT); break; } break;
            case 8: switch (k) { case 0: U("TYPE", w->va_etype, 0, VA_ENV_N - 1, F_VAENV); break; case 1: U("LOOP", w->va_loop, 0, 1, F_ONOFF); break;
                                 case 2: U("ATTACK", w->va_att, 0, 100, F_PCT); break; default: U("DECAY", w->va_dec, 0, 100, F_PCT); break; } break;
            case 9: switch (k) { case 0: if (w->va_etype == VA_ENV_ADSR) U("SUSTAIN", w->va_sus, 0, 100, F_PCT); break; case 1: U("RELEASE", w->va_rel, 0, 100, F_PCT); break;
                                 case 2: U("SATUR", w->va_sat, 0, 100, F_PCT); break; default: U("OSC LVL", w->va_level, 0, 100, F_PCT); break; } break;
            default: switch (k) { case 0: U("LEVEL", w->level, 0, 100, F_PCT); break; case 1: SN("PAN", w->pan, -50, 50, F_BI); break;
                                  case 2: U("SEND A", w->send_a, 0, 100, F_PCT); break; default: U("SEND B", w->send_b, 0, 100, F_PCT); break; } break;
            }
            break;
        }
        switch (sect) {
        case 0: switch (k) { case 0: U("LEVEL", w->ex_level, 0, 100, F_PCT); break; case 1: U("DECAY", w->ex_decay, 0, 100, F_PCT); break;
                             case 2: U(w->ex_type == WV_EX_NOISE ? "BRIGHT" : "PITCH", w->ex_color, 0, 100, F_PCT); break;
                             default: U("TYPE", w->ex_type, 0, 2, F_EXT); break; } break;
        case 1: switch (k) { case 0: U("MODE", w->body_mode, 0, 2, F_BODY); break; case 1: U("DECAY", w->body_decay, 0, 100, F_PCT); break;
                             case 2: if (w->body_mode != WV_BODY_SINE) U(w->body_mode == WV_BODY_FM ? "RATIO" : "MODES", w->body_spread, 0, 100, F_PCT); break;
                             default: U("LEVEL", w->body_level, 0, 100, F_PCT); break; } break;
        case 2: switch (k) { case 0: if (w->body_mode == WV_BODY_FM) U("FM INDEX", w->body_fm, 0, 100, F_PCT); break;
                             case 1: if (w->body_mode == WV_BODY_MODAL) U("DAMPING", w->body_damp, 0, 100, F_PCT); break;
                             case 2: SN("TUNE", w->tune, -24, 24, F_SEMI); break; default: break; } break;
        case 3: switch (k) { case 0: U("SWEEP", w->pe_amt, 0, 100, F_PCT); break; case 1: U("SWP TIME", w->pe_time, 0, 100, F_PCT); break;
                             case 2: U("DRIVE", w->drive, 0, 100, F_PCT); break; default: U("FOLD", w->fold, 0, 100, F_PCT); break; } break;
        case 4: switch (k) { case 0: U("TYPE", w->flt_type, 0, 3, F_FLT); break; case 1: U("CUTOFF", w->flt_cut, 0, 100, F_PCT); break;
                             case 2: U("RESO", w->flt_res, 0, 100, F_PCT); break; default: U("KEYTRK", w->flt_key, 0, 100, F_PCT); break; } break;
        case 5: switch (k) { case 0: SN("AMOUNT", w->flt_env, -100, 100, F_BI); break; case 1: U("DECAY", w->flt_dec, 0, 100, F_PCT); break; default: break; } break;
        default: switch (k) { case 0: U("LEVEL", w->level, 0, 100, F_PCT); break; case 1: SN("PAN", w->pan, -50, 50, F_BI); break;
                              case 2: U("SEND A", w->send_a, 0, 100, F_PCT); break; default: U("SEND B", w->send_b, 0, 100, F_PCT); break; } break;
        }
        break;
    case PG_SEQ:
        if (sect == 0u) {
            if (trk_chord(ui.trk)) {                             /* the chord track: the chord sits beside the note (the key and scale make the chord's notes) */
                switch (k) { case 0: U("NOTE", st->note, 0, 127, F_NOTE); break;
                             case 1: U("CHORD", st->flags, 0, CHORDS - 1, F_CHORD); p.mask = 15; p.shift = WS_F_CHORD_SHIFT; break;
                             case 2: U("VELOCITY", st->vel, 0, 127, F_NUM); break; default: U("CHANCE", st->prob, 0, 100, F_PCT); break; }
            } else
            switch (k) { case 0: U("NOTE", st->note, 0, 127, F_NOTE); break; case 1: U("VELOCITY", st->vel, 0, 127, F_NUM); break;
                         case 2: U("CHANCE", st->prob, 0, 100, F_PCT); break; default: U("COND", st->cond, 0, WS_C_N - 1, F_COND); break; }
        } else if (sect == 1u) {
            switch (k) { case 0: U("LENGTH", tk->len, 1, 64, F_LEN); break; case 1: U("DIVISION", tk->div, 0, WS_DIVS - 1, F_DIVN); break;
                         case 2: U("SWING", tk->swing, 0, WS_SWING_MAX, F_SWING); break; default: U("G.SWING", PAT.gswing, 0, WS_SWING_MAX, F_SWING); break; }
        } else if (sect == 3u) {                                 /* LOCKS: what this step changes in the sound, up to four */
            ws_lock_t *l = step_locks(ui.trk, ui.cur);
            if (l && l->p[k] && l->p[k] <= NLOCKALL) { U(l->p[k] > NLOCKDEF ? FX_NAME[l->p[k] - NLOCKDEF - 1u] : LOCK_NAME[l->p[k] - 1u], l->v[k], 0, 127, F_LOCK); p.aux = l->p[k]; }
        } else if (sect == 4u) {                                 /* the chord track only: the step's condition, which CHORD displaced from the first section */
            if (k == 0u) U("COND", st->cond, 0, WS_C_N - 1, F_COND);
        } else {
            switch (k) { case 0: p.name = "RATCHET"; p.u = &st->ratchet; p.lo = 1; p.hi = 8; p.fmt = F_HITS; p.mask = 15; p.shift = 0; break;
                         case 1: p.name = "SHAPE"; p.u = &st->ratchet; p.lo = 0; p.hi = 2; p.fmt = F_SHAPE; p.mask = 3; p.shift = 4; break;
                         case 2: SN("MICRO", st->micro, -50, 50, F_MICRO); break; default: if (w->eng) U("NOTE LEN", st->gate, 0, 200, F_PCT); break; }       /* a drum rings for as long as its decays say: it has no note length */
        }
        break;
    case PG_ARP:
        if (sect == AP_PAT) {
            if (k == 0u) U("PATTERN", P.cur_pat, 0, NPAT - 1, F_PAT); else if (k == 3u) U("SONG", P.song_on, 0, 2, F_SONGM);
        } else if (sect == AP_SONG) {
            uint8_t *r = SROW(ui.song_cur % SONG_ROWS);
            switch (k) { case 0: U("ROW", ui.song_cur, 0, SONG_ROWS - 1, F_ROW); break; case 1: U("PATTERN", r[0], 0, NPAT, F_SPAT); break;
                         case 2: if (r[0]) U("TIMES", r[1], 1, 16, F_REPS); break; default: U("SONG", P.song_on, 0, 2, F_SONGM); break; }
        } else
        switch (k) { case 0: U("MODE", P.arp_mode, 0, AR_N - 1, F_ARM); break; case 1: U("TIME", P.arp_time, 0, AR_TIMES - 1, F_ART); break;
                     case 2: U("RANGE", P.arp_oct, 1, 4, F_OCTS); break; default: U("SCALE", P.arp_scale, 0, WG_SCALES, F_ARS); break; }
        break;
    case PG_MOD:
        if (sect < 4u) {
            lfo_t *l = &P.lfo[sect];
            switch (k) { case 0: U("SHAPE", l->shape, 0, LS_N - 1, F_LSHAPE); break; case 1: if (l->clk) U("NOTE", l->sync, 0, LSYNCS - 1, F_LDIV); else U("RATE", l->rate, 0, 100, F_LRATE); break;
                         case 2: U("CLOCK", l->clk, 0, 1, F_ONOFF); break;
                         default: U("DEPTH", l->depth, 0, 100, F_PCT); break; }
        } else {
            mslot_t *m = mx_slot();
            int gl = sect == MX_GLOB;
            switch (k) { case 0: U("SOURCE", m->src, 0, MS_N - 1, F_MSRC); break; case 1: U("DEST", m->dst, 0, MD_N - 1, F_MDST); break;
                         case 2: if (!gl || m->src >= MS_VEL) U(gl ? "HITS OF" : "TRACK", m->trk, 0, 8, F_MTRK); break;       /* a shared effect has no track, except whose hits it listens to */ default: SN("AMOUNT", m->amt, -100, 100, F_BI); break; }
        }
        break;
    case PG_ENV: {                                  /* the master envelopes: two, each with the tracks it follows */
        genv_t *g = &P.genv[sect >> 1];
        if (!(sect & 1u)) {
            switch (k) { case 0: U("ENVELOPE", g->on, 0, 1, F_ONOFF); break; case 1: U("ATTACK", g->att, 0, 100, F_PCT); break;
                         case 2: U("HOLD", g->hold, 0, 100, F_PCT); break; default: U("DECAY", g->dec, 0, 100, F_PCT); break; }
        } else {
            switch (k) { case 0: U("GATES", g->amp, 0, 1, F_ONOFF); break;
                         case 1: p.name = trk_name(ui.trk); p.u = &g->mask; p.lo = 0; p.hi = 1; p.fmt = F_FOLLOW; p.mask = 1; p.shift = (uint8_t)ui.trk; break;
                         default: break; }
        }
        break;
    }
    case PG_FX:
        if (sect == 0u) {
            switch (k) { case 0: U("TIME", P.dly_time, 0, 7, F_DT); break; case 1: U("FEEDBK", P.dly_fb, 0, 100, F_PCT); break;       /* PRESET: the mode */
                         case 2: U("TONE", P.dly_tone, 0, 100, F_PCT); break; default: U("RETURN", P.dly_ret, 0, 100, F_PCT); break; }
        } else if (sect == 1u) {
            switch (k) { case 0: U("SIZE", P.rev_size, 0, 100, F_PCT); break; case 1: U("DAMP", P.rev_damp, 0, 100, F_PCT); break;
                         case 2: U("WIDTH", P.rev_width, 0, 100, F_PCT); break; default: U("RETURN", P.rev_ret, 0, 100, F_PCT); break; }
        } else if (sect == 2u || sect == 3u) {
            uint32_t bd = (sect - 2u) * 2u + (k >> 1);
            static const char *const FN[4] = {"LOW", "LOW MID", "HI MID", "HIGH"};
            if (k & 1u) { SN("GAIN", P.eq_g[bd], -15, 15, F_DB); } else { U(FN[bd], P.eq_f[bd], 0, 100, F_EQF); }
            p.aux = (uint8_t)bd;
        } else if (sect == 4u) {
            switch (k) { case 0: U("INPUT", P.comp, 0, 100, F_PCT); break; case 1: U("ATTACK", P.mc_att, 0, 5, F_MATT); break;
                         case 2: U("RELEASE", P.mc_rel, 0, 5, F_MREL); break; default: U("TUBE", P.mc_col, 0, 100, F_PCT); break; }
        } else {
            switch (k) { case 0: U("MIX", P.mc_mix, 0, 100, F_PCT); break; case 1: U("LIMIT", P.limit, 0, 1, F_ONOFF); break;
                         case 2: U("MASTER", P.master, 0, 100, F_PCT); break; default: U("PRESET", P.mpre, 0, NMPRE - 1, F_MPRE); break; }
        }
        break;
    default:
        if (sect == 0u) {
            switch (k) { case 0: U("BPM", P.bpm, 40, 240, F_BPM); break; case 1: U("G.SWING", PAT.gswing, 0, WS_SWING_MAX, F_SWING); break;
                         case 2: U("ROOT", P.root, 0, 11, F_ROOT); break; default: U("SCALE", P.scale, 0, WG_SCALES - 1, F_SCALE); break; }
        } else if (sect == 3u) {                         /* OPTIONS */
            if (k == 0u) U("PREVIEW", S.preview, 0, 1, F_ONOFF);
        } else if (sect == 4u) {                         /* MANUAL: the knobs scroll it */
        } else if (sect == 2u) {
            if (k == 0u) U("TEMPLATE", P.tmpl, 0, TP_N - 1, F_TMPL);
            else if (k == 1u) U("USB OUT", S.usb8, 0, 1, F_USB);
            else if (k == 2u) U("SYNC", S.msync_off, 0, 1, F_MSYNC);
            else if (k == 3u) U("BTN LEDS", S.btn_off, 0, 1, F_LEDS);
        } else {
            switch (k) { case 0: U("THEME", S.theme, 0, NTHEME - 1, F_THEME); break; case 1: U("ACCENT", S.accent, 0, 24, F_HUE); break;
                         case 2: U("SHADE", S.light, 0, 1, F_SHADE); break; default: U("FONT", S.font, 0, 1, F_FONT); break; }
        }
        break;
    }
    return p;
}
static int32_t kp_get(const kp_t *k)
{
    if (k->w) return (int32_t)(*k->w & 0xFFFFu);
    if (k->u) { int32_t v = (int32_t)((*k->u >> k->shift) & k->mask); if (k->fmt == F_HITS && !v) v = 1; return v; }
    return k->s ? *k->s : 0;
}
static void kp_set(const kp_t *k, int32_t v)
{
    if (k->fmt == F_SEED && k->w) { *k->w = (uint32_t)((int32_t)*k->w + v); return; }   /* v is the delta here */
    v = clampi(v, k->lo, k->hi);
    if (k->u) *k->u = (uint8_t)((*k->u & ~(k->mask << k->shift)) | ((uint32_t)v & k->mask) << k->shift);
    else if (k->s) *k->s = (int8_t)v;
}
static char *note_txt(char *b, int32_t n)        /* C4 = MIDI 60 */
{
    static const char *const NN[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char *d = g_put(b, NN[((n % 12) + 12) % 12]);
    d = g_int(d, n / 12 - 1);
    return d;
}
static const char *kp_text(const kp_t *k, char *b)
{
    int32_t v = kp_get(k);
    char *d = b;
    *b = 0;
    switch (k->fmt) {
    case F_EXT: return EXT_NAME[clampi(v, 0, 2)];
    case F_BODY: return BODY_NAME[clampi(v, 0, 2)];
    case F_DIVN: return WS_DIV_NAME[clampi(v, 0, WS_DIVS - 1)];
    case F_COND: return WS_COND_NAME[clampi(v, 0, WS_C_N - 1)];
    case F_LOCK: if (k->aux > NLOCKDEF) { uint32_t i = k->aux - NLOCKDEF - 1u, x = ((uint32_t)v * fx_hi(i) + 63u) / 127u; if (i == FX_DTIME) return DT_NAME[x & 7u]; g_int(d, (int32_t)x); return b; }
                 { const lockdef_t *q = &LOCKS[(k->aux ? k->aux : 1u) - 1u]; g_int(d, q->lo + (v * (q->hi - q->lo) + 63) / 127); return b; }
    case F_CHORD: return CHORD_NAME[clampi(v, 0, CHORDS - 1)];
    case F_PAT: d = g_put(d, "P"); g_int(d, v + 1); return b;
    case F_SPAT: if (!v) return "END"; d = g_put(d, "P"); g_int(d, v); return b;
    case F_REPS: d = g_put(d, "x"); g_int(d, v); return b;
    case F_ROW: g_int(d, v + 1); return b;
    case F_ARM: return AR_NAME[clampi(v, 0, AR_N - 1)];
    case F_ART: return AR_TIME[clampi(v, 0, AR_TIMES - 1)];
    case F_ARS: return v ? SCALE_NAME[clampi(v - 1, 0, 4)] : "OFF";
    case F_OCTS: d = g_int(d, v); g_put(d, v > 1 ? " OCTS" : " OCT"); return b;
    case F_USB: return v ? "1-8 DRY" : "STEREO";
    case F_MSYNC: return v ? "OFF" : "ON";
    case F_SONGM: return v == 1 ? "ON END" : v ? "ON LOOP" : "OFF";
    case F_BPM: g_int(d, rq.ext ? (int32_t)bpm_now() : v); return b;      /* synced: the outside tempo (turning it sets the project's, heard once the clock stops) */
    case F_MPRE: return MPRE[clampi(v, 0, NMPRE - 1)].name;
    case F_LEDS: return v ? "OFF" : "ON";
    case F_SHADE: return v ? "LIGHT" : "DARK";
    case F_SCALE: return SCALE_NAME[clampi(v, 0, 4)];
    case F_ROOT: return ROOT_NAME[clampi(v, 0, 11)];
    case F_DM: return DM_NAME[clampi(v, 0, 2)];
    case F_DT: return DT_NAME[clampi(v, 0, 7)];
    case F_ONOFF: return v ? "ON" : "OFF";
    case F_ACTION: return ACT_SHORT[clampi(v, 0, 7)];
    case F_SCOPE: return SCOPE_SHORT[clampi(v, 0, 3)];
    case F_THEME: return THEMES[clampi(v, 0, (int32_t)NTHEME - 1)].name;
    case F_SHAPE: return RSHAPE[clampi(v, 0, 2)];
    case F_NOTE: note_txt(b, v); return b;
    case F_PCT: d = g_int(d, v); g_put(d, "%"); return b;
    case F_BI: d = g_int(d, v); return b;
    case F_SEMI: if (v > 0) *d++ = '+'; g_int(d, v); return b;
    case F_MICRO: if (v > 0) *d++ = '+'; d = g_int(d, v); g_put(d, "%"); return b;
    case F_SWING: d = g_int(d, 50 + v); g_put(d, "%"); return b;
    case F_AMT: d = g_int(d, AMT_PCT[clampi(v, 0, 3)]); g_put(d, "%"); return b;
    case F_LSHAPE: return LS_NAME[clampi(v, 0, LS_N - 1)];
    case F_MATT: return MC_ATT_NAME[clampi(v, 0, 5)];
    case F_MREL: return MC_REL_NAME[clampi(v, 0, 5)];
    case F_LDIV: return LSYNC_NAME[clampi(v, 0, LSYNCS - 1)];
    case F_LRATE:
        { uint32_t h = (uint32_t)scale_exp2(5u, v * 256 / 10); char *d = g_int(b, (int32_t)(h / 100u)); d = g_put(d, "."); *d++ = (char)('0' + (int32_t)(h % 100u) / 10); *d++ = (char)('0' + (int32_t)(h % 10u)); g_put(d, "HZ"); return b; }
    case F_MSRC: return MS_NAME[clampi(v, 0, MS_N - 1)];
    case F_MDST: return MD_NAME[clampi(v, 0, MD_N - 1)];
    case F_MTRK: return v >= 8 ? "ALL" : trk_name((uint32_t)clampi(v, 0, 7));
    case F_FOLLOW: return v ? "FOLLOWS" : "IGNORES";
    case F_DB: d = g_put(d, v > 0 ? "+" : ""); d = g_int(d, v); g_put(d, "DB"); return b;
    case F_EQF: { uint32_t bd = k->aux & 3u, hz;
                  hz = (uint32_t)scale_exp2(20u, (EQ_LO[bd] + v * ((int32_t)EQ_HI[bd] - (int32_t)EQ_LO[bd]) / 100) * 2534 / 255);
                  if (hz >= 1000u) { d = g_int(d, (int32_t)(hz / 1000u)); d = g_put(d, "."); d = g_int(d, (int32_t)(hz % 1000u / 100u)); g_put(d, "K"); } else { d = g_int(d, (int32_t)hz); g_put(d, "HZ"); }
                  return b; }
    case F_RVM: return RV_MODE_NAME[clampi(v, 0, (int32_t)RV_MODES - 1)];
    case F_TMPL: return TMPL_NAME[clampi(v, 0, TP_N - 1)];
    case F_VAENV: return VA_ENV_NAME[clampi(v, 0, VA_ENV_N - 1)];
    case F_SUBW: return v ? "TRIANGLE" : "SQUARE";
    case F_WAVE: return v <= 0 ? "SINE" : v < 33 ? "SIN-TRI" : v == 33 ? "TRIANGLE" : v < 66 ? "TRI-SAW" : v == 66 ? "SAW" : v < 100 ? "SAW-PLS" : "PULSE";
    case F_FLT: return v == 1 ? "LOW PASS" : v == 2 ? "HI PASS" : v == 3 ? "BND PASS" : "OFF";
    case F_FONT: return v ? "NOVA SQ" : "AGDASIMA";
    case F_HUE: if (!v) return "THEME"; d = g_int(d, ((v - 1) * 15)); return b;
    case F_SEED: d = g_put(d, "#"); g_int(d, v); return b;
    case F_NONE: return "--";
    default: g_int(d, v); return b;
    }
}
/* note lengths are listed short to long, and turn the other way: to the right is faster */
static int kp_rev(const kp_t *k) { return k->fmt == F_DIVN || k->fmt == F_DT || k->fmt == F_LEDS || (k->fmt == F_LOCK && k->aux == NLOCKDEF + 1u + FX_DTIME); }
static int32_t kp_pct(const kp_t *k)
{
    int32_t v = kp_get(k), r = k->hi - k->lo;
    if (k->fmt == F_SEED || r <= 0) return 0;
    if (kp_rev(k)) return (k->hi - v) * 100 / r;
    return (v - k->lo) * 100 / r;
}

/* ================================================================== checks on whatever comes out of the flash */
static void kit_sanitize(wv_params_t *w)
{
    if (w->ex_type >= WV_EX_N) w->ex_type = 0;
    if (w->body_mode >= WV_BODY_N) w->body_mode = 0;
    if (w->ex_level > 100u) w->ex_level = 100;
    if (w->ex_decay > 100u) w->ex_decay = 50;
    if (w->ex_color > 100u) w->ex_color = 50;
    if (w->body_level > 100u) w->body_level = 100;
    if (w->body_decay > 100u) w->body_decay = 50;
    if (w->body_damp > 100u) w->body_damp = 0;
    if (w->body_spread > 100u) w->body_spread = 0;
    if (w->body_fm > 100u) w->body_fm = 0;
    if (w->pe_amt > 100u) w->pe_amt = 0;
    if (w->pe_time > 100u) w->pe_time = 20;
    if (w->drive > 100u) w->drive = 0;
    if (w->fold > 100u) w->fold = 0;
    if (w->level > 100u) w->level = 85;
    if (w->send_a > 100u) w->send_a = 0;
    if (w->send_b > 100u) w->send_b = 0;
    if (w->flt_type > 3u) w->flt_type = 0;
    w->eng &= 1u;
    if (w->va_o1w > 100u) w->va_o1w = 66;
    if (w->va_o2w > 100u) w->va_o2w = 66;
    if (w->va_o1pw > 100u) w->va_o1pw = 30;
    if (w->va_o2pw > 100u) w->va_o2pw = 30;
    if (w->va_o2semi < -48 || w->va_o2semi > 48) w->va_o2semi = 0;
    if (w->va_o2det < -50 || w->va_o2det > 50) w->va_o2det = 0;
    w->va_o2flags &= 15u;
    if (w->va_fm > 100u) w->va_fm = 0;
    if (w->va_bal > 100u) w->va_bal = 50;
    if (w->va_sub > 100u) w->va_sub = 0;
    if (w->va_noise > 100u) w->va_noise = 0;
    if (w->va_level > 100u) w->va_level = 80;
    if (w->va_sat > 100u) w->va_sat = 0;
    w->va_subw &= 1u;
    if (w->va_ncol > 100u) w->va_ncol = 60;
    w->va_phase &= 1u;
    if (w->va_glide > 100u) w->va_glide = 0;
    if (w->va_etype >= VA_ENV_N) w->va_etype = 0;
    w->va_loop &= 1u;
    if (w->va_att > 100u) w->va_att = 0;
    if (w->va_dec > 100u) w->va_dec = 50;
    if (w->va_sus > 100u) w->va_sus = 60;
    if (w->va_rel > 100u) w->va_rel = 30;
    w->gmul = 0; w->pitch_off = 0; w->o2_off = 0;
    if (w->flt_cut > 100u) w->flt_cut = 100;
    if (w->flt_res > 100u) w->flt_res = 0;
    if (w->flt_key > 100u) w->flt_key = 0;
    if (w->flt_env < -100 || w->flt_env > 100) w->flt_env = 0;
    if (w->flt_dec > 100u) w->flt_dec = 100;
    w->aeg_on = 0;                                  /* no per-track amp envelope: the master envelopes (ENV) do that */
    if (w->aeg_att > 100u) w->aeg_att = 0;
    if (w->aeg_hold > 100u) w->aeg_hold = 0;
    if (w->aeg_dec > 100u) w->aeg_dec = 100;
    w->gmul = 0; w->pitch_off = 0;
    if (w->tune < -36 || w->tune > 36) w->tune = 0;
    if (w->pan < -50 || w->pan > 50) w->pan = 0;
}
static void pat_sanitize(ws_pattern_t *p)
{
    uint32_t t, s, q;
    if (p->gswing > WS_SWING_MAX) p->gswing = 0;
    for (t = 0; t < NT; t++) {
        ws_track_t *k = &p->t[t];
        if (k->len < 1u || k->len > WS_STEPS) k->len = 16;
        if (k->div >= WS_DIVS) k->div = WS_DIV_1_16;
        if (k->swing > WS_SWING_MAX) k->swing = 0;
        for (s = 0; s < WS_STEPS; s++) {
            ws_step_t *e = &k->step[s];
            if (!e->vel) { memset(e, 0, sizeof *e); e->prob = 100; continue; }     /* an empty step holds nothing */
            if (e->note > 127u || !e->note) e->note = 60;
            if (e->vel > 127u) e->vel = 100;
            if (e->prob > 100u) e->prob = 100;
            if (e->cond >= WS_C_N) e->cond = 0;
            if ((e->flags >> WS_F_CHORD_SHIFT) >= CHORDS) e->flags &= 0x0Fu;
            if ((e->ratchet & 15u) > 8u) e->ratchet = 0;
            if (e->micro < -50 || e->micro > 50) e->micro = 0;
            if (e->lock >= WS_LOCKS) e->lock = 0;
        }
        for (q = 1; q < WS_LOCKS; q++) {                         /* locks no step uses */
            for (s = 0; s < WS_STEPS; s++) if (k->step[s].lock == q) break;
            if (s == WS_STEPS) memset(&k->lock[q], 0, sizeof k->lock[q]);
        }
    }
}
static void proj_sanitize(void)
{
    uint32_t t;
    if (P.bpm < 40u || P.bpm > 240u) P.bpm = 120;
    if (P.style >= WG_STYLES) P.style = 0;
    for (t = 0; t < NT; t++) {                   /* track names: A-Z, 0-9, - and spaces, ended */
        uint32_t i;
        P.tname[t][sizeof P.tname[0] - 1u] = 0;
        for (i = 0; P.tname[t][i]; i++) { char ch = P.tname[t][i]; if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == ' ')) { memset(P.tname[t], 0, sizeof P.tname[0]); break; } }
        if (P.tname[t][0] == ' ') memset(P.tname[t], 0, sizeof P.tname[0]);
    }
    for (t = 0; t < NLFO; t++) { lfo_t *l = &P.lfo[t]; if (l->shape >= LS_N) l->shape = 0; if (l->rate > 100u) l->rate = 40; if (l->sync >= LSYNCS) l->sync = 4; l->clk &= 1u; if (l->depth > 100u) l->depth = 100; l->restart &= 1u; }
    for (t = 0; t < NGENV; t++) { genv_t *g = &P.genv[t]; g->on &= 1u; g->amp &= 1u; if (g->att > 100u) g->att = 0; if (g->hold > 100u) g->hold = 0; if (g->dec > 100u) g->dec = 40; }
    for (t = 0; t < MOD_SLOTS; t++) {
        mslot_t *m = &P.mod[t], *g = &P.gmod[t];
        if (g->src >= MS_N || g->dst >= MD_N || !MD_GLOB(g->dst) || g->trk > 8u || g->amt < -100 || g->amt > 100) { memset(g, 0, sizeof *g); g->dst = MD_DTIME; }
        if (m->src && m->dst < MD_N && MD_GLOB(m->dst)) {
            uint32_t q;
            for (q = 0; q < MOD_SLOTS; q++) if (!P.gmod[q].src) { P.gmod[q] = *m; break; }
            memset(m, 0, sizeof *m);
        }
    }
    if (P.mpre >= NMPRE) P.mpre = 0;
    for (t = 0; t < MOD_SLOTS; t++) { mslot_t *m = &P.mod[t]; if (m->src >= MS_N || m->dst >= MD_N || m->trk > 8u || m->amt < -100 || m->amt > 100) { m->src = 0; m->amt = 0; m->dst = 0; m->trk = 8; } }
    if (P.root > 11u) P.root = 0;
    if (P.scale >= WG_SCALES) P.scale = 0;
    { uint8_t *c = &P.ctrl.complexity; for (t = 0; t < 8u; t++) if (c[t] > 100u) c[t] = 100; }
    for (t = 0; t < NPAT; t++) pat_sanitize(&BANK[t]);
    if (P.tmpl >= TP_N) P.tmpl = 0;
    for (t = 0; t < NT; t++) {
        wv_params_t *w = &P.kit[t];
        if (w->eng != tmpl_eng(t)) kit_stock(t);             /* the engine follows the template (a project from before templates: a stock sound) */
        kit_sanitize(w);
    }
    if (P.dly_mode >= DM_N) P.dly_mode = 0;
    if (P.dly_time > 7u) P.dly_time = 4;
    if (P.dly_fb > 100u) P.dly_fb = 40;
    if (P.dly_tone > 100u) P.dly_tone = 50;
    if (P.dly_ret > 100u) P.dly_ret = 40;
    if (P.rev_size > 100u) P.rev_size = 70;
    if (P.rev_damp > 100u) P.rev_damp = 45;
    if (P.rev_ret > 100u) P.rev_ret = 40;
    if (P.rev_width > 100u) P.rev_width = 80;
    if (P.rev_mode >= RV_MODES || P.rev_mode == 3u) P.rev_mode = 0;
    if (P.comp > 100u) P.comp = 35;
    if (P.mc_att > 5u) P.mc_att = 2;
    if (P.mc_rel > 5u) P.mc_rel = 2;
    if (P.mc_col > 100u) P.mc_col = 25;
    if (P.mc_mix > 100u) P.mc_mix = 100;
    if (P.master > 100u) P.master = 85;
    if (P.gen_what < 1u || P.gen_what > 7u) P.gen_what = 3;
    P.cur_pat %= NPAT; P.arp_hold &= 1u;
    if (!P.song_v2) { if (P.song_on) P.song_on = 2u; P.song_v2 = 1; }       /* before 0.9.2 a song went round and round */
    if (P.song_on > 2u) P.song_on = 2u;
    if (P.arp_mode >= AR_N) P.arp_mode = 0;
    if (P.arp_time >= AR_TIMES) P.arp_time = 4;
    if (P.arp_oct < 1u || P.arp_oct > 4u) P.arp_oct = 1;
    if (P.arp_scale > WG_SCALES) P.arp_scale = 0;
    for (t = 0; t < SONG_ROWS; t++) { if (SROW(t)[0] > NPAT) SROW(t)[0] = 0; if (SROW(t)[1] < 1u || SROW(t)[1] > 16u) SROW(t)[1] = 1; }
    if (P.gen_amt > 3u) P.gen_amt = 1;
    if (P.gen_scope > 3u) P.gen_scope = 0;
}
#include "w8_store.c"
/* ================================================================== drawing helpers */
static void w8_xmark(int32_t x, int32_t y, uint16_t c) { g_hline(x - 3, y, 7, c); g_vline(x, y - 3, 7, c); }
static void panel(int32_t x, int32_t y, int32_t w, int32_t h, int sel)
{
    g_fill(x, y, w, h, T.panel);
    g_box(x, y, w, h, 1, sel ? T.acc : T.line);
}
static void w8_tri_right(int32_t x, int32_t y, int32_t h, uint16_t c)
{
    int32_t i;
    for (i = 0; i < h / 2 + 1; i++) g_vline(x + i, y + i, h - 2 * i, c);
}
/* the battery: an outline with three cells (ui.batt 0..3 bars, 4 = on USB power, 0xFF = not read yet); a bolt when charging */
static void w8_battery(int32_t x, int32_t y)
{
    uint32_t n = ui.batt, i;
    uint16_t c = n == 0u ? T.red : T.text;
    if (n == 0xFFu) return;
    g_box(x, y, 30, 12, 1, c);
    g_fill(x + 30, y + 3, 3, 6, c);
    if (n >= 4u) {
        g_line(x + 17, y + 2, x + 11, y + 6, T.acc); g_line(x + 11, y + 6, x + 19, y + 6, T.acc);
        g_line(x + 19, y + 6, x + 13, y + 10, T.acc);
        return;
    }
    for (i = 0; i < (n ? n : 1u); i++)
        g_fill(x + 3 + (int32_t)i * 9, y + 3, 8, 6, n == 0u ? T.red : T.acc);
}
static void header(const char *title, const char *sect)
{
    char b[16];
    int32_t x = 8, wsect = sect ? g_text_w(g_fs, sect) : 0;
    g_fill(0, 0, GW, 21, T.bg);
    g_text(g_fs, x, 3, title, T.acc); x += g_text_w(g_fs, title) + 8;     /* no app name on the pages: the room is the page's */
    if (sect && x + wsect <= 146) g_text(g_fs, x, 3, sect, T.text);
    if ((ui.page == PG_HOME || (ui.page == PG_ARP && ui.sect[PG_ARP] != AP_ARP)) && sect) {      /* project / pattern; the next one while it waits for the bar */
        uint32_t n = pat_req < NPAT && fm1_ms & 256u ? pat_req : P.cur_pat;
        char *q = g_put(b, "P"); q = g_int(q, (int32_t)S.slot + 1); q = g_put(q, "/P"); g_int(q, (int32_t)n + 1);
        g_text(g_fs, x + wsect + 8, 3, b, T.acc2);
    }
    g_int(b, (int32_t)bpm_now());
    if (rq.shed >= 4u && fm1_ms / 500u & 1u) g_text_r(g_ms, 178, 5, "CPU", T.red);     /* the overload guard is really cutting: the tempo's place says so every other half second (HOME > MASTER shows the lighter trims) */
    else g_text_r(g_ms, 178, 5, b, T.text);
    if (rq.run) {                                        /* the bar: full on the 1, a paler flash on 2, 3 and 4, an outline between */
        uint32_t now = SEQ.now % BAR_TICKS, in = now % WS_PPQN;
        w8_tri_right(186, 5, 10, T.acc);
        if (now >= WS_PPQN) { if (in < WS_PPQN * 2u / 5u) w8_tri_right(186, 5, 10, w8_mix8(T.bg, T.acc, 120u)); else w8_tri_right(187, 7, 6, T.bg); }
    }
    else { g_fill(186, 5, 3, 10, T.dim); g_fill(192, 5, 3, 10, T.dim); }
    w8_battery(204, 5);
    g_hline(0, 21, GW, T.line);
    if (ui.rec_arm) { g_fill(0, 0, GW, 2, RGB(230, 30, 30)); if (!rq.run || fm1_ms / 400u & 1u) g_disc(152, 12, 3, RGB(230, 30, 30)); }
    w8_xmark(3, 27, T.line); w8_xmark(236, 27, T.line);
}
static void footer(const char *hint, uint32_t pg)
{
    uint32_t n = sect_n(pg), i;
    g_hline(0, 219, GW, T.line);
    g_text(g_ms, 8, 225, hint, T.dim);
    if (n > 12u) {                                       /* too many for dots: the number */
        char b[12], *d = g_int(b, (int32_t)ui.sect[pg] + 1);
        d = g_put(d, "/"); g_int(d, (int32_t)n);
        g_text_r(g_ms, 232, 225, b, T.acc);
        return;
    }
    for (i = 0; i < n; i++) {
        int32_t x = 232 - (int32_t)(n - 1u - i) * 8;
        if (i == ui.sect[pg]) g_disc(x, 231, 3, T.acc);
        else g_circle(x, 231, 2, T.dim);
    }
}
/* ================================================================== the field: a halftone of square dots, 5 px apart. A dot's size is how much
 * energy there is at that place and time; nothing else is drawn in these pictures. 48 columns fill the screen. */
#define FD 5
#define FCOLS 48
static void f_dot(int32_t x0, int32_t y0, int32_t col, int32_t row, int32_t e, uint16_t c)      /* e 0..255 */
{
    int32_t s = e > 190 ? 4 : e > 120 ? 3 : e > 55 ? 2 : 1, x = x0 + col * FD, y = y0 + row * FD, o = (4 - s) / 2;
    g_fill(x + o, y + o, s, s, e > 55 ? c : w8_mix8(T.line, c, (uint32_t)clampi(e, 0, 55) * 3u));
}
static uint32_t f_hash(uint32_t a, uint32_t b, uint32_t c) { uint32_t h = a * 2654435761u ^ b * 2246822519u ^ c * 3266489917u; h ^= h >> 15; h *= 2246822519u; return h ^ h >> 13; }
/* a row of n dots, filled up to pct */
static void f_bar(int32_t x, int32_t y, int32_t n, int32_t pct, uint16_t c)
{
    int32_t i, on = (clampi(pct, 0, 100) * n + 50) / 100;
    if (pct > 0 && !on) on = 1;
    for (i = 0; i < n; i++) f_dot(x, y, i, 0, i < on ? (i == on - 1 ? 255 : 130) : 0, c);
}
static void knob_row(uint32_t pg, uint32_t sect, int32_t y)
{
    uint32_t k;
    char b[24];
    for (k = 0; k < 4u; k++) {
        kp_t p = knob(pg, sect, k);
        int32_t x = 8 + (int32_t)k * 56;
        int hot = ui.hot == (int8_t)k;
        if (p.fmt == F_NONE) { f_bar(x, y + 36, 10, 0, T.line); continue; }
        g_text(g_ms, x, y + 2, p.name, hot ? T.acc : T.dim);
        {
            const char *s = kp_text(&p, b);
            if (p.fmt == F_EXT || p.fmt == F_BODY || p.fmt == F_DIVN || p.fmt == F_COND || p.fmt == F_STYLE || p.fmt == F_SCALE ||
                p.fmt == F_DM || p.fmt == F_DT || p.fmt == F_ACTION || p.fmt == F_SCOPE || p.fmt == F_THEME || p.fmt == F_FONT || p.fmt == F_FLT || p.fmt == F_LSHAPE || p.fmt == F_LRATE || p.fmt == F_LDIV || p.fmt == F_MATT || p.fmt == F_MREL || p.fmt == F_MSRC || p.fmt == F_MDST || p.fmt == F_MTRK || p.fmt == F_FOLLOW || p.fmt == F_SHAPE || p.fmt == F_RVM || p.fmt == F_TMPL || p.fmt == F_WAVE || p.fmt == F_VAENV || p.fmt == F_SUBW || p.fmt == F_ARM || p.fmt == F_ART || p.fmt == F_ARS || p.fmt == F_OCTS || p.fmt == F_SHADE || p.fmt == F_MPRE || p.fmt == F_USB || p.fmt == F_MSYNC)
                g_text(g_ms, x, y + 19, s, T.text);
            else
                g_text(g_mm, x, y + 15, s, T.text);
        }
        f_bar(x, y + 36, 10, kp_pct(&p), hot ? T.acc : T.acc2);
    }
}
static void draw_toast(void)
{
    if (ui.toast && fm1_ms - ui.toast_ms < 1800u) {
        int32_t w = g_text_w(g_fs, ui.toast) + 16;
        g_fill(120 - w / 2, 198, w, 18, T.acc);
        g_text_c(g_fs, 120, 200, ui.toast, T.ink);
    }
}

/* ---- icons for the signal chain, drawn from the parameters */
static void w8_ic_exc(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t i, mid = y + h / 2, dw = 8 + (int32_t)p->ex_decay * (w - 8) / 100;
    uint32_t ph = 0, ph2 = 0;
    if (!p->ex_level) { g_hline(x, mid, w, T.line); return; }
    for (i = 0; i < w && i < dw; i++) {
        int32_t a = (h / 2) * (dw - i) / dw * (int32_t)p->ex_level / 100;
        if (p->ex_type == WV_EX_NOISE) {
            uint32_t r = ((uint32_t)i * 2654435761u + 0x9E37u) >> 20;
            int32_t aa = a * (int32_t)(r % 100u) / 100;
            g_vline(x + i, mid - aa, aa * 2 + 1, c);
        } else if (p->ex_type == WV_EX_CLICK) {
            ph += 0x06000000u + (uint32_t)p->ex_color * 0x00200000u;
            g_px(x + i, mid - (sin_fast(ph) * a >> 15), c);
            if (i < 3) g_vline(x + i, mid - a, a * 2, c);
        } else {
            ph += 0x03000000u + (uint32_t)i * 0x00500000u;
            ph2 += 0x04400000u;
            g_px(x + i, mid - (sin_fast(ph + (uint32_t)sin_fast(ph2) * 90000u) * a >> 15), c);
        }
    }
}
static void w8_ic_body(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t i, mid = y + h / 2, dw = 10 + (int32_t)p->body_decay * (w - 10) / 100;
    uint32_t ph = 0, mp = 0;
    if (p->body_mode == WV_BODY_MODAL) {
        uint32_t k, s = p->body_spread;
        for (k = 0; k < WV_PARTIALS; k++) {
            uint32_t r = s <= 50u ? wv_lerp16(WV_R_HARM[k], WV_R_MEMB[k], s * 2u) : wv_lerp16(WV_R_MEMB[k], WV_R_BAR[k], (s - 50u) * 2u);
            int32_t bx = x + (int32_t)(r - 256u) * (w - 6) / 3200 + 1, bh = (h - 2) * (int32_t)WV_W_MODAL[k] / 32767;
            bh = bh * (256 - (int32_t)p->body_damp * (int32_t)k * 4 / 5) / 256;
            if (bh < 1) bh = 1;
            if (bx < x + w) { g_vline(bx, y + h - bh, bh, c); g_vline(bx + 1, y + h - bh, bh, c); }
        }
        return;
    }
    for (i = 0; i < w && i < dw; i++) {
        int32_t a = (h / 2 - 1) * (dw - i) / dw, v;
        ph += 0x04800000u;
        if (p->body_mode == WV_BODY_FM) {
            mp += 0x04800000u * (uint32_t)WV_FM_RATIO[clampi((int32_t)p->body_spread * 12 / 101, 0, 11)] / 256u;
            v = sin_fast(ph + (uint32_t)sin_fast(mp) * (uint32_t)p->body_fm * 1200u) * a >> 15;
        } else {
            v = sin_fast(ph) * a >> 15;
        }
        g_px(x + i, mid - v, c);
    }
}
static void w8_ic_char(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t i, tau = 3 + (int32_t)p->pe_time * w / 100, py = y + h - 1, last = py - (int32_t)p->pe_amt * (h - 2) / 100;
    g_hline(x, y + h - 1, w, T.line);
    for (i = 1; i < w; i++) {
        int32_t v = (int32_t)p->pe_amt * tau / (tau + i * 2), yy = y + h - 1 - v * (h - 2) / 100;
        g_line(x + i - 1, last, x + i, yy, c);
        last = yy;
    }
    if (p->drive || p->fold) {                                  /* a small clip mark when the stage is driven */
        int32_t k = (int32_t)(p->drive + p->fold) * 6 / 100 + 1;
        g_hline(x + w - 8, y, 7, T.acc2);
        g_hline(x + w - 8, y + 2, k, T.acc2);
    }
}
static void w8_ic_out(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t cx = x + w / 2 + (int32_t)p->pan * (w - 8) / 100, lv = (int32_t)p->level * (h - 2) / 100;
    g_hline(x, y + h - 3, w, T.line);
    g_disc(cx, y + h - 3, 2, c);
    g_vline(x + 2, y + h - 3 - lv, lv, T.acc2);
    g_vline(x + 3, y + h - 3 - lv, lv, T.acc2);
}
static void w8_ic_flt(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t i, last = 0, cut = (int32_t)p->flt_cut * w / 100;
    if (!p->flt_type) { g_hline(x, y + h / 2, w, T.dim); return; }
    for (i = 0; i < w; i++) {
        int32_t o = i - cut, a = o < 0 ? -o : o, v;                      /* distance from the cutoff, in pixels */
        v = p->flt_type == 1u ? (o <= 0 ? h - 4 : h - 4 - o * 2 / 1) : p->flt_type == 2u ? (o >= 0 ? h - 4 : h - 4 + o * 2 / 1) : h - 4 - a * 2 / 1;
        v += a < 3 ? (int32_t)p->flt_res * (3 - a) / 70 : 0;
        v = clampi(v, 0, h - 1);
        if (i) g_line(x + i - 1, y + h - 1 - last, x + i, y + h - 1 - v, c);
        last = v;
    }
}
static void block(int32_t x, int32_t y, uint32_t i, int active, const char *name, const wv_params_t *p)
{
    char n[4];
    uint16_t c = active ? T.acc : T.text;
    panel(x, y, 42, 46, 0);
    if (active) g_box(x, y, 42, 46, 2, T.acc);
    n[0] = '0'; n[1] = (char)('1' + i); n[2] = 0;
    g_text(g_ms, x + 3, y + 2, name, active ? T.acc : T.text);
    g_text_r(g_ms, x + 39, y + 35, n, T.dim);
    switch (i) {
    case 0: w8_ic_exc(x + 4, y + 16, 30, 24, p, c); break;
    case 1: w8_ic_body(x + 4, y + 16, 30, 24, p, c); break;
    case 2: w8_ic_char(x + 4, y + 16, 30, 24, p, c); break;
    case 3: w8_ic_flt(x + 4, y + 16, 30, 24, p, c); break;
    default: w8_ic_out(x + 4, y + 16, 30, 24, p, c); break;
    }
}
static void w8_arrow(int32_t x, int32_t y)
{
    g_hline(x, y, 5, T.dim);
    g_line(x + 3, y - 2, x + 5, y, T.dim);
    g_line(x + 3, y + 2, x + 5, y, T.dim);
}

/* the virtual analog voice's icons: the wave of an oscillator (two cycles) and the shape of its envelope */
static void w8_ic_vawave(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t wave, uint32_t pw, uint16_t c)
{
    int32_t i, last = 0, mid = y + h / 2, yy = 0;
    for (i = 0; i < w; i++) {
        uint32_t ph = (uint32_t)((i * 2 * 65536) / w) << 16;
        yy = mid - va_wave_at(wave, pw, ph) * (h / 2 - 1) / 32768;
        if (i) g_line(x + i - 1, last, x + i, yy, c);
        last = yy;
    }
}
static void w8_ic_vaenv(int32_t x, int32_t y, int32_t w, int32_t h, const wv_params_t *p, uint16_t c)
{
    int32_t base = y + h - 1, top = y + 1, x0 = x, x1, x2, x3, x4, sus;
    x1 = x0 + 2 + (int32_t)p->va_att * 8 / 100;
    sus = p->va_etype == VA_ENV_ADSR ? base - (base - top) * (int32_t)p->va_sus / 100 : p->va_etype == VA_ENV_AD ? base : top;
    x2 = x1 + 2 + (int32_t)p->va_dec * 8 / 100;
    if (p->va_etype == VA_ENV_AR) x2 = x1 + 1;
    x3 = x2 + 6;
    x4 = x3 + 2 + (int32_t)p->va_rel * 8 / 100;
    if (p->va_etype == VA_ENV_AD) { x3 = x2; x4 = x2; }
    if (x4 > x + w - 1) x4 = x + w - 1;
    if (x3 > x4) x3 = x4;
    if (x2 > x3) x2 = x3;
    if (x1 > x2) x1 = x2;
    g_line(x0, base, x1, top, c);
    g_line(x1, top, x2, sus, c);
    if (x3 > x2) g_line(x2, sus, x3, sus, c);
    g_line(x3, sus, x4, base, c);
    if (p->va_loop) { g_text(g_fs, x + w - 7, y, "L", T.dim); }
}

/* ================================================================== SOUND: the voice as a signal path */
/* one stage of the signal path, on a finer grid (3 px): 15 columns by 17 rows. kind: 0 exciter, 1 body, 2 character, 3 filter, 4 out, 5 and 6 the
 * VA oscillators, 7 the VA envelope */
#define SC 15
#define SR 17
#define SM 8                                                     /* the middle row */
static void s_dot(int32_t x0, int32_t y0, int32_t c, int32_t up, int32_t s, uint16_t k) { g_fill(x0 + c * 3, y0 + (SR - 1 - up) * 3, s, s, k); }
static void f_stage(int32_t x0, int32_t y0, uint32_t kind, const wv_params_t *p, int sel)
{
    int32_t c, r, hi[SC], lo[SC], last = SM;                     /* rows filled, counted from the floor: lo..hi */
    uint16_t edge = sel ? T.acc : T.text, fill = sel ? w8_mix8(T.bg, T.acc, 150u) : w8_mix8(T.bg, T.text, 90u);
    int wave = 0;
    for (c = 0; c < SC; c++) { hi[c] = -1; lo[c] = 0; }
    if (sel) for (c = 0; c < SC; c++) for (r = 0; r < SR; r += 2) if (!(c & 1)) s_dot(x0, y0, c, r, 1, T.line);
    switch (kind) {
    case 0: {                                                    /* the strike, around the middle */
        int32_t dw = 2 + (int32_t)p->ex_decay * (SC - 2) / 100;
        for (c = 0; c < SC && p->ex_level; c++) {
            int32_t a = c < dw ? (2 + (int32_t)p->ex_level * (SM - 1) / 100) * (dw - c) / dw : 0;
            if (p->ex_type == WV_EX_NOISE) a = a * (int32_t)(50u + f_hash((uint32_t)c, p->ex_color / 6u, 3u) % 70u) / 100;
            else if (p->ex_type != WV_EX_CLICK) a = c % 3 ? a * 2 / 5 : a;
            else if (c) a = a / 2;
            hi[c] = SM + (a > SM ? SM : a); lo[c] = SM - (a > SM ? SM : a);
        }
        break; }
    case 1:
        if (p->body_mode == WV_BODY_MODAL) {                     /* its five partials, where they are and how strong */
            uint32_t k, s = p->body_spread;
            for (k = 0; k < WV_PARTIALS; k++) {
                int32_t rt = (int32_t)(s <= 50u ? wv_lerp16(WV_R_HARM[k], WV_R_MEMB[k], s * 2u) : wv_lerp16(WV_R_MEMB[k], WV_R_BAR[k], (s - 50u) * 2u)), at = clampi(1 + (rt - 256) * 12 / 2000, 0, SC - 1);
                int32_t bh = (SR - 1) * (int32_t)WV_W_MODAL[k] / 32767 * (256 - (int32_t)p->body_damp * (int32_t)k * 4 / 5) / 256 * (int32_t)p->body_level / 100;
                while (at < SC - 1 && hi[at] >= 0) at++;
                hi[at] = clampi(bh, 1, SR - 1);
            }
        } else for (wave = 1, c = 0; c < SC; c++) {
            int32_t tail = 10 + (int32_t)p->body_decay / 4, a = (2 + (int32_t)p->body_level * (SM - 2) / 100) * (tail - c < 1 ? 1 : tail - c) / tail;
            uint32_t ph = (uint32_t)c * 0x1C000000u, mp = p->body_mode == WV_BODY_FM ? (uint32_t)c * (0x1C000000u / 256u * WV_FM_RATIO[clampi((int32_t)p->body_spread * 12 / 101, 0, 11)]) : 0u;
            hi[c] = SM + (sin_fast(ph + (p->body_mode == WV_BODY_FM ? (uint32_t)sin_fast(mp) * (uint32_t)p->body_fm * 1200u : 0u)) * a + 16384) / 32768;
        }
        break;
    case 2: {                                                    /* the pitch falling into place; drive and fold crowd the top */
        int32_t tau = 2 + (int32_t)p->pe_time * 14 / 100, d = (int32_t)p->drive * SC / 100, f = (int32_t)p->fold * SC / 100;
        for (c = 0; c < SC; c++) hi[c] = (int32_t)p->pe_amt * 12 * tau / (100 * (tau + c * 2));
        for (c = 0; c < d; c++) s_dot(x0, y0, SC - 1 - c, SR - 1, 2, T.acc2);
        for (c = 0; c < f; c++) s_dot(x0, y0, SC - 1 - c, SR - 3, 2, T.acc2);
        break; }
    case 3:
        if (!p->flt_type) { for (c = 0; c < SC; c++) s_dot(x0, y0, c, SM, 2, w8_mix8(T.bg, edge, 90u)); return; }
        for (c = 0; c < SC; c++) {
            int32_t o = c * 100 / (SC - 1) - (int32_t)p->flt_cut, d = p->flt_type == 1u ? (o > 0 ? o : 0) : p->flt_type == 2u ? (o < 0 ? -o : 0) : iabs(o);
            hi[c] = clampi(11 - d * 2 / 5 + (iabs(o) < 9 ? (int32_t)p->flt_res * (9 - iabs(o)) * 5 / 900 : 0), 0, SR - 1);
        }
        break;
    case 4: {                                                    /* level, and where it sits between the sides */
        int32_t pan = clampi(9 + (int32_t)p->pan * 5 / 50, 4, SC - 1);
        for (c = 0; c < 3; c++) hi[c] = (int32_t)p->level * (SR - 1) / 100;
        for (c = 4; c < SC; c++) s_dot(x0, y0, c, 0, 1, T.dim);
        for (r = 0; r < 4; r++) s_dot(x0, y0, pan, r, 2, sel ? T.text : T.acc2);
        break; }
    case 5: case 6:
        for (wave = 1, c = 0; c < SC; c++) hi[c] = SM + (va_wave_at(kind == 5u ? p->va_o1w : p->va_o2w, kind == 5u ? p->va_o1pw : p->va_o2pw, (uint32_t)c * 0x22222222u) * 7) / 32768;
        break;
    default: {                                                   /* the VA envelope */
        int32_t at = (int32_t)p->va_att * 4 / 100, dc = 1 + (int32_t)p->va_dec * 4 / 100, sus = p->va_etype == VA_ENV_ADSR ? (int32_t)p->va_sus * (SR - 3) / 100 : p->va_etype == VA_ENV_AD ? 0 : SR - 2, rl = 2 + (int32_t)p->va_rel * 4 / 100;
        for (c = 0; c < SC; c++) {
            if (c < at) hi[c] = (SR - 2) * (c + 1) / (at + 1);
            else if (c < at + dc) hi[c] = SR - 2 - (SR - 2 - sus) * (c - at) / dc;
            else if (c < SC - rl) hi[c] = sus;
            else hi[c] = sus * (SC - 1 - c) / rl;
        }
        if (p->va_loop) for (r = 0; r < 2; r++) s_dot(x0, y0, SC - 1 - r, SR - 1, 2, T.acc2);
        break; }
    }
    for (c = 0; c < SC; c++) {
        if (wave) {                                              /* a wave: filled to the middle, its line unbroken */
            int32_t a = hi[c], p0 = c ? last : a, m0 = a < p0 ? a + 1 : a, m1 = a > p0 ? a - 1 : a;
            for (r = a < SM ? a : SM; r <= (a > SM ? a : SM); r++) s_dot(x0, y0, c, r, 1, fill);
            if (iabs(a - p0) > 1) { int32_t q0 = a < p0 ? m0 : p0 + 1, q1 = a < p0 ? p0 - 1 : m1; for (r = q0; r <= q1; r++) s_dot(x0, y0, c, r, 2, edge); }
            s_dot(x0, y0, c, a, 2, edge);
            last = a;
        } else for (r = lo[c]; r <= hi[c]; r++) s_dot(x0, y0, c, r, kind == 0u || kind == 4u || r == hi[c] || (kind == 1u) ? 2 : 1, kind == 0u || kind == 1u || kind == 4u || r == hi[c] ? edge : fill);
    }
}
/* the sound as it came out: the first 46 ms of the last hit. Big dots are the wave, small ones how loud it was around it */
#define WC 79                                                    /* the waveform: the stages' own 3-pixel grid, across the whole screen */
#define WM 7
static void pic_scope(int32_t x0, int32_t y0, uint32_t t)
{
    int32_t c, r, n = w8_scope_n[t] == 0xFFu ? 0 : w8_scope_n[t], top = 600, p0 = 0, p1 = 0;
    uint16_t fill = w8_mix8(T.bg, T.acc, 150u), haze = w8_mix8(T.bg, T.text, 100u);
    for (c = 0; c < n; c++) if (w8_scope_env[t][c] > top) top = w8_scope_env[t][c];              /* fitted to the hit: a quiet one is as readable as a loud one */
    for (c = 0; c < WC; c++) {
        int32_t i, a = c * 128 / WC, b = (c + 1) * 128 / WC + 1, mn = 0, mx = 0, en = 0, any = 0;
        for (i = a; i < b && i < 128; i++) if (i < n) {
            int32_t v = w8_scope[t][i], e = w8_scope_env[t][i];
            if (!any || v < mn) mn = v;
            if (!any || v > mx) mx = v;
            if (e > en) en = e;
            any = 1;
        }
        if (!any) { g_fill(x0 + c * 3, y0 + WM * 3, 1, 1, T.dim); continue; }
        mn = clampi((mn * WM * 2 - top) / (top * 2), -WM, WM); mx = clampi((mx * WM * 2 + top) / (top * 2), -WM, WM); en = clampi((en * WM + top / 2) / top, 0, WM);
        if (mn > mx) mn = mx;
        if (c) { if (mn > p1) mn = p1; if (mx < p0) mx = p0; }                                    /* the line is unbroken */
        p0 = mn; p1 = mx;
        for (r = -WM; r <= WM; r++) {
            int on = r >= mn && r <= mx, in = (r > 0 && r < mn) || (r < 0 && r > mx);
            if (on) g_fill(x0 + c * 3, y0 + (WM - r) * 3, 2, 2, T.acc);
            else if (in || iabs(r) <= en) g_fill(x0 + c * 3, y0 + (WM - r) * 3, 1, 1, in ? fill : haze);
        }
    }
}
static void w8_page_sound(void)
{
    static const char *const ND[5] = {"EXC", "BODY", "CHAR", "FILT", "OUT"}, *const NV[5] = {"OSC 1", "OSC 2", "FILT", "ENV", "OUT"};
    static const uint8_t KD[5] = {0, 1, 2, 3, 4}, KV[5] = {5, 6, 3, 7, 4};
    uint32_t sc = ui.sect[PG_SOUND], t = ui.trk, mod, i;
    const wv_params_t *w = &P.kit[t];
    char b[24], *d;
    if (sc >= sect_n(PG_SOUND)) { sc = 0; ui.sect[PG_SOUND] = 0; }
    mod = sc == 0u ? 0u : sc <= 2u ? 1u : sc == 3u ? 2u : sc <= 5u ? 3u : 4u;
    if (w->eng) mod = VA_PANEL[sc];
    header("SOUND", w->eng ? VA_SECT[sc] : SECT_NAME[PG_SOUND][sc]);
    g_fill(0, 22, 240, 12, T.bg);
    g_text(g_fl, 8, 23, trk_name(t), T.text);
    {   /* the pitch this track sounds at: the track's note plus TUNE, as a note name and in Hz */
        int32_t n = clampi((int32_t)(key_note[t] && fm1_ms - key_ms[t] < 4000u ? key_note[t] : aud_base(t)) + (int32_t)w->tune, 0, 127);
        uint32_t tenths = (uint32_t)((((uint64_t)pinc_of(n * 256) * 441000u) + 0x80000000u) >> 32);
        d = g_put(b, "T"); d = g_int(d, (int32_t)t + 1); d = g_put(d, "  ");
        d = note_txt(d, n); d = g_put(d, " "); d = g_int(d, (int32_t)(tenths / 10u)); d = g_put(d, "."); d = g_int(d, (int32_t)(tenths % 10u)); g_put(d, "HZ");
        g_text_r(g_ms, 232, 33, b, T.dim);
    }
    for (i = 0; i < 5u; i++) {                                   /* the signal path: one field, five stages */
        f_stage(2 + (int32_t)i * 48, 50, w->eng ? KV[i] : KD[i], w, i == mod);
        g_text_c(g_ms, 24 + (int32_t)i * 48, 104, w->eng ? NV[i] : ND[i], i == mod ? T.acc : T.dim);
    }
    pic_scope(2, 121, t);
    knob_row(PG_SOUND, sc, 172);
    footer(w->eng ? "KEYS PLAY  PRESET NEW" : "KEYS PLAY  PRESET NEW SOUND", PG_SOUND);
}

/* ================================================================== HOME */
/* the sixteen patterns, each a small picture of itself: its eight tracks down, sixteen steps across */
static void home_patterns(void)
{
    uint32_t n, t, s, bars = pat_bars(&PAT);
    char b[40], *d;
    for (n = 0; n < NPAT; n++) {
        const ws_pattern_t *p = &BANK[n];
        int32_t x = 3 + (int32_t)(n % 8u) * 30, y = 28 + (int32_t)(n / 8u) * 62;
        int cur = n == P.cur_pat, next = n == pat_req;
        uint16_t on = cur ? T.acc : next ? T.acc2 : T.dim;
        d = g_put(b, "P"); g_int(d, (int32_t)n + 1);
        g_text(g_ms, x, y, b, cur ? T.acc : next ? T.acc2 : pat_used(p) ? T.text : T.dim);
        for (t = 0; t < NT; t++) for (s = 0; s < 8u; s++) {
            const ws_track_t *k = &p->t[t];
            int hit = (s * 2u < k->len && k->step[s * 2u].vel) || (s * 2u + 1u < k->len && k->step[s * 2u + 1u].vel);
            g_fill(x + (int32_t)s * 3, y + 14 + (int32_t)t * 5, hit ? 2 : 1, hit ? 3 : 1, hit ? on : T.line);
        }
        if (cur || (next && fm1_ms & 256u)) g_fill(x, y + 55, 23, 2, cur ? T.acc : T.acc2);
    }
    d = g_put(b, "P"); d = g_int(d, (int32_t)P.cur_pat + 1); d = g_put(d, "  "); d = g_int(d, (int32_t)bars); d = g_put(d, bars > 1u ? " BARS" : " BAR");
    if (pat_req < NPAT) { d = g_put(d, "   P"); d = g_int(d, (int32_t)pat_req + 1); g_put(d, " ON THE NEXT BAR"); }
    g_text(g_ms, 8, 155, b, pat_req < NPAT ? T.acc2 : T.text);
}
static uint32_t song_len(void) { uint32_t n = 0; while (n < SONG_ROWS && SROW(n)[0]) n++; return n; }
static void home_song(void)
{
    uint32_t i, n = song_len(), bars = 0;
    char b[40], *d;
    uint32_t pg0 = ui.song_cur >= 32u ? 32u : 0u;                /* 64 rows: the half the row in hand is in */
    for (i = 0; i < n; i++) bars += pat_bars(&BANK[(SROW(i)[0] - 1u) % NPAT]) * SROW(i)[1];
    for (i = pg0; i < pg0 + 32u; i++) {
        int32_t x = 4 + (int32_t)((i - pg0) / 8u) * 60, y = 27 + (int32_t)((i - pg0) % 8u) * 15;
        int cur = i == ui.song_cur, now = rq.run && P.song_on && i == song_row;
        if (cur) { g_fill(x - 3, y - 1, 56, 14, T.panel); g_box(x - 3, y - 1, 56, 14, 1, T.acc); }
        if (now) g_fill(x, y + 2, 4, 8, T.acc2);
        if (i < n) { d = g_put(b, "P"); d = g_int(d, SROW(i)[0]); if (SROW(i)[1] > 1u) { d = g_put(d, "x"); g_int(d, SROW(i)[1]); } }
        else g_put(b, i == n ? "END" : "-");
        g_text(g_ms, x + 6, y + 1, b, now ? T.acc2 : cur ? T.acc : i < n ? T.text : i == n ? T.dim : T.line);
    }
    if (n) { d = g_int(b, (int32_t)bars); d = g_put(d, " BARS, "); d = g_int(d, (int32_t)((bars * 240u + bpm_now() / 2u) / bpm_now())); g_put(d, " SECONDS"); } else g_put(b, "PRESS BOTTOM KEYS: THEIR PATTERNS");
    g_text(g_ms, 8, 155, b, T.dim);
    g_text_r(g_ms, 232, 155, n ? (P.song_on == 1u ? "SONG: ENDS" : P.song_on ? "SONG: LOOPS" : "SONG OFF") : "", P.song_on ? T.acc : T.dim);
}
static void home_mutate(void)                                    /* the list SEL SEL runs */
{
    uint32_t i;
    char b[16], *d;
    for (i = 1; i < 8u; i++) {
        int32_t y = 30 + (int32_t)(i - 1u) * 17;
        int on = i == P.gen_what;
        if (on) { f_dot(8, y + 6, 0, 0, 255, T.acc); f_dot(8, y + 6, 1, 0, 130, T.acc); }
        g_text(g_fs, 24, y, ACT_NAME[i], on ? T.acc : T.text);
        if (i == 3u || i == 4u || i == 6u) { d = g_int(b, AMT_PCT[P.gen_amt & 3u]); g_put(d, "%"); g_text_r(g_ms, 232, y + 2, b, on ? T.acc : T.dim); }
    }
    g_text(g_ms, 8, 155, P.gen_what == 6u ? "A COPY IN THE NEXT EMPTY PATTERN" : "SEL+HOME: UNDO", T.dim);
}
static void page_home(void)
{
    uint32_t sc = ui.sect[PG_HOME], t;
    char b[24], *d;
    header("HOME", SECT_NAME[PG_HOME][sc]);
    if (sc == 0u) {
        for (t = 0; t < NT; t++) {
            int32_t x = 8 + (int32_t)t * 28, my, mh = 84, lv;
            const ws_track_t *k = &PAT.t[t];
            int sel = t == ui.trk, hit = fm1_ms - fire_ms[t] < 110u;
            int32_t m = meter[t];
            meter[t] = 0;
            ui.mdisp[t] = (uint16_t)(m > (int32_t)ui.mdisp[t] ? (uint32_t)m : ui.mdisp[t] - ui.mdisp[t] / 6u);
            if (sel) { g_fill(x, 26, 26, 144, T.panel); g_box(x, 26, 26, 144, 1, T.acc); }
            g_text(g_fs, x + 4, 29, trk_tag(t), sel ? T.acc : (k->mute ? T.dim : T.text));
            my = 50;
            lv = clampi((int32_t)ui.mdisp[t] * 17 / 24000, 0, 17);
            {   /* seventeen rows of dots: the loud end in the second colour, the last row red */
                int32_t r, q;
                for (r = 0; r < 17; r++) for (q = 0; q < 3; q++)
                    f_dot(x + 6, my, q, 16 - r, r < lv ? 130 + r * 7 : 0, k->mute ? T.dim : r == 16 ? T.red : r > 11 ? T.acc2 : T.acc);
            }
            g_hline(x + 3, my + mh - (int32_t)P.kit[t].level * mh / 100, 20, T.text);          /* the level setting */
            g_fill(x + 8, 138, 10, 4, hit ? T.acc : T.line);
            if (k->mute) g_text(g_ms, x + 8, 146, "M", T.red);
            else if (k->solo) g_text(g_ms, x + 8, 146, "S", T.acc);
            g_hline(x + 4, 162, 18, T.line);
            g_disc(x + 13 + (int32_t)P.kit[t].pan * 9 / 50, 162, 2, sel ? T.acc : T.dim);
        }
    } else if (sc == HM_MUT) home_mutate();
    else {
        int32_t pk = clampi((int32_t)m_peak * 224 / 65535, 0, 224), gr = clampi((int32_t)m_gr * 224 / 16384, 0, 224);
        m_peak = m_peak > 2000 ? m_peak - 2000 : 0;
        g_int(b, (int32_t)bpm_now());
        g_text(g_fx, 8, 26, b, T.text);
        g_text(g_fs, 8 + g_text_w(g_fx, b) + 6, 62, rq.ext ? "SYNC" : "BPM", rq.ext ? T.acc : T.dim);
        d = g_put(b, ROOT_NAME[P.root % 12u]);
        d = g_put(d, " ");
        g_put(d, SCALE_NAME[P.scale % WG_SCALES]);
        g_text(g_ms, 8, 96, b, T.text);
        g_text_r(g_ms, 232, 96, TMPL_LONG[P.tmpl % TP_N], T.dim);
        d = g_put(b, P.song_on == 1u ? "SONG ENDS, ROW " : P.song_on ? "SONG LOOPS, ROW " : "SONG OFF"); if (P.song_on) g_int(d, (int32_t)song_row + 1);
        g_text(g_ms, 8, 110, b, P.song_on ? T.acc : T.dim);
        g_text(g_ms, 8, 128, "OUT", T.dim);
        { int32_t q, r; for (q = 0; q < 40; q++) for (r = 0; r < 2; r++) f_dot(34, 127, q, r, q < pk * 40 / 224 ? 200 : 0, q > 36 ? T.red : q > 28 ? T.acc2 : T.acc); }
        g_text(g_ms, 8, 142, "GR", T.dim);
        { int32_t q, r; for (q = 0; q < 40; q++) for (r = 0; r < 2; r++) f_dot(34, 141, q, r, q < gr * 40 / 224 ? 200 : 0, T.acc2); }
        {   /* the audio interrupt's load: the time of its last block against the 2.9 ms it has */
            static uint32_t dsp_pk, dsp_pk_ms;
            uint32_t now = eng_us_last * 100u / 2901u;
            if (now >= dsp_pk || fm1_ms - dsp_pk_ms > 3000u) { dsp_pk = now; dsp_pk_ms = fm1_ms; }
            d = g_put(b, "DSP ");
            d = g_int(d, (int32_t)now);
            d = g_put(d, "%  PEAK ");
            d = g_int(d, (int32_t)dsp_pk);
            g_put(d, "%");
            g_text(g_ms, 8, 156, b, dsp_pk > 85u ? T.red : T.dim);
            {   /* what USB costs: its share of the last second; and which way it goes */
                static uint32_t u_ms, u_pct, u_tk0;
                if (fm1_ms - u_ms >= 1000u) { uint32_t tk = usb_tk; u_pct = (tk - u_tk0) / (FM1_TICKS_PER_US * 10000u); u_tk0 = tk; u_ms = fm1_ms; }
                d = g_put(b, S.usb8 ? "USB 1-8 " : "USB ST "); d = g_int(d, (int32_t)u_pct); g_put(d, "%");
                g_text_r(g_ms, 232, 110, b, T.dim);
            }
            if (rq.shed) { d = g_put(b, "TAILS -"); g_int(d, (int32_t)(rq.shed + 2u)); g_text_r(g_ms, 232, 156, b, T.red); }       /* how many voices fewer than the 20 may ring */
        }
    }
    knob_row(PG_HOME, sc, 172);
    footer(sc == HM_MUT ? "SEL x2: DO IT" : sc == HM_MIX ? "BTM PLAY TOP MUTE x2 SOLO" : "SELECT: NEXT PAGE", PG_HOME);
}

/* ================================================================== SEQ: the steps, and every track's length */
static void page_seq(void)
{
    uint32_t sc = ui.sect[PG_SEQ], t = ui.trk, s, len, npg, pg0;
    const ws_track_t *tk = &PAT.t[t];
    if (sc >= sect_n(PG_SEQ)) { sc = 0; ui.sect[PG_SEQ] = 0; }
    char b[40], *d;
    const ws_step_t *st = w8_cur_step();
    int32_t y0 = 43;
    header("SEQ", SECT_NAME[PG_SEQ][sc]);
    g_fill(0, 22, 240, 12, T.bg);
    g_text(g_fm, 8, 23, trk_name(t), T.text);
    d = g_int(b, tk->len);
    d = g_put(d, "@");
    g_put(d, WS_DIV_NAME[tk->div % WS_DIVS]);
    g_text_r(g_ms, 232, 28, b, T.dim);
    len = tk->len ? tk->len : 1u;
    npg = (len + 15u) / 16u;
    pg0 = ui.spage * 16u;
    /* sixteen steps a page, each 5 dots wide. Height is the velocity, dot size the chance; a condition thins every other dot out, a ratchet cuts the
     * step into its hits, a note shows as the bright row, a chord as three. The line under a step: orange the cursor, white the one playing. */
    for (s = pg0; s < pg0 + 16u && s < len; s++) {
        uint32_t o = s - pg0;
        int32_t x = 1 + (int32_t)(o % 8u) * 30, y = y0 + (int32_t)(o / 8u) * 40, c, r, h, nr, rat;
        const ws_step_t *e = &tk->step[s & 63u];
        int on = e->vel != 0u, cur = s == ui.cur, now = rq.run && s == step_now(t), beat = (s % 4u) == 0u;
        h = on ? 1 + (int32_t)e->vel * 5 / 127 : 0;
        rat = (int32_t)(e->ratchet & 15u) > 1 ? (int32_t)(e->ratchet & 15u) : 1;
        nr = on && t >= 4u ? 5 - (int32_t)((e->note + 12u - P.root) % 12u) * 5 / 11 : -1;
        for (c = 0; c < 5; c++) {
            int32_t hit = c * rat / 5, sh = (e->ratchet >> 4) & 3u, hh = h;
            if (rat > 1 && sh == WS_RATCH_DECAY) hh = 1 + (h - 1) * (rat - hit) / rat; else if (rat > 1 && sh == WS_RATCH_RISE) hh = 1 + (h - 1) * (hit + 1) / rat;
            for (r = 0; r < 6; r++) {
                int in = 5 - r < hh;
                int32_t en = in ? 70 + e->prob * 185 / 100 : beat ? 56 : 0;
                uint16_t k = in ? (sc == 3u ? (step_locks(t, s) ? T.acc3 : T.dim) : rat > 1 && (hit & 1) ? T.acc2 : T.acc) : T.line;
                if (in && e->cond && ((c + r) & 1)) en = 20;
                if (sc == 3u && in) en = step_locks(t, s) ? 255 : 100;                  /* LOCKS: the steps that have some, in the third colour; the others step back */
                else if (r == nr) { en = in ? 255 : 130; k = T.text; }
                f_dot(x + (in ? e->micro / 17 : 0), y, c, r, en, k);
            }
            if (cur || now) f_dot(x, y, c, 6, 255, now && (!cur || c == 2) ? T.text : ui.held_key != 0xFFu ? T.acc : T.acc2);
        }
        if (on && trk_chord(t) && e->flags >> WS_F_CHORD_SHIFT) for (c = 1; c < 4; c++) { f_dot(x, y, c, nr > 2 ? nr - 2 : nr + 2, 255, T.text); if (c == 2) f_dot(x, y, c, nr > 2 ? nr - 1 : nr + 1, 20, T.bg); }
        if (step_locks(t, s)) { f_dot(x, y, 4, 0, 255, T.red); f_dot(x, y, 3, 0, 130, T.red); }
    }
    {   /* the track's pages of sixteen: the one in view lit, where it plays white */
        uint32_t p, q;
        for (p = 0; p < npg; p++) for (q = 0; q < 11u; q++) {
            int play = rq.run && step_now(t) / 16u == p && (step_now(t) % 16u) * 11u / 16u == q;
            if (p * 16u + q * 16u / 11u < len) f_dot(1 + (int32_t)p * 60, 123, (int32_t)q, 0, play ? 255 : p == ui.spage ? 130 : 60, play ? T.text : p == ui.spage ? T.acc : T.dim);
        }
    }
    {   /* the inspector: the step under the cursor */
        int32_t y = 132;
        d = g_put(b, "STEP ");
        d = g_int(d, (int32_t)ui.cur + 1);
        d = g_put(d, "  ");
        if (st->vel) note_txt(d, st->note); else g_put(d, "--");
        g_text(g_ms, 8, y, b, st->vel ? T.text : T.dim);
        if (sc == 3u) {                                          /* LOCKS */
            uint32_t q, n = 0;
            const ws_lock_t *l = step_locks(t, ui.cur);
            if (l) for (q = 0; q < WS_NLOCK; q++) n += l->p[q] != 0;
            if (n) { d = g_int(b, (int32_t)n); g_put(d, n == 1u ? " LOCK ON THIS STEP" : " LOCKS ON THIS STEP"); g_text(g_ms, 8, y + 12, b, T.acc3); g_text(g_ms, 8, y + 24, "SEL + ITS KNOB REMOVES ONE", T.dim); }
            else { g_text(g_ms, 8, y + 12, "NO LOCKS ON THIS STEP", T.dim); g_text(g_ms, 8, y + 24, "REC + PLAY, TURN A SOUND OR FX KNOB", T.dim); }
        } else {
        d = g_put(b, "VEL ");
        d = g_int(d, st->vel);
        d = g_put(d, " CH ");
        d = g_int(d, st->prob);
        d = g_put(d, "% ");
        g_put(d, WS_COND_NAME[st->cond % WS_C_N]);
        g_text(g_ms, 8, y + 12, b, T.dim);
        d = g_put(b, "RAT ");
        d = g_int(d, (st->ratchet & 15u) ? (int32_t)(st->ratchet & 15u) : 1);
        d = g_put(d, " MIC ");
        d = g_int(d, st->micro);
        if (P.kit[t].eng) { d = g_put(d, " LEN "); d = g_int(d, st->gate ? st->gate : 50); g_put(d, "%"); }
        g_text(g_ms, 8, y + 24, b, T.dim);
        }
        if (ui.held_key != 0xFFu) g_text_r(g_ms, 232, y, "EDITING", T.acc);
    }
    knob_row(PG_SEQ, sc, 172);
    footer(sc == 3u ? "SEL x2 CLEARS  PRESET: NEXT" : "HOLD STEP + KNOB  OCT PAGES", PG_SEQ);
}

/* ================================================================== GENERATE: the eight controls, and what SEL does */
/* the arpeggio as it will play: its notes from left to right, an octave's worth of rows, the one that sounds now in white */
static void page_arp(void)
{
    uint32_t i, j, c = ar_cur, n = ar_set[c].n, mode = P.arp_mode ? P.arp_mode : AR_UP, span, live = P.arp_mode && n;
    uint8_t demo[3], keys[AR_KEYS];
    int32_t lo = 127, hi = 0, w, base = (int32_t)aud_base(ui.trk);
    char b[48], *d;
    if (ui.sect[PG_ARP] != AP_ARP) {
        header("ARP", SECT_NAME[PG_ARP][ui.sect[PG_ARP]]);
        g_fill(0, 22, 240, 12, T.bg);
        if (ui.sect[PG_ARP] == AP_PAT) home_patterns(); else home_song();
        knob_row(PG_ARP, ui.sect[PG_ARP], 172);
        footer(ui.sect[PG_ARP] == AP_PAT ? "BTM KEYS PICK  A+B COPIES" : "BTM KEYS ADD  SEL x2: OUT", PG_ARP);
        return;
    }
    header("ARP", AR_NAME[P.arp_mode % AR_N]);
    g_fill(0, 22, 240, 12, T.bg);
    demo[0] = (uint8_t)base; demo[1] = (uint8_t)(base + 3); demo[2] = (uint8_t)(base + 7);
    if (!n) n = 3;
    for (i = 0; i < n; i++) keys[i] = ar_set[c].n ? ar_set[c].note[i] : demo[i];
    span = arp_span(n, mode);
    ar_oct = live ? ar_oct : P.arp_oct;
    span = arp_span(n, mode);
    for (i = 0; i < span; i++) { int32_t x = arp_note(keys, n, mode, i); if (x < lo) lo = x; if (x > hi) hi = x; }
    if (hi - lo < 12) hi = lo + 12;
    for (i = 0; i < span; i++) {
        int32_t x = arp_note(keys, n, mode, i), y = 30 - (x - lo) * 28 / (hi - lo), q, at = (int32_t)(i * 78u / span);
        w = (int32_t)((i + 1u) * 78u / span) - at;
        int now = live && i == ar_at;
        for (j = (uint32_t)y + 1u; j < 33u; j++) g_fill(3 + at * 3, 28 + (int32_t)j * 3, 1, 1, now ? T.text : live ? T.acc : T.line);
        for (q = 0; q < (w > 1 ? w - 1 : 1); q++) { g_fill(3 + (at + q) * 3, 28 + y * 3, 2, 2, now ? T.text : live ? T.acc : T.dim); if (mode == AR_RANDOM) g_fill(3 + (at + q) * 3, 28 + y * 3 + 6, 2, 2, T.line); }
    }
    g_text(g_fm, 8, 132, trk_name(ui.trk), T.text);
    d = b; *d = 0;
    for (i = 0; i < ar_set[c].n && i < 6u; i++) { d = note_txt(d, ar_set[c].note[i]); d = g_put(d, " "); }
    g_text_r(g_ms, 232, 138, ar_set[c].n ? b : P.arp_mode ? "HOLD SOME KEYS" : "TURN MODE, THEN HOLD KEYS", ar_set[c].n ? T.acc : T.dim);
    d = g_put(b, "HOLD "); d = g_put(d, P.arp_hold ? "ON" : "OFF");
    if (P.arp_scale) { d = g_put(d, "   KEY "); d = g_put(d, ROOT_NAME[P.root % 12u]); d = g_put(d, " "); g_put(d, SCALE_NAME[(P.arp_scale - 1u) % WG_SCALES]); }
    g_text(g_ms, 8, 155, b, P.arp_hold ? T.acc : T.dim);
    knob_row(PG_ARP, AP_ARP, 172);
    footer("PRESET: HOLD  REC WRITES IT", PG_ARP);
}

/* ================================================================== FX: vector graphics and control dials */
static void w8_arc_pt(int32_t cx, int32_t cy, int32_t r, int32_t deg, int32_t *x, int32_t *y)   /* 0..270 degrees clockwise from bottom-left */
{
    uint32_t ph = (uint32_t)((225 - deg + 360) % 360) * 11930465u;
    *x = cx + (sin_fast(ph + 0x40000000u) * r >> 15);
    *y = cy - (sin_fast(ph) * r >> 15);
}
/* a knob as a ring of thirteen dots with its value in the middle */
static void f_dial(int32_t cx, int32_t cy, int32_t pct, uint16_t col, const char *val)
{
    int32_t i, x, y, on = (clampi(pct, 0, 100) * 12 + 50) / 100;
    for (i = 0; i < 13; i++) {
        w8_arc_pt(cx, cy, 22, i * 270 / 12, &x, &y);
        if (i == on) g_fill(x - 2, y - 2, 5, 5, T.text);
        else if (i < on) g_fill(x - 1, y - 1, 3, 3, col);
        else g_fill(x, y, 1, 1, T.dim);
    }
    g_text_c(g_ms, cx, cy - 6, val, T.text);
}
/* what comes back from an effect: ten rows from dry to wet */
static void f_ladder(int32_t cx, int32_t y, int32_t pct, uint16_t col)
{
    int32_t r, k;
    for (r = 0; r < 10; r++) for (k = 0; k < 6; k++) f_dot(cx - 14, y, k, 9 - r, pct > r * 10 ? 70 + r * 18 : 0, col);
}
static void w8_dial(int32_t cx, int32_t cy, int32_t r, int32_t pct, uint16_t col)
{
    int32_t d, x0, y0, x1, y1, end = clampi(pct, 0, 100) * 270 / 100;
    for (d = 0; d < 270; d += 6) {
        int32_t e = d + 6 > 270 ? 270 : d + 6;
        uint16_t c = d < end ? col : T.line;
        w8_arc_pt(cx, cy, r, d, &x0, &y0); w8_arc_pt(cx, cy, r, e, &x1, &y1); g_line(x0, y0, x1, y1, c);
        w8_arc_pt(cx, cy, r - 1, d, &x0, &y0); w8_arc_pt(cx, cy, r - 1, e, &x1, &y1); g_line(x0, y0, x1, y1, c);
    }
    for (d = 0; d <= 4; d++) {                                   /* the scale: 0 25 50 75 100 */
        w8_arc_pt(cx, cy, r + 3, d * 67 + d / 4, &x0, &y0); w8_arc_pt(cx, cy, r + 6, d * 67 + d / 4, &x1, &y1); g_line(x0, y0, x1, y1, T.dim);
    }
    w8_arc_pt(cx, cy, r - 5, end, &x1, &y1);
    g_line(cx, cy, x1, y1, T.text);
    g_disc(cx, cy, 2, T.text);
}
static void w8_dial_row(uint32_t pg, uint32_t sect)
{
    uint32_t k;
    char b[24];
    for (k = 0; k < 4u; k++) {
        kp_t p = knob(pg, sect, k);
        int32_t cx = 36 + (int32_t)k * 56;
        int hot = ui.hot == (int8_t)k;
        if (p.fmt == F_NONE) continue;
        g_text_c(g_ms, cx, 124, p.name, hot ? T.acc : T.dim);
        w8_dial(cx, 165, 20, kp_pct(&p), hot ? T.acc : T.acc2);
        g_text_c(g_ms, cx, 195, kp_text(&p, b), T.text);
    }
}
static int32_t w8_comp_curve(int32_t in)                            /* input 0..100 -> output 0..100 (the compressor, its make-up, the limiter) */
{
    uint32_t thr = mc_thr_of(P.comp), o = mc_out((uint32_t)in * 328u, thr);
    int32_t mk = 0;
    int32_t out;
    if (P.comp) { uint32_t f = mc_out(32767u, thr); mk = f ? (int32_t)(29000u * 256u / f) - 256 : 0; if (mk < 0) mk = 0; if (mk > 768) mk = 768; }
    out = (int32_t)((o + (o * (uint32_t)mk >> 8)) * 100u / 32768u);
    if (P.limit && out > 92) out = 92 + (out - 92) / 4;
    return clampi(out, 0, 100);
}
/* the modes of an effect, all in view, the one in use lit: PRESET moves along them */
static void w8_modes(const char *const *nm, uint32_t n, uint32_t on)
{
    uint32_t i;
    int32_t w = 224 / (int32_t)n;
    for (i = 0; i < n; i++) {
        int32_t x = 8 + (int32_t)i * w;
        g_fill(x, 25, w - 2, 14, i == on ? T.acc : T.panel);
        g_text_c(g_ms, x + w / 2 - 1, 27, nm[i], i == on ? T.ink : T.dim);
    }
}
/* how far the sound of the track in view has travelled since its last hit, in 24ths of a beat (the sweep in the pictures); 999: long ago */
static int32_t f_since(void)
{
    uint32_t ms = fm1_ms - fire_ms[ui.trk];
    return fire_ms[ui.trk] && ms < 4000u ? (int32_t)(ms * bpm_now() / 2500u) : 999;
}
/* DELAY: two beats, one column to each 24th, so every echo stands exactly where it is heard. The left side is above the middle, the right below.
 * Height is what is left of the sound, TONE takes the top off each repeat, and the sweep is the last hit of the track in view going through. */
static void pic_delay(int32_t x0, int32_t y0)
{
    int32_t lv[2][FCOLS], col, row, k, s, dt = DT_T[fxv[FX_DTIME] & 7u], now = f_since(), m = P.dly_mode;
    for (col = 0; col < FCOLS; col++) lv[0][col] = lv[1][col] = 0;
    for (s = 0; s < 2; s++) {
        int32_t e = 256, step4 = m == DM_DUAL && s ? dt * 3 : dt * 4;                /* in quarters of a column */
        for (k = 1; k < 24; k++) {
            int32_t at = k * step4 / 4;
            if (at >= FCOLS || e < 10) break;
            if (m != DM_PING || (k & 1) == (s == 0)) {
                if (m == DM_TAPE) {                              /* the tape smears: each pass is a little wider */
                    int32_t w = k > 3 ? 2 : k > 1 ? 1 : 0, j;
                    for (j = -w; j <= w; j++) if (at + j > 0 && at + j < FCOLS) { int32_t q = e * (w + 1 - iabs(j)) / (w + 1); if (q > lv[s][at + j]) lv[s][at + j] = q; }
                } else if (e > lv[s][at]) lv[s][at] = e;
            }
            e = e * (fxv[FX_DFB] * 2 + 20) / 220;
        }
        for (col = FCOLS - 1; col > 1; col--) { int32_t q = lv[s][col - 1] * 3 / 5; if (lv[s][col] < q && lv[s][col - 1] > 24) lv[s][col] = q; }        /* a strike has a body: the next column rings on */
    }
    for (col = 0; col < FCOLS; col++) {
        int lit = col <= now && now - col < 5;
        for (row = 0; row < 7; row++) for (s = 0; s < 2; s++) {
            int32_t rr = s ? 8 + row : 6 - row, e = 0, sh = 0;
            uint16_t c = s ? T.acc2 : T.acc;
            if (m == DM_TAPE) c = T.acc;
            if (col == 0) { e = row < 6 ? 255 - row * 12 : 0; c = T.text; }                                /* the hit itself */
            else if (lv[s][col]) {
                int32_t h = 1 + lv[s][col] * 7 / 256, cut = (100 - fxv[FX_DTONE]) * col / 70 / 10;       /* the treble goes first */
                h -= cut; if (h < 1) h = 1;
                e = row < h ? 60 + lv[s][col] * 3 / 4 - row * 14 : 0;
                e = e * (40 + fxv[FX_DRET]) / 110;
                if (row < h && e < 58) e = 58;
            }
            if (lit && e) { c = T.text; e += 60; }
            if (m == DM_TAPE && col && e > 55) sh = sin_fast((uint32_t)col * 0x0A000000u + tp_wow) * 2 >> 15;        /* it drifts with the real tape */
            f_dot(x0, y0 + sh, col, rr, e > 255 ? 255 : e, c);
        }
        f_dot(x0, y0, col, 7, col % 24 == 0 ? 200 : col % 6 == 0 ? 90 : 0, col <= now && now < 60 && col >= now - 1 ? T.text : T.dim);      /* beats and sixteenths */
    }
}
/* REVERB: the decay from left to right, as scattered as the sound is. SIZE is how long, DAMP makes the late part small and dark, WIDTH how far
 * it leaves the middle. The grain moves only while something is ringing. */
static void pic_reverb(int32_t x0, int32_t y0)
{
    static const uint8_t EARLY[6] = {2, 5, 7, 11, 13, 17};
    int32_t col, row, m = P.rev_mode, sz = fxv[FX_RSIZE], tau = m == 1 ? 4 + sz / 7 : m == 2 ? 7 + sz / 4 : 8 + sz / 3, wid = 2 + fxv[FX_RWID] * 6 / 100, now = f_since();
    int32_t ring = iabs(rv_ol) + iabs(rv_or);
    uint32_t seed = ring > 60 ? fm1_ms / 90u : 7u;
    for (col = 0; col < FCOLS; col++) for (row = 0; row < 15; row++) {
        int32_t q = m == 4 ? 2 : 1, cc = col / q * q, r2 = row / q * q, off = iabs(r2 - 7 + (q - 1)), e, env;
        uint32_t h = f_hash((uint32_t)cc, (uint32_t)r2, seed) & 255u;
        uint16_t c = T.acc3;
        env = 255 * tau / (tau + cc * cc / (tau > 12 ? 12 : tau) + cc / 2);
        if (m == 0 || m == 4) env = cc < 5 ? env * (cc + 2) / 7 : env;                                     /* a hall takes a moment to fill */
        if (m == 1) { uint32_t j; int hit = 0; for (j = 0; j < 6u; j++) hit |= cc == EARLY[j]; if (cc < 18 && !hit) env /= 4; }    /* a room: the first walls, one by one */
        if (off > wid) env = off - wid > 2 ? 0 : env / (2 + off - wid);
        e = env * (int32_t)(90u + h) / 255;
        if (m != 2 && h < 70u) e /= 4;                                                                    /* gaps; a plate has none */
        e -= e * fxv[FX_RDAMP] * cc / 4800;
        if (m == 4) e = e > 170 ? 255 : e > 90 ? 130 : e > 40 ? 70 : 0;
        if (e > 55 && cc > 10 + (100 - fxv[FX_RDAMP]) / 3) c = w8_mix8(T.acc3, T.line, 120u);             /* damped: dark */
        if (col == 0) { e = off < 6 ? 255 - off * 12 : 0; c = T.text; }
        else if (e > 30 && col <= now * 2 && now * 2 - col < 3) { c = T.text; e += 50; }
        f_dot(x0, y0, col, row, clampi(e, 0, 255), c);
    }
}
static void page_fx(void)
{
    uint32_t sc = ui.sect[PG_FX], i;
    char b[32], *d;
    d = g_put(b, SECT_NAME[PG_FX][sc]);
    if (sc < 2u) { d = g_put(d, "  T"); g_int(d, (int32_t)ui.trk + 1); }                        /* ALGO changes the track here too: say which */
    header("FX", b);
    g_fill(0, 22, 240, 12, T.bg);
    if (sc < 2u) {
        if (sc == 0u) w8_modes(DM_NAME, DM_N, P.dly_mode % DM_N); else { for (i = 0; i < RV_UI - 1u && RV_PICK[i] != P.rev_mode; i++) { } w8_modes(RV_UI_NAME, RV_UI, i); }
        for (i = 0; i < NT; i++) {                               /* who feeds it: each track's send, the one in view lit */
            int32_t x = 9 + (int32_t)i * 28, v = (int32_t)(sc ? P.kit[i].send_b : P.kit[i].send_a);
            g_text(g_ms, x, 122, trk_tag(i), i == ui.trk ? T.acc : v ? T.text : T.line);
            g_fill(x + 14, 132 - v * 9 / 100, 7, v * 9 / 100 + 1, i == ui.trk ? T.acc : v ? T.acc2 : T.line);
        }
    }
    if (sc == 0u) pic_delay(1, 43);
    else if (sc == 1u) {
        pic_reverb(1, 43);
    } else if (sc == 2u || sc == 3u) {                           /* the master EQ: the four bands summed, the pair in view bright */
        int32_t x, b, row;
        for (x = 0; x < FCOLS; x++) {                               /* a column to each tenth of a decade or so: what the four bands add or take there */
            int32_t idx = x * 255 / (FCOLS - 1), db = 0, yy, mine = 0;
            for (b = 0; b < 4; b++) {
                int32_t c = eq_idx((uint32_t)b), g = P.eq_g[b], dx = idx - c;
                if (b / 2 == (int32_t)sc - 2 && iabs(dx) <= 2) mine = 1;             /* a band on this page stands here */
                if (b == 0) { int32_t t = clampi(dx, -30, 30); db += g * (30 - t) * 8 / 60; }
                else if (b == 3) { int32_t t = clampi(dx, -30, 30); db += g * (30 + t) * 8 / 60; }
                else db += g * 8 * 324 / (324 + dx * dx);
            }
            yy = clampi(db, -160, 160) * 8 / 120;                /* rows, up is louder; db is in eighths */
            for (row = -8; row <= 8; row++) {
                int in = yy > 0 ? row > 0 && row <= yy : row < 0 && row >= yy;
                f_dot(1, 73, x, -row, in ? (row == yy ? 255 : 110) : row == 0 || mine ? 80 : 0, mine ? T.text : in ? (yy > 0 ? T.acc : T.acc3) : T.dim);
            }
        }
    } else if (sc >= 4u) {                                       /* the compressor: each column is a level coming in, its height the level going out; the hollow part on top is what it takes away. White: where the sound is now */
        int32_t col, row, in = clampi((int32_t)m_peak * FCOLS / 32768, 0, FCOLS - 1), gr = clampi((int32_t)m_gr * 17 / 12000, 0, 17);
        for (col = 0; col < FCOLS; col++) {
            int32_t lin = (col + 1) * 17 / FCOLS, o = w8_comp_curve((col + 1) * 100 / FCOLS) * 17 / 100, mix = col >= FCOLS - 3;
            for (row = 0; row < 17; row++) {
                int32_t lv = 17 - row, e = lv <= o ? (lv == o ? 255 : 110) : lv <= lin ? 60 : 0;
                uint16_t k = lv <= o ? T.acc : T.acc2;
                if (col == in && e) { k = T.text; e = e < 130 ? 130 : e; }
                if (mix) { e = row < gr ? 200 : 0; k = T.acc2; }                                       /* the last columns: the reduction, from the top */
                f_dot(1, 32, col, row, e, k);
            }
        }
    }
    if (sc < 2u) {                                               /* three knobs, and the return as a ladder from dry to wet */
        for (i = 0; i < 4u; i++) {
            kp_t p = knob(PG_FX, sc, i);
            int32_t cx = 36 + (int32_t)i * 56;
            int hot = ui.hot == (int8_t)i;
            g_text_c(g_ms, cx, 138, p.name, hot ? T.acc : T.dim);
            if (i < 3u) f_dial(cx, 182, kp_pct(&p), hot ? T.acc : T.acc2, kp_text(&p, b));
            else { f_ladder(cx, 155, kp_pct(&p), hot ? T.acc : T.acc2); g_text_c(g_ms, cx, 206, kp_text(&p, b), T.text); }
        }
    } else for (i = 0; i < 4u; i++) {
        kp_t p = knob(PG_FX, sc, i);
        int32_t cx = 36 + (int32_t)i * 56;
        int hot = ui.hot == (int8_t)i;
        if (p.fmt == F_NONE) continue;
        g_text_c(g_ms, cx, 138, p.name, hot ? T.acc : T.dim);
        f_dial(cx, 182, kp_pct(&p), hot ? T.acc : T.acc2, kp_text(&p, b));
    }
    footer(sc < 2u ? "PRESET MODE  SENDS: HOME MIX" : "SELECT: NEXT PAGE", PG_FX);
}

/* ================================================================== GLO */
static void w8_tmpl_row(int32_t x, int32_t y, int32_t pitch, uint32_t tp, int on)
{
    uint32_t i;
    for (i = 0; i < NT; i++) {
        int32_t cx = x + (int32_t)i * pitch, w = pitch / FD - 1, c, r, va = (int32_t)tmpl_eng_of(tp, i), v3 = va && i == TRK_POLY;
        for (c = 0; c < w; c++) for (r = 0; r < 5; r++) f_dot(cx, y, c, r, !va ? 70 : v3 && (r & 1) ? 0 : 255, on ? (va ? T.acc : T.dim) : T.line);       /* a VA track stands out: one block for one voice, three bars for three */
        g_text_c(g_ms, cx + w * FD / 2, y + 27, !va ? "DR" : v3 ? "3V" : "1V", on ? (va ? T.acc : T.text) : T.dim);
    }
}
/* ================================================================== GLO > MANUAL: the whole instrument on one scrolling page.
 * A paragraph a line here, wrapped to the screen when the page first opens; a line starting # begins a chapter.
 * {...} is a topic (in the second accent), [...] a button or knob (in bold); a paragraph never ends on a word alone. */
static const char MANUAL[] =
    "#RESON8\n"
    "An eight track drum and synth computer. Every track has its own sound, its own steps and its own length.\n"
    "{Template A:} eight drum tracks.\n"
    "{Template B:} six drum tracks, a mono synth on track 7 and a three voice poly synth on track 8.\n"
    "[GLO] > SETUP [K1] picks the template, and asks first.\n"
    "Here: [K1] scrolls, [K2] jumps from chapter to chapter.\n"
    "#GETTING AROUND\n"
    "The buttons open the pages: [HOME], [EDIT] (the sound), [SEQ], [ARP] (patterns, song and arpeggiator), [FX], [LFO] (modulation), [ENV] (the global envelopes) and [GLO].\n"
    "[SELECT] moves through a page's sections. The dots bottom right count them.\n"
    "[ALGO] picks the track. [K1] to [K4] change what is written above them. [PRESET] browses.\n"
    "[OCT-] and [OCT+] move the keys an octave. On [SEQ] they turn the page of sixteen steps. Hold [OCT] while you turn a knob for big steps.\n"
    "Hold [SEL] to see its shortcuts.\n"
    "While playing, every change you make is heard at once. Stopped, press a key to hear the sound, or switch on {PREVIEW} ([GLO] > OPTIONS): then the track plays each time a knob comes to rest, at the last note you played on it, so you stay in your key.\n"
    "#PLAYING\n"
    "[PLAY] starts and stops.\n"
    "On [HOME] the bottom keys play tracks 1 to 8 and pick the track.\n"
    "The top keys mute when pressed once, double press to solo. They are latched to the BAR, and will re-engage at the start of the next bar.\n"
    "On the other pages every key plays the track in view, at its own pitch.\n"
    "[SEL] and a top key mutes from any page.\n"
    "#SEQUENCER\n"
    "[SEQ] shows the track's steps. The bottom keys are the sixteen steps of the page: tap one to switch it on or off.\n"
    "Hold a step and turn a knob to change only that step. Stopped, the step plays when the knob rests, so you hear what you set.\n"
    "{GRID:} note, velocity, chance, condition.\n"
    "{TIMING:} length (1 to 64), division, swing.\n"
    "{STEP:} ratchet, its shape, micro timing, note length.\n"
    "{LOCKS:} Locked Parameters for that step.\n"
    "A new step takes the last note you played.\n"
    "#RECORDING AND LOCKS\n"
    "[REC] arms recording. While it runs, play the keys to write notes, and turn knobs to write locks: the sound changes on those steps only.\n"
    "On LOCKS, hold [SEL] and turn a knob to take that lock off. [SEL] and [SEQ] there clears all of the track's locks.\n"
    "#PATTERNS AND SONG\n"
    "{ARP > PATTERNS:} sixteen patterns in each project. A bottom key picks one; while playing it changes at the next bar. Hold one key and press another to copy it there.\n"
    "Each pattern remembers its own mutes.\n"
    "{ARP > SONG:} 64 rows. Bottom keys write patterns into the rows, [K3] sets how many times each one plays (up to 16). [PLAY] on this page starts from the row in hand.\n"
    "{SONG} ([K4]): {OFF} plays the pattern in hand; {ON END} plays the rows once and stops after the last; {ON LOOP} goes round and round.\n"
    "Tap [SEL] twice to take a row out. [SEL] and [SAVE] on this page clears the whole song.\n"
    "#ARPEGGIATOR\n"
    "{ARP > ARP:} mode, time, range and scale. Hold keys and it plays them. [PRESET] switches HOLD. With [REC] on, what it plays is written into the steps.\n"
    "#SOUND\n"
    "[EDIT] opens the track's sound shaping parameters. A drum runs exciter, body, character, filter, output. The synths have two oscillators and a sub, a mixer, a filter and two envelopes.\n"
    "Playing, every knob here is heard at once. Stopped, with {PREVIEW} on, the track plays when the knob rests, at the last note you played on it.\n"
    "[PRESET] makes a new sound for the track.\n"
    "[SAVE] on this page opens the patches: 128 sounds shared by every project. SAVE, LOAD (turn [K1] to hear them), RENAME, DELETE, and TRACK to rename the track itself.\n"
    "#MIX AND EFFECTS\n"
    "{HOME > MIX:} level, pan, send A to the delay, send B to the reverb.\n"
    "{FX:} delay, reverb, a four band EQ, a compressor with a tube simulator, and the output. [PRESET] picks the delay and reverb modes.\n"
    "{HOME > MASTER} shows the tempo, the meters, the DSP load and what USB costs.\n"
    "#MASTERING PRESETS\n"
    "{FX > OUTPUT} [K4] sets the EQ, the compressor, the tube and the limiter in one turn. Change anything after it as you like.\n"
    "{RESET:} as a new project has it.\n"
    "{GLUE:} a slow attack and medium release hold the mix together and let the hits through.\n"
    "{PUNCH:} the slowest attack and a fast release, part parallel: the transients jump out.\n"
    "{CLUB:} the low end up, a gentle smile, pushed harder into the limiter: loud.\n"
    "{WARM:} more tube, the top rolled off a little.\n"
    "{AIR:} the low mids cleared, the top lifted.\n"
    "{NY PARA:} squashed hard and blended in under the dry mix, New York style.\n"
    "{GENTLE:} barely there, for a mix that is nearly done.\n"
    "{BYPASS:} nothing on the master at all.\n"
    "#MODULATION\n"
    "[LFO]: four LFOs, free or locked to the tempo.\n"
    "Two matrices of sixteen slots. {TRACK} slots move one track's sound or the steps it plays. {GLOBAL} slots move the shared effects, the two envelopes and the arpeggiator.\n"
    "A slot is a source, a destination, a track and an amount. [PRESET] steps through the slots.\n"
    "{Sources:} LFO 1 to 4, ENV 1 and 2, velocity, random.\n"
    "#GLOBAL ENVELOPES\n"
    "[ENV] holds two envelopes, EG 1 and EG 2. They belong to the whole project, not to one sound, and that is what makes them special.\n"
    "Each one follows the tracks you choose: on the EG TRACKS page, [ALGO] picks a track and [K2] switches it in or out. A hit on any of them starts the envelope again.\n"
    "With {GATES} on it shapes all their levels at once, like one hand on every fader: the kick can make the bass and the pads breathe, or the whole kit can pump together.\n"
    "As ENV 1 and ENV 2 in the matrix it moves anything else: a filter, the reverb, the arpeggiator, even the other envelope's stages. Their own attack, hold and decay are destinations too.\n"
    "#MUTATE\n"
    "{HOME > MUTATE:} choose an action, how much it changes (AMOUNT) and which tracks it touches (SCOPE: all, the drums, the melody or this track). [SEL] twice executes the action. {FREEZE} keeps a track out of it.\n"
    "{SEED PATTERN:} a brand new pattern, written from scratch. A seed is the number a pattern grows from; each new seed grows a different one, in its own style.\n"
    "{SEED KIT:} brand new sounds for the tracks, grown the same way.\n"
    "{MUTATE PATTERN:} changes some of the steps that are there. AMOUNT says how many.\n"
    "{MUTATE KIT:} nudges the sounds that are there, by the AMOUNT.\n"
    "{EVOLVE TO NEXT:} copies this pattern into the next empty one and lets the copy drift. This one stays as it was. Press it again for a chain.\n"
    "{RANDOM MODULATION:} fills the matrices with new connections.\n"
    "{CLEAR MODULATION:} empties both matrices.\n"
    "Tap [SEL] on any page and it offers to randomize that page; tap again to do it. [SEL] and [HOME] undoes.\n"
    "#SEL SHORTCUTS\n"
    "Hold [SEL] and press [EDIT]: a new sound for the track. [SEQ]: clear the track. [SAVE]: clear the pattern (on SONG: the song). [HOME]: undo. [ARP]: mutate the pattern. [FX]: mutate the kit. [GLO]: evolve to the next pattern. A top key: mute.\n"
    "#SAVING\n"
    "[SAVE] opens the projects: 32 places. SAVE, LOAD, DELETE, NEW. Projects are kept only when you save them, so save before you switch off. The settings keep themselves.\n"
    "#SYNC AND USB\n"
    "MIDI in, over USB or the MIDI jack.\n"
    "{Channels 1 to 8} play tracks 1 to 8. A synth note holds until its note off: the poly track plays three notes at once, the mono track the newest. A drum track plays at C3 as it was made, higher and lower around it.\n"
    "{Channels 9 to 16:} notes 36 to 43 play tracks 1 to 8; other notes play the track in view, or the arpeggiator.\n"
    "{SYNC} ([GLO] > SETUP [K3]): ON, clock, start and stop from outside run RESON8 and the tempo reads SYNC. OFF, it ignores them and plays as a sound module on its own clock.\n"
    "USB audio is set in [GLO] > SETUP [K2].\n"
    "{STEREO:} the mix with its effects.\n"
    "{1-8 DRY:} each track on its own channel with no effects, for mixing on the computer.\n"
    "The companion app, RESON8 Companion.html in Chrome or Edge, saves and brings back projects and patches over USB.\n"
    "#GLO\n"
    "{TEMPO:} BPM, global swing, key and scale.\n"
    "{DESIGN:} theme, accent, shade and font. [PRESET] tries the next theme.\n"
    "{SETUP:} template, USB out, MIDI sync, button lights.\n"
    "{OPTIONS:} PREVIEW, off from new: stopped, a sound you turn plays when the knob rests, at the last note you played on that track.\n"
    "{MANUAL:} this.\n"
    "#\n"
    "created by r0dian / qu0ne\n";
#define MN_LINES 420u
#define MN_TOP 40
#define MN_LH 13
#define MN_ROWS 13
#define MN_W 222
static uint16_t mn_at[MN_LINES] AX_POOL;                 /* the manual's lines: in the pool, not the working RAM */
static uint8_t mn_len[MN_LINES] AX_POOL, mn_head[MN_LINES] AX_POOL, mn_sty[MN_LINES] AX_POOL;     /* mn_sty: 0 plain, 1 topic, 2 button, as the line starts */
static uint16_t mn_n, mn_top;
static int mn_mark(char c) { return c == '{' || c == '}' || c == '[' || c == ']'; }
static int32_t mn_w(const ax_font_t *f, const char *s, uint32_t n)       /* the width of n characters, the marks taking none */
{
    int32_t w = 0;
    while (n--) { uint32_t ch = (uint8_t)*s++; if (mn_mark((char)ch)) continue; if (ch < f->first || ch > f->last) ch = '?'; w += f->g[ch - f->first].adv; }
    return w;
}
static uint32_t mn_fit(uint32_t i, uint32_t end, int32_t w)   /* how much of i..end goes on a line no wider than w: up to its last space */
{
    uint32_t n = 0, cut = 0;
    while (i + n < end && mn_w(g_ms, MANUAL + i, n + 1u) <= w) { n++; if (i + n == end || MANUAL[i + n] == ' ') cut = n; }
    return cut ? cut : n ? n : 1u;
}
static void mn_wrap(void)                                /* the lines, once */
{
    uint32_t i = 0, sty = 0;
    mn_n = 0;
    while (MANUAL[i] && mn_n < MN_LINES - 1u) {
        uint32_t end = i, first = mn_n, k;
        while (MANUAL[end] && MANUAL[end] != '\n') end++;
        if (MANUAL[i] == '#') {
            if (mn_n) { mn_at[mn_n] = (uint16_t)i; mn_len[mn_n] = 0; mn_head[mn_n] = 0; mn_sty[mn_n++] = 0; }         /* a blank line before a chapter */
            mn_at[mn_n] = (uint16_t)(i + 1u); mn_len[mn_n] = (uint8_t)(end - i - 1u); mn_head[mn_n] = 1; mn_sty[mn_n++] = 0;
        } else {
            while (i < end && mn_n < MN_LINES - 1u) {
                uint32_t cut = mn_fit(i, end, MN_W);
                mn_at[mn_n] = (uint16_t)i; mn_len[mn_n] = (uint8_t)cut; mn_head[mn_n++] = 0;
                i += cut;
                while (i < end && MANUAL[i] == ' ') i++;
            }
            if (mn_n - first >= 2u) {                    /* a word alone on the last line: the line before gives it a partner */
                uint32_t a = mn_at[mn_n - 2u], b = mn_at[mn_n - 1u], e = b + mn_len[mn_n - 1u], s = b + mn_len[mn_n - 2u] - (b - a), sp;
                int alone = 1;
                for (k = b; k < e; k++) if (MANUAL[k] == ' ') alone = 0;
                (void)s;
                if (alone) {
                    for (sp = a + mn_len[mn_n - 2u]; sp > a && MANUAL[sp - 1u] != ' '; sp--) { }
                    if (sp > a + 1u && mn_w(g_ms, MANUAL + sp, e - sp) <= MN_W) {
                        mn_len[mn_n - 2u] = (uint8_t)(sp - 1u - a);
                        mn_at[mn_n - 1u] = (uint16_t)sp; mn_len[mn_n - 1u] = (uint8_t)(e - sp);
                    }
                }
            }
            for (k = first; k < mn_n; k++) {             /* the style each line starts in */
                uint32_t c;
                mn_sty[k] = (uint8_t)sty;
                for (c = mn_at[k]; c < (uint32_t)mn_at[k] + mn_len[k]; c++) { char m = MANUAL[c]; if (m == '{') sty = 1; else if (m == '[') sty = 2; else if (m == '}' || m == ']') sty = 0; }
            }
            sty = 0;
        }
        i = MANUAL[end] ? end + 1u : end;
    }
}
static uint32_t mn_max(void) { return mn_n > MN_ROWS ? mn_n - MN_ROWS : 0u; }
static void mn_scroll(int32_t d) { mn_top = (uint16_t)clampi((int32_t)mn_top + d, 0, (int32_t)mn_max()); }
static void mn_chapter(int32_t d)                        /* the next chapter's heading to the top; back: the one before */
{
    int32_t i = (int32_t)mn_top;
    if (d > 0) { for (i++; i < (int32_t)mn_n && !mn_head[i]; i++) { } if (i >= (int32_t)mn_n) i = (int32_t)mn_max(); }
    else { for (i--; i > 0 && !mn_head[i]; i--) { } if (i < 0) i = 0; }
    mn_top = (uint16_t)clampi(i, 0, (int32_t)mn_max());
}
static void mn_line(uint32_t l, int32_t y)               /* one line, its topics and buttons as they are marked */
{
    uint32_t c, end = (uint32_t)mn_at[l] + mn_len[l], sty = mn_sty[l];
    int32_t x = 8;
    for (c = mn_at[l]; c < end; c++) {
        char m = MANUAL[c];
        if (m == '{') { sty = 1; continue; } if (m == '[') { sty = 2; continue; } if (m == '}' || m == ']') { sty = 0; continue; }
        if (sty == 2) g_char(g_ms, x + 1, y, (uint8_t)m, T.text);              /* bold: the letter again, a pixel on */
        x += g_char(g_ms, x, y, (uint8_t)m, sty == 1 ? T.acc2 : T.text);
    }
}
static void page_manual(void)
{
    char b[64];
    uint32_t r, ch = 0, nch = 0, i;
    if (!mn_n) mn_wrap();
    for (i = 0; i < mn_n; i++) if (mn_head[i] && mn_len[i]) { nch++; if (i <= mn_top + MN_ROWS / 2u || (mn_top >= mn_max() && i < mn_n)) ch = nch; }
    for (r = 0; r < MN_ROWS && mn_top + r < mn_n; r++) {
        uint32_t l = mn_top + r, n = mn_len[l] < sizeof b - 1u ? mn_len[l] : sizeof b - 1u;
        if (mn_head[l]) { memcpy(b, MANUAL + mn_at[l], n); b[n] = 0; g_text(g_fs, 8, MN_TOP + (int32_t)r * MN_LH - 2, b, T.acc); }
        else mn_line(l, MN_TOP + (int32_t)r * MN_LH);
    }
    {   /* where in it: a thin bar on the right */
        int32_t h = MN_ROWS * MN_LH, bh = mn_n > MN_ROWS ? h * MN_ROWS / (int32_t)mn_n : h, by = mn_max() ? (h - bh) * (int32_t)mn_top / (int32_t)mn_max() : 0;
        g_fill(236, MN_TOP, 1, h, T.line); g_fill(235, MN_TOP + by, 3, bh, T.acc);
    }
    { char *d = g_int(b, (int32_t)ch); d = g_put(d, " OF "); g_int(d, (int32_t)nch); g_text_r(g_ms, 232, 24, b, T.dim); }
    footer("K1 SCROLL  K2 CHAPTER", PG_GLO);
}
static void page_glo(void)
{
    uint32_t sc = ui.sect[PG_GLO], i;
    char b[24];
    header("GLO", SECT_NAME[PG_GLO][sc]);
    g_fill(0, 22, 240, 12, T.bg);
    if (sc == 4u) { page_manual(); return; }
    if (sc == 3u) {                              /* OPTIONS */
        g_text(g_fm, 8, 46, "PREVIEW", T.text);
        g_text_r(g_fm, 232, 46, S.preview ? "ON" : "OFF", S.preview ? T.acc : T.dim);
        {   static const char *const L[] = {"Stopped, a sound you turn on", "EDIT plays when the knob rests,", "at the last note you played on", "that track, so you stay in key.", "", "OFF: nothing plays until you", "press a key."};
            uint32_t i;
            for (i = 0; i < 7u; i++) g_text(g_ms, 8, 74 + (int32_t)i * 13, L[i], T.dim);
        }
        knob_row(PG_GLO, 3, 172);
        footer("K1 PREVIEW", PG_GLO);
        return;
    }
    if (sc == 0u) {
        int32_t sw = (int32_t)ws_swing_total(&PAT, ui.trk), c, r;
        uint32_t beat = PAT.t[0].len && rq.run ? (fm1_ms - fire_ms[ui.trk]) * bpm_now() / 2500u : 999u;
        g_int(b, (int32_t)bpm_now());
        g_text(g_fx, 8, 24, b, T.text);
        g_text(g_fs, 8 + g_text_w(g_fx, b) + 6, 60, rq.ext ? "SYNC" : "BPM", rq.ext ? T.acc : T.dim);
        for (c = 0; c < FCOLS; c++) {                            /* swing: two beats of sixteenths, a column to a 24th; every second one leans late */
            int32_t six = c / 6, at = six * 6 + (six & 1 ? (sw * 6 + 12) / 25 : 0), hit = c == at;
            for (r = 0; r < 5; r++) f_dot(1, 90, c, r, hit ? 200 : 0, (uint32_t)c == beat ? T.text : six & 1 ? T.acc : T.text);
        }
        for (i = 0; i < 12u; i++) {                              /* the key: from C up, the notes of the scale stand tall, the root in white */
            int in = wg_in_scale((int32_t)i + 60, (wg_key_t){P.root, P.scale}), root = i == P.root % 12u;
            for (c = 0; c < 3; c++) for (r = 0; r < 6; r++) f_dot(1 + (int32_t)i * 20, 122, c, r, in ? (root ? 230 : 130) : r == 5 ? 60 : 0, in ? (root ? T.text : T.acc) : T.dim);
            if (in) g_text_c(g_ms, 7 + (int32_t)i * 20, 154, ROOT_NAME[i], root ? T.text : T.dim);
        }
    } else if (sc == 2u) {                                       /* the template: both, the project's own lit */
        uint32_t q;
        for (q = 0; q < TP_N; q++) {
            int32_t y = 28 + (int32_t)q * 70;
            int on = q == P.tmpl;
            g_text(g_fs, 8, y, TMPL_LONG[q], on ? T.acc : T.dim);
            if (on) g_text_r(g_ms, 232, y + 3, "THIS PROJECT", T.acc);
            w8_tmpl_row(1, y + 20, 30, q, on);
        }
    } else {
        uint16_t sw[8] = {T.line, T.dim, T.text, T.acc, T.acc2, T.acc3, T.red, T.panel};
        int32_t c, r;
        g_text(g_fl, 8, 24, T.name, T.acc);
        for (i = 0; i < 8u; i++) for (c = 0; c < 5; c++) for (r = 0; r < 12; r++) f_dot(1 + (int32_t)i * 30, 58, c, r, 255 - (11 - r) * 22, sw[i]);       /* every colour from light to solid */
        g_text(g_fm, 8, 128, "AA 0123 KICK", T.text);
        g_text(g_ms, 120, 134, "THE FONT IN USE", T.dim);
    }
    knob_row(PG_GLO, sc, 172);
    footer(sc == 0u ? "TEMPO  SWING  KEY" : sc == 1u ? "PRESET: NEXT THEME" : "K1 ASKS FIRST  K4 LIGHTS", PG_GLO);
}

/* ================================================================== overlays */
static void ov_box(const char *title)               /* a question takes the whole screen: nothing behind it to read by mistake */
{
    int32_t c;
    g_fill(0, 22, 240, 218, T.bg);
    g_text(g_fm, 8, 27, title, T.acc);
    for (c = 0; c < FCOLS; c++) f_dot(1, 50, c, 0, 60, T.dim);
}
static void ov_save(void)
{
    static const char *const M[4] = {"SAVE", "LOAD", "DELETE", "NEW"};
    uint32_t i, used = ui.sv_used >> ui.sv_slot & 1u;
    char b[48], *d;
    ov_box("");
    w8_modes(M, 4u, ui.sv_mode);
    g_fill(0, 42, 240, 12, T.bg);
    for (i = 0; i < NPROJ; i++) {                                /* a project is a solid field of dots, an empty place a faint one */
        int32_t x = 1 + (int32_t)(i % 8u) * 30, y = 46 + (int32_t)(i / 8u) * 34, c, r;
        int sel = i == ui.sv_slot, have = ui.sv_used >> i & 1u;
        for (c = 0; c < 5; c++) for (r = 3; r < 5; r++) f_dot(x, y, c, r, have ? (sel ? 255 : 130) : 0, sel ? T.acc : T.dim);
        if (sel) for (c = 0; c < 5; c++) f_dot(x, y, c, 5, 255, T.text);
        g_int(b, (int32_t)i + 1);
        g_text(g_mm, x + 1, y - 3, b, sel ? T.acc : i == S.slot ? T.acc2 : have ? T.text : T.dim);
    }
    d = g_put(b, "PROJECT "); d = g_int(d, (int32_t)ui.sv_slot + 1);
    if (ui.sv_ask) {
        g_text(g_fs, 8, 184, ui.sv_mode == SM_SAVE ? "REPLACE THE PROJECT IN THERE?" : ui.sv_mode == SM_DEL ? "DELETE IT FOR GOOD?" : "LEAVE WHAT YOU HAVE NOW?", T.red);
        g_text(g_ms, 8, 206, "SEL AGAIN: YES", T.text);
        g_text(g_ms, 8, 222, "A KNOB: GO BACK   HOME: CANCEL", T.dim);
        return;
    }
    if (used) { d = g_put(d, ": "); d = g_int(d, (int32_t)ui.sv_np); d = g_put(d, ui.sv_np == 1u ? " PATTERN, " : " PATTERNS, "); d = g_int(d, (int32_t)ui.sv_bpm); g_put(d, " BPM"); }
    else g_put(d, ": EMPTY");
    g_text(g_fs, 8, 184, b, T.text);
    d = g_put(b, "MEMORY FREE "); d = g_int(d, (int32_t)(fs_free() * 100u / FS_N)); g_put(d, "%");
    g_text(g_ms, 8, 206, b, T.dim);
    g_text(g_ms, 8, 222, "K1 K2 WHICH  K4 WHAT  SEL DOES IT", T.dim);
}
static void ov_name(void)                                        /* a patch's name: the 27 keys are A to Z and the space */
{
    uint32_t i;
    char c[2] = {0, 0};
    ov_box(ui.pt_mode == PM_TRK ? "TRACK NAME" : "NAME");
    for (i = 0; i < ui.nm_max; i++) {
        int32_t x = 8 + (int32_t)i * 23;
        int at = i == ui.nm_at;
        c[0] = ui.nm[i];
        g_fill(x, 60, 20, 30, at ? T.acc : T.panel);
        if (c[0] && c[0] != ' ') g_text(g_fm, x + (20 - g_text_w(g_fm, c)) / 2, 64, c, at ? T.ink : ui.nm_fresh ? T.dim : T.text);
    }
    g_text(g_fs, 8, 112, "KEYS: A TO Z, THE LAST: SPACE", T.text);
    g_text(g_fs, 8, 130, "K1: PLACE    K2: LETTER, NUMBER", T.text);
    g_text(g_fs, 8, 148, "OCT-: ERASE", T.text);
    if (ui.pt_mode == PM_TRK) g_text(g_ms, 8, 166, "ALL ERASED: BACK TO ITS OWN NAME", T.dim);
    g_text(g_fs, 8, 186, ui.pt_mode == PM_NAME || ui.pt_mode == PM_TRK ? "SEL: KEEP THE NAME" : "SEL: SAVE THE PATCH", T.acc);
    g_text(g_ms, 8, 222, "HOME: BACK", T.dim);
}
static void ov_patch(void)                                       /* SAVE on the SOUND page: the sound patches */
{
    static const char *const M[5] = {"SAVE", "LOAD", "RENAME", "DELETE", "TRACK"};
    static const uint8_t KD[5] = {0, 1, 2, 3, 4}, KV[5] = {5, 6, 3, 7, 4};
    const patch_t *q = &PT[ui.pt_slot % NPATCH];
    uint32_t i, have = q->used == 0xA5u;
    const wv_params_t *w = have && ui.pt_mode != PM_SAVE ? &q->p : &P.kit[ui.trk];
    char b[48], *d;
    ov_box("");
    w8_modes(M, 5u, ui.pt_mode);
    g_fill(0, 42, 240, 12, T.bg);
    for (i = 0; i < NPATCH; i++) {
        int32_t x = 8 + (int32_t)(i % 32u) * 7, y = 48 + (int32_t)(i / 32u) * 8;
        int on = PT[i].used == 0xA5u, sel = i == ui.pt_slot;
        g_fill(x, y, sel ? 6 : on ? 5 : 2, sel ? 6 : on ? 5 : 2, sel ? T.text : !on ? T.line : PT[i].p.eng == P.kit[ui.trk].eng ? T.acc : T.dim);
    }
    if (ui.pt_mode == PM_TRK) have = 1;                  /* TRACK: the name is the track's; the patches stay out of it */
    g_text(g_fm, 8, 84, ui.pt_mode == PM_TRK ? trk_name(ui.trk) : have ? q->name : "EMPTY", have ? T.acc : T.dim);
    d = g_int(b, (int32_t)ui.pt_slot + 1); if (have) g_put(d, q->p.eng ? "  VA" : "  DRUM");
    if (ui.pt_mode != PM_TRK) g_text_r(g_ms, 232, 90, b, T.text);
    for (i = 0; i < 5u; i++) f_stage(2 + (int32_t)i * 48, 112, w->eng ? KV[i] : KD[i], w, have || ui.pt_mode == PM_SAVE);
    d = g_put(b, "TRACK "); d = g_int(d, (int32_t)ui.trk + 1); d = g_put(d, ", "); g_put(d, trk_name(ui.trk));
    g_text(g_ms, 8, 170, b, T.dim);
    if (ui.sv_ask) g_text(g_fs, 8, 186, ui.pt_mode == PM_DEL ? "SEL AGAIN: DELETE IT" : "SEL AGAIN: REPLACE THIS PATCH", T.red);
    else g_text(g_fs, 8, 186, ui.pt_mode == PM_SAVE ? "SEL: SAVE THIS TRACK'S SOUND" : ui.pt_mode == PM_LOAD ? "TURN K1: HEAR THEM   SEL: KEEP IT" : ui.pt_mode == PM_NAME ? "SEL: CHANGE ITS NAME" : ui.pt_mode == PM_TRK ? "SEL: NAME THIS TRACK" : "SEL: DELETE IT", T.text);
    g_text(g_ms, 8, 206, "K1 K2 WHICH  K4 WHAT", T.dim);
    g_text(g_ms, 8, 222, "HOME: CANCEL", T.dim);
}
static void ov_sel(void)
{
    static const char *const K[9] = {"EDIT", "SEQ", "SAVE", "HOME", "ARP", "FX", "GLO", "TOP KEY", "TAP TWICE"};
    static const char *const L[9] = {"NEW SOUND FOR THIS TRACK", "CLEAR THIS TRACK", "CLEAR WHOLE PATTERN", "UNDO", "MUTATE THE PATTERN", "MUTATE THE KIT", "EVOLVE TO NEXT PATTERN", "MUTE", "ASKS, THEN DOES IT"};
    uint32_t i;
    ov_box("HOLD SEL AND PRESS");
    for (i = 0; i < 9u; i++) {
        const char *s = L[i];
        if (ui.page == PG_SEQ && ui.sect[PG_SEQ] == 3u) { if (i == 1u) s = "CLEAR THE TRACK'S LOCKS"; else if (i == 8u) s = "CLEAR THIS STEP'S LOCKS"; }
        if (ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG && i == 2u) s = "CLEAR THE WHOLE SONG";
        g_text(g_ms, 8, 60 + (int32_t)i * 19, K[i], T.acc);
        g_text(g_ms, 78, 60 + (int32_t)i * 19, s, T.text);
    }
}
static void ov_tpl(void)
{
    ov_box(TMPL_LONG[ui.tpl_pick % TP_N]);
    g_text(g_ms, 8, 62, "CHANGE THE TEMPLATE TO THIS?", T.text);
    w8_tmpl_row(1, 84, 30, ui.tpl_pick % TP_N, 1);
    g_text(g_fs, 8, 142, "ALL 8 SOUNDS ARE REPLACED", T.red);
    g_text(g_ms, 8, 164, "BY STOCK ONES. YOUR STEPS STAY.", T.text);
    g_text(g_ms, 8, 206, "SEL: DO IT", T.text);
    g_text(g_ms, 8, 222, "HOME: CANCEL   SEL+HOME LATER: UNDO", T.dim);
}
/* ================================================================== MOD: LFOs, envelopes, the matrix */
static const char *const MS_TAG[MS_N] = {"--", "L1", "L2", "L3", "L4", "E1", "E2", "VL", "RN"};
/* LFO: a band of dots running right to left at the LFO's own speed. The white column is now: left of it is what it did, right of it what it will do
 * (nothing for the random shapes: nobody knows yet). Below it, what it moves. */
static void pic_lfo(int32_t x0, int32_t y0, uint32_t n)
{
    static int16_t hist[NLFO][12];                                         /* the random shapes' last values, newest first */
    static uint32_t was[NLFO];
    static int32_t seen[NLFO];
    const lfo_t *l = &P.lfo[n];
    int32_t col, row, rnd = l->shape == LS_SH || l->shape == LS_RND, per, NOW = 34;
    uint32_t i, ph = mo_ph[n], inc;
    for (i = 0; i < NLFO; i++) if (mo_ph[i] < was[i] || mo_sh[i] != seen[i]) { uint32_t k; for (k = 11; k; k--) hist[i][k] = hist[i][k - 1]; hist[i][0] = (int16_t)(mo_sh[i] >> 1); seen[i] = mo_sh[i]; was[i] = mo_ph[i]; } else was[i] = mo_ph[i];
    {   /* columns to a cycle: slow ones are wide */
        int32_t r = l->clk ? 100 - clampi((int32_t)LSYNC_LEN[l->sync % LSYNCS] * 100 / 400, 0, 90) : (int32_t)l->rate;
        per = 44 - r * 34 / 100;
        inc = 0xFFFFFFFFu / (uint32_t)per;
    }
    for (col = 0; col < FCOLS; col++) {
        int64_t at = (int64_t)ph + (int64_t)(col - NOW) * inc;
        int32_t cyc = (int32_t)(at >> 32), v, y8, known = 1;
        uint32_t p = (uint32_t)at;
        if (rnd) {
            int32_t a = cyc > 0 ? 0 : hist[n][-cyc > 10 ? 10 : -cyc] * 2, b = cyc >= 0 ? (cyc ? 0 : mo_shn[n]) : hist[n][-cyc - 1 > 10 ? 10 : -cyc - 1] * 2;
            known = cyc < 1;
            v = l->shape == LS_SH ? a : a + (int32_t)(((int64_t)(b - a) * (int32_t)(p >> 17)) >> 15);
        } else v = mod_wave(l->shape, p, n);
        y8 = 7 * 8 + 4 - v * (int32_t)l->depth / 100 * 52 / 32768;         /* the row it is on, in eighths */
        for (row = 0; row < 15; row++) {
            int32_t d = iabs(row * 8 + 4 - y8), e = known ? 265 - d * 11 : 0;
            uint16_t c = col == NOW ? T.text : col < NOW ? T.acc : T.acc2;
            if (!mo_any) c = T.dim;
            if (col > NOW) e = e * 3 / 4;
            else if (col < NOW) e = e * (NOW + 14 + col) / (2 * NOW + 14);                 /* the past thins out */
            if (col == NOW && e < 60) e = 60;
            f_dot(x0, y0, col, row, clampi(e, 0, 255), c);
        }
    }
    {   /* what it moves */
        char b[40], *d;
        uint32_t k = 0, more = 0;
        for (i = 0; i < 2u * MOD_SLOTS; i++) {
            const mslot_t *m = i < MOD_SLOTS ? &P.mod[i] : &P.gmod[i - MOD_SLOTS];
            if (m->src != MS_LFO1 + n || !m->amt) continue;
            if (k >= 4u) { more++; continue; }
            d = g_put(b, i >= MOD_SLOTS ? "" : m->trk >= 8u ? "ALL " : trk_tag(m->trk)); if (i < MOD_SLOTS && m->trk < 8u) d = g_put(d, " ");
            d = g_put(d, MD_NAME[m->dst % MD_N]); d = g_put(d, m->amt > 0 ? " +" : " "); g_int(d, m->amt);
            g_text(g_ms, k & 1u ? 124 : 8, 106 + (int32_t)(k >> 1) * 13, b, T.text);
            k++;
        }
        if (!k) g_text(g_ms, 8, 106, "MOVES NOTHING YET: SELECT > TRACK", T.dim);
        if (more) { d = g_put(b, "+"); d = g_int(d, (int32_t)more); g_put(d, " MORE"); g_text_r(g_ms, 232, 132, b, T.dim); }
        g_text(g_ms, 8, 148, l->restart ? "EVERY HIT RESTARTS IT" : "RUNS FREE", l->restart ? T.acc : T.dim);
    }
}
static void page_mod(void)
{
    uint32_t sc = ui.sect[PG_MOD], i;
    char nm[16], b[64], *d;
    if (sc < 4u) { d = g_put(nm, "LFO "); g_int(d, (int32_t)sc + 1); }
    else { d = g_put(nm, sc == MX_GLOB ? "GLOBAL SLOT " : "TRACK SLOT "); g_int(d, (int32_t)(sc == MX_GLOB ? ui.gslot : ui.mslot) + 1); }
    header("MOD", nm);
    if (sc < 4u) {
        g_fill(0, 22, 240, 12, T.bg);
        pic_lfo(1, 27, sc);
        footer("PRESET: FREE / RESTART", PG_MOD);
    } else {                                                               /* the sixteen slots, and the one in hand */
        const mslot_t *m = mx_slot(), *bank = sc == MX_GLOB ? P.gmod : P.mod;          /* a patchbay: sources down, destinations across. A dot's size is the amount; orange is negative */
        int32_t s2, q, cs = m->src ? (int32_t)m->src : -1, cd = m->src ? (int32_t)m->dst : -1, nd = 0, sp, j;
        const uint8_t *ord = sc == MX_GLOB ? MD_GORD : MD_TORD;
        uint32_t no = sc == MX_GLOB ? sizeof MD_GORD : sizeof MD_TORD, mine = sc == MX_GLOB ? 0u : m->trk;
        uint8_t show[MD_N];
        for (j = 0; j < (int32_t)no; j++) if (sc == MX_GLOB || md_ok(ord[j], mine)) show[nd++] = ord[j];          /* only what this track's engine has */
        sp = nd * 7 <= 214 ? 7 : 214 / nd;
        g_fill(0, 22, 240, 12, T.bg);
        for (s2 = 1; s2 < MS_N; s2++) {
            int32_t yy = 27 + (s2 - 1) * 10;
            g_text(g_ms, 4, yy - 3, MS_TAG[s2], s2 == cs ? T.acc : T.dim);
            for (j = 0; j < nd; j++) {
                int32_t amt = 0, px = 22 + j * sp, z;
                q = show[j];
                for (i = 0; i < MOD_SLOTS; i++) if (bank[i].src == s2 && bank[i].dst == q && iabs(bank[i].amt) > iabs(amt)) amt = bank[i].amt;
                z = amt ? 3 + iabs(amt) * 4 / 100 : s2 == cs || q == cd ? 2 : 1;
                g_fill(px + 3 - z / 2, yy + 3 - z / 2, z, z, s2 == cs && q == cd ? T.text : amt ? (amt > 0 ? T.acc : T.acc2) : s2 == cs || q == cd ? T.dim : T.line);
            }
        }
        for (i = 0; i < MOD_SLOTS; i++) { int on = bank + i == m, used = bank[i].src && bank[i].amt; f_dot(8, 112, (int32_t)i * 3, 0, on ? 255 : used ? 200 : 60, on ? T.text : used ? T.acc : T.dim); }       /* the sixteen slots */
        if (m->src) { d = g_put(b, MS_NAME[m->src % MS_N]); d = g_put(d, " > "); g_put(d, MD_NAME[m->dst % MD_N]); } else g_put(b, "EMPTY SLOT");
        g_text(g_fm, 8, 122, b, m->src ? T.text : T.dim);
        if (sc == MX_GLOB) { d = g_put(b, MD_SHARED(m->dst) ? "THE SHARED EFFECTS" : m->dst >= MD_ARPT ? "THE ARPEGGIATOR" : "THE ENVELOPE"); if (m->src >= MS_VEL) { d = g_put(d, ", HITS OF "); d = g_put(d, m->trk >= 8u ? "ANY" : trk_name(m->trk % NT)); } }
        else { d = g_put(b, md_ok(m->dst, m->trk) ? "ON " : "NOT ON "); d = g_put(d, m->trk >= 8u ? "ALL TRACKS" : trk_name(m->trk % NT)); }
        if (MD_ISENV(m->dst)) g_put(d, ", AS A NOTE STARTS");
        if (m->dst == MD_RATCH) g_put(d, ", STEPS WITH A RATCHET");
        if (m->src) { g_text(g_ms, 8, 148, b, sc == MX_GLOB || md_ok(m->dst, m->trk) ? T.dim : T.red); d = g_put(b, m->amt > 0 ? "+" : ""); g_int(d, m->amt); g_text_r(g_fm, 232, 122, b, m->amt < 0 ? T.acc2 : T.acc); }
        footer("PRESET: SLOT", PG_MOD);
    }
    knob_row(PG_MOD, sc, 172);
}

/* ================================================================== ENV: the master envelopes */
static void page_env(void)
{
    uint32_t sc = ui.sect[PG_ENV], i, n = sc >> 1;
    char nm[24], *d;
    const genv_t *g = &P.genv[n];
    int32_t x = 8, y = 28;
    d = g_put(nm, "EG "); d = g_int(d, (int32_t)n + 1);
    if (sc & 1u) g_put(d, " TRACKS");
    header("ENV", nm);
    g_fill(0, 22, 240, 12, T.bg);
    if (!(sc & 1u)) {                                                      /* the envelope as a filled field; the white row is where it is now */
        g_fill(0, 22, 240, 12, T.bg);
        int32_t col, row, att = (int32_t)g->att * 12 / 100, hold = (int32_t)g->hold * 12 / 100, e8 = (int32_t)g->dec * 20 / 100 + 3, lv = mo_any && g->on ? mo_env[n] * 25 / 32768 : -1;
        for (col = 0; col < FCOLS; col++) {
            int32_t h8 = col < att ? (col + 1) * 200 / (att + 1) : col <= att + hold ? 200 : 200 * e8 / (e8 + (col - att - hold) * 2);
            for (row = 0; row < 26; row++) {                               /* row 25 is the floor */
                int32_t top = h8 - (25 - row) * 8;
                uint16_t c = !g->on ? T.dim : 25 - row == lv ? T.text : T.acc;
                f_dot(1, 28, col, row, top <= 0 ? (row == 25 ? 70 : 0) : top < 9 ? 255 : 60 + (25 - row) * 3, c);
            }
        }
    } else {                                                               /* which tracks it follows */
        int32_t lv = mo_any && g->on ? mo_env[n] * 14 / 32768 : 0;         /* each follower shows the envelope as it runs */
        for (i = 0; i < NT; i++) {
            int32_t c, r, on = g->mask >> i & 1u;
            for (c = 0; c < 5; c++) for (r = 0; r < 14; r++) f_dot(1 + (int32_t)i * 30, 32, c, r, !on ? 0 : 13 - r < lv ? 220 : 70, on ? T.acc : T.line);
            for (c = 0; c < 5 && i == ui.trk; c++) f_dot(1 + (int32_t)i * 30, 32, c, 14, 255, T.acc2);
            g_text_c(g_fs, 12 + (int32_t)i * 30, 110, trk_tag(i), i == ui.trk ? T.acc : on ? T.text : T.dim);
        }
        g_text(g_ms, x, y + 114, g->amp ? "THE ENVELOPE GATES THEIR LEVEL" : "THE ENVELOPE ONLY MODULATES", g->amp ? T.acc : T.dim);
    }
    knob_row(PG_ENV, sc, 172);
    footer(sc & 1u ? "ALGO: TRACK  K2: FOLLOWS" : "SELECT: EG 1, EG 2, TRACKS", PG_ENV);
}

static void ui_draw(void)
{
    g_clear(T.bg);
    switch (ui.page) {
    case PG_HOME: page_home(); break;
    case PG_SOUND: w8_page_sound(); break;
    case PG_SEQ: page_seq(); break;
    case PG_ARP: page_arp(); break;
    case PG_FX: page_fx(); break;
    case PG_MOD: page_mod(); break;
    case PG_ENV: page_env(); break;
    default: page_glo(); break;
    }
    if (ui.ov == OV_SAVE) ov_save();
    else if (ui.ov == OV_SEL) ov_sel();
    else if (ui.ov == OV_TPL) ov_tpl();
    else if (ui.ov == OV_PATCH) ov_patch();
    else if (ui.ov == OV_NAME) ov_name();
    draw_toast();
}
static void w8_ellipse(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int32_t i, px = cx + rx, py = cy;
    for (i = 1; i <= 64; i++) {
        uint32_t ph = (uint32_t)i << 26;
        int32_t x = cx + (rx * sin_fast(ph + 0x40000000u) >> 15), y = cy + (ry * sin_fast(ph) >> 15);
        g_line(px, py, x, y, c);
        px = x; py = y;
    }
}
/* the splash: one drum sound from left to right, as the engine makes it: the EXCITER's burst, the BODY ringing, the CHARACTER stage folding it */
static void spl_wave(int32_t y0)
{
    int32_t col, row;
    for (col = 0; col < FCOLS; col++) {
        int32_t amp = col > 27 ? 74 : 92 * 46 / (46 + (col < 8 ? 0 : col - 8)), v, y8, fold = col > 27 ? (col - 27) * 5 : 0;
        v = sin_fast((uint32_t)(col - 8) * 0x12800000u) * (256 + fold * 3) / 256;
        while (v > 32767 || v < -32767) v = v > 0 ? 65534 - v : -65534 - v;                                  /* the fold */
        y8 = 13 * 8 + 4 - v * amp / 32768;
        for (row = 0; row < 27; row++) {
            int32_t d = iabs(row * 8 + 4 - y8), e, off = iabs(row - 13);
            uint16_t c = T.acc;
            if (col < 8) {                                       /* the burst */
                uint32_t h = f_hash((uint32_t)col, (uint32_t)row, 5u) & 255u;
                int32_t reach = 14 - col * 5 / 4;
                e = off < reach ? (int32_t)(h * (uint32_t)(reach - off) / (uint32_t)reach) + (col < 2 ? 120 : 20) : 0;
                c = T.text;
            } else {
                e = 270 - d * (col > 27 ? 14 : 9);
                if (off < 13 && e < 60 && ((y8 < 108 && row >= y8 / 8 && row <= 13) || (y8 >= 108 && row <= y8 / 8 && row >= 13))) e = 60;         /* filled to the middle */
                if (col > 27) c = w8_mix8(T.acc, T.acc2, (uint32_t)clampi((col - 27) * 26, 0, 255));
            }
            f_dot(1, y0, col, row, clampi(e, 0, 255), c);
        }
    }
}
/* the splash says what RESON8 is */
static void spl_logo(int32_t y)
{
    int32_t tw = g_text_w(g_fx, "RESON"), t8 = g_text_w(g_fx, "8"), x0 = (240 - tw - t8 - 2) / 2;
    g_text(g_fx, x0, y, "RESON", T.text);
    g_text(g_fx, x0 + tw + 2, y, "8", T.acc);
}
/* one track as a row of fine dots: a drum's hit dying away; the mono line held; the poly track three notes at once */
static void ax_splash(void)                          /* what it is, under the name */
{
    g_clear(T.bg);
    spl_wave(4);
    spl_logo(124);
    g_text_c(g_ms, 120, 190, "HYBRID 8 TRACK", T.acc);
    g_text_c(g_ms, 120, 190 + g_ms->height + 2, "DRUM / SYNTH COMPUTER", T.text);
    g_text(g_ms, 8, 226, "created by: r0dian/qu0ne", T.dim);
    g_text_r(g_ms, 232, 226, AX_VERSION, T.dim);
}

static void set_sanitize(void)
{
    if (S.slot >= NPROJ) S.slot = 0;
    S.light &= 1u; S.btn_off &= 1u; S.usb8 &= 1u; S.msync_off &= 1u; S.preview &= 1u;
    if (S.theme >= NTHEME) S.theme = 0;
    if (S.accent > 24u) S.accent = 0;
    if (S.font > 1u) S.font = 0;
}
static uint8_t set_loaded;
static void set_load(void)
{
    if (set_loaded) return;                          /* once: the splash needs the settings before ui_boot runs */
    set_loaded = 1;
    if (flash_ok && !st_read(AX_SET, &S, sizeof S) && S.magic == SET_MAGIC && S.crc == crc32((const uint8_t *)&S, sizeof S - 4u)) {
        set_sanitize();
        return;
    }
    {
        uint8_t *p = (uint8_t *)&S;
        uint32_t i;
        for (i = 0; i < sizeof S; i++) p[i] = 0;
        S.magic = SET_MAGIC;
    }
}
static void set_save(void)
{
    S.magic = SET_MAGIC;
    S.crc = crc32((const uint8_t *)&S, sizeof S - 4u);
    if (flash_ok && !st_erase(AX_SET))
        (void)st_prog(AX_SET, &S, sizeof S);
    set_dirty = 0;
}
static void set_touch(void) { set_dirty = 1; set_dirty_ms = fm1_ms; }

/* ================================================================== actions: what the generator does, from REC or a button */
static void changed(void) { rates_update(); theme_apply(); }
static struct { proj_t p; ws_pattern_t pat; uint8_t n; } w8_undo AX_POOL;      /* the project, and the one pattern, as they were before the last generate/mutate/REC */
static uint8_t w8_undo_ok;
static void w8_snap_pat(uint32_t n) { w8_undo.p = P; w8_undo.pat = BANK[n]; w8_undo.n = (uint8_t)n; w8_undo_ok = 1; }
static void w8_snap(void) { w8_snap_pat(P.cur_pat); }
static void w8_do_undo(void)
{
    uint8_t cur, run = eng_run;
    if (!w8_undo_ok) { toast("NOTHING TO UNDO"); return; }
    eng_run = 0;
    cur = P.cur_pat;
    P = w8_undo.p; P.cur_pat = cur;                  /* the song may be elsewhere by now: that goes on */
    BANK[w8_undo.n % NPAT] = w8_undo.pat;
    eng_run = run;
    w8_undo_ok = 0;
    changed(); toast("UNDONE");
}
static void w8_run_what(uint32_t what, uint32_t mask, uint32_t pct)
{
    uint32_t t0 = fm1_ms;
    if (what == 6u) {                                /* this pattern stays as it is; the copy is the one that drifts */
        uint32_t from = P.cur_pat, n = do_evolve_next(pct);
        if (n >= NPAT) { toast("ALL 16 PATTERNS ARE IN USE"); return; }
        (void)from;
        if (P.song_on) P.song_on = 0;
        changed();
        w8_toastf("EVOLVED INTO P", (int32_t)n + 1, "");
        return;
    }
    w8_snap();
    switch (what) {
    case 1: P.seed++; P.style = (uint8_t)(ws_mix(P.seed) % WG_STYLES); wg_style_defaults(P.style, &P.ctrl); do_gen_pattern(mask); break;       /* the seed decides everything, its manner included */
    case 2: P.kit_seed++; do_gen_kit(mask); break;
    case 3: do_mutate_pattern(mask, pct); break;
    case 4: do_mutate_kit(mask, pct); break;
    case 5: { uint32_t q; memset(P.mod, 0, sizeof P.mod); memset(P.gmod, 0, sizeof P.gmod); for (q = 0; q < MOD_SLOTS; q++) P.gmod[q].dst = MD_DTIME; } break;                                  /* clear the modulation matrix */
    default: P.seed++; do_mod_random(); break;
    }
    changed();
    w8_toastf(ACT_NAME[what & 7u], (int32_t)(fm1_ms - t0), " MS");
}
static void w8_run_action(void) { w8_run_what(P.gen_what, scope_mask(P.gen_scope, ui.trk), AMT_PCT[P.gen_amt & 3u]); }
static void w8_set_template(uint32_t tp)
{
    if (tp == P.tmpl) return;
    w8_snap();
    ui.rec_arm = 0; ui.rec_id = 0;                   /* a recording's saved sounds belong to the old template */
    do_template(tp);
    ui.sect[PG_SOUND] = 0; ui.sect[PG_SEQ] = 0;
    changed();
    toast(TMPL_LONG[P.tmpl]);
}
static void new_sound_for_track(int32_t dir)
{
    wv_params_t tmp;
    uint32_t t = ui.trk, t0 = fm1_ms;
    wvg_yield = wdt_yield;
    P.kit_seed = (uint32_t)((int32_t)P.kit_seed + dir);
    if (tmpl_eng(t)) wvg_generate_va(&tmp, trk_role(t), P.style, P.kit_seed + t * 31u); else wvg_generate(&tmp, t, P.style, P.kit_seed + t * 31u);
    tmp.pan = P.kit[t].pan; tmp.send_a = P.kit[t].send_a; tmp.send_b = P.kit[t].send_b;
    P.kit[t] = tmp;
    if (S.preview) { ui.aud_trk = (uint8_t)t; ui.edit_ms = fm1_ms - 400u; ui.aud_note = key_note[t]; }
    w8_toastf("SOUND #", (int32_t)((P.kit_seed + t * 31u) & 0xFFFFu), "");
    (void)t0;
}

/* ================================================================== buttons, keys, knobs */
static void go(uint32_t pg)                      /* to the page, or on to its next section when it is already there */
{
    if (ui.page == pg) ui.sect[pg] = (uint8_t)((ui.sect[pg] + 1u) % sect_n(pg));
    ui.page = (uint8_t)pg;
    ui.hot = -1;
}
/* the keys the arpeggiator plays. HOLD keeps them after they come up, until new ones go down. */
static void arp_set(const uint8_t *note, uint32_t n)
{
    uint32_t k = ar_cur ^ 1u, i;
    for (i = 0; i < n; i++) ar_set[k].note[i] = note[i];
    ar_set[k].n = (uint8_t)n; ar_set[k].trk = ui.trk;
    if (!ar_set[ar_cur].n) ar_reset = 1;                 /* the first key: from the start of the figure */
    ar_cur = (uint8_t)k;
}
static void arp_clear(void) { uint8_t z = 0; arp_set(&z, 0); ui.ar_down = 0; }
static void arp_key(uint32_t note, int down)
{
    uint8_t l[AR_KEYS + 1u];
    uint32_t i, n = 0, c = ar_cur;
    if (down && !ui.ar_down) { l[0] = (uint8_t)note; ui.ar_down = 1; arp_set(l, 1); return; }        /* a new handful */
    for (i = 0; i < ar_set[c].n; i++) if (ar_set[c].note[i] != note) l[n++] = ar_set[c].note[i];
    if (down) { ui.ar_down++; if (n == AR_KEYS) return; l[n++] = (uint8_t)note; arp_set(l, n); return; }
    if (ui.ar_down) ui.ar_down--;
    if (!P.arp_hold) arp_set(l, n);
}
static void set_run(int on)
{
    if (on) song_from = ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG ? ui.song_cur : 0u;         /* on the SONG page PLAY starts at the row in hand */
    if (on && !rq.run) { rq.start_req = 1; song_done = 0; }
    if (!on) rq.stop_req = 1;
    rq.run = (uint8_t)on;
    if (!on) { arp_clear(); mutes_now(); }                      /* a mute still waiting happens now */
    toast(on ? "PLAY" : "STOP");
}
static void sv_look(void) { ui.sv_np = 0; ui.sv_bpm = 0; if (ui.sv_used >> ui.sv_slot & 1u) (void)proj_peek(ui.sv_slot, &ui.sv_np, &ui.sv_bpm); }
static int32_t pt_base(uint32_t role) { return AUD_NOTE[role] + (role >= 4u ? P.root : 0u); }
static void pt_try(void)                                 /* LOAD: the patch in view on the track, to hear */
{
    const patch_t *q = &PT[ui.pt_slot % NPATCH];
    wv_params_t w = ui.pt_keep;
    if (ui.pt_mode == PM_LOAD && q->used == 0xA5u && q->p.eng == ui.pt_keep.eng) {
        w = q->p; w.pan = ui.pt_keep.pan; w.send_a = ui.pt_keep.send_a; w.send_b = ui.pt_keep.send_b;
        /* each drum track plays its own note, a kick's low and a hat's high: TUNE makes up the difference, so a patch sounds the same on any of them */
        if (!w.eng) w.tune = (int8_t)clampi(w.tune + pt_base(q->role % NT) - pt_base(trk_role(ui.trk)), -64, 63);
        ui.aud_trk = ui.trk; ui.edit_ms = fm1_ms - 250u;
    }
    P.kit[ui.trk] = w;
}
static int pt_fits(uint32_t k) { return PT[k].used == 0xA5u && (ui.pt_mode != PM_LOAD || PT[k].p.eng == ui.pt_keep.eng); }
static void pt_mode_set(uint32_t m)                      /* SAVE goes to an empty place, the others to a patch that is there */
{
    uint32_t k;
    if (m == ui.pt_mode) return;
    ui.pt_mode = (uint8_t)m;
    if (m == PM_TRK) return;
    if (m == PM_SAVE) { for (k = 0; k < NPATCH; k++) if (PT[k].used != 0xA5u) { ui.pt_slot = (uint8_t)k; break; } return; }
    if (pt_fits(ui.pt_slot)) return;
    for (k = ui.pt_slot; k-- > 0u; ) if (pt_fits(k)) { ui.pt_slot = (uint8_t)k; return; }      /* the last one before it: most often the one just saved */
    for (k = ui.pt_slot; k < NPATCH; k++) if (pt_fits(k)) { ui.pt_slot = (uint8_t)k; return; }
}
static struct { uint32_t at, total, crc, want, ms; uint8_t on, id; } lk;          /* a project coming in from the companion app (the link, below) */
static void sv_open(void)
{
    ui.sv_ask = 0;
    if (lk.on) { toast("THE APP IS SENDING: WAIT"); return; }
    if (ui.page == PG_SOUND) {                           /* on the SOUND page: the sound */
        uint32_t k;
        ui.ov = OV_PATCH; ui.pt_mode = PM_SAVE; ui.pt_keep = P.kit[ui.trk];
        for (k = 0; k < NPATCH; k++) if (PT[k].used != 0xA5u) { ui.pt_slot = (uint8_t)k; break; }
        return;
    }
    ui.ov = OV_SAVE;
    ui.sv_slot = S.slot;
    ui.sv_mode = SM_SAVE;
    ui.sv_used = proj_used();
    sv_look();
}
static void sv_cancel(void) { if (ui.ov == OV_NAME) { ui.ov = OV_PATCH; ui.sv_ask = 0; return; } if (ui.ov == OV_PATCH) P.kit[ui.trk] = ui.pt_keep; ui.ov = OV_NONE; ui.sv_ask = 0; }
static const char *sv_msg(int rc, const char *ok) { return rc == SV_OK ? ok : rc == SV_FULL ? "MEMORY FULL: DELETE SOMETHING" : "SAVE FAILED"; }
static void sv_do(void)                                  /* SEL on the SAVE screen */
{
    uint32_t used = ui.sv_used >> ui.sv_slot & 1u;
    if (ui.sv_mode != SM_NEW && ui.sv_mode != SM_SAVE && !used) { toast("NOTHING IN THERE"); return; }
    if (!ui.sv_ask && ((ui.sv_mode == SM_SAVE && used && ui.sv_slot != S.slot) || ui.sv_mode == SM_DEL || ui.sv_mode == SM_NEW)) { ui.sv_ask = 1; return; }
    ui.sv_ask = 0;
    if (ui.sv_mode == SM_SAVE) {
        int rc = proj_save(ui.sv_slot);
        if (rc == SV_OK) { S.slot = ui.sv_slot; set_touch(); }
        toast(sv_msg(rc, "SAVED"));
    } else if (ui.sv_mode == SM_LOAD) {
        ui.rec_arm = 0; ui.rec_id = 0; w8_undo_ok = 0;
        if (proj_load(ui.sv_slot)) { S.slot = ui.sv_slot; set_touch(); changed(); toast("LOADED"); } else toast("COULD NOT READ IT");
    } else if (ui.sv_mode == SM_DEL) { proj_delete(ui.sv_slot); toast("DELETED"); }
    else {                                               /* an empty project; nothing is written until it is saved */
        uint8_t run = eng_run;
        eng_run = 0;
        ui.rec_arm = 0; ui.rec_id = 0; w8_undo_ok = 0;
        proj_default(); seq_restart();
        eng_run = run;
        S.slot = ui.sv_slot; set_touch(); changed(); toast("NEW PROJECT");
    }
    ui.ov = OV_NONE;
}
static void nm_open(const char *from, uint32_t max) { uint32_t n = 0; while (from[n] && n < max) n++; memset(ui.nm, 0, sizeof ui.nm); memcpy(ui.nm, from, n); ui.nm_max = (uint8_t)max; ui.nm_at = 0; ui.nm_fresh = 1; ui.ov = OV_NAME; }
static void nm_put(char c)                               /* a letter at the cursor, which moves on */
{
    uint32_t i;
    if (ui.nm_fresh) { memset(ui.nm, 0, sizeof ui.nm); ui.nm_at = 0; ui.nm_fresh = 0; }
    for (i = 0; i < ui.nm_at; i++) if (!ui.nm[i]) ui.nm[i] = ' ';
    ui.nm[ui.nm_at] = c;
    if (ui.nm_at + 1u < ui.nm_max) ui.nm_at++;
}
static void nm_erase(void)
{
    if (ui.nm_fresh) { memset(ui.nm, 0, sizeof ui.nm); ui.nm_at = 0; ui.nm_fresh = 0; return; }
    if (ui.nm_at && !(ui.nm_at == ui.nm_max - 1u && ui.nm[ui.nm_at])) ui.nm_at--;
    ui.nm[ui.nm_at] = ui.nm[ui.nm_at + 1u] ? ' ' : 0;
}
static void nm_turn(int32_t d)                           /* the letter under the cursor */
{
    static const char SET[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
    int32_t i, n = (int32_t)sizeof SET - 1, at = 0;
    ui.nm_fresh = 0;
    for (i = 0; i < ui.nm_at; i++) if (!ui.nm[i]) ui.nm[i] = ' ';
    for (i = 0; i < n; i++) if (SET[i] == ui.nm[ui.nm_at]) at = i;
    ui.nm[ui.nm_at] = SET[((at + d) % n + n) % n];
}
static void pt_write_out(const patch_t *old, const char *ok)
{
    int rc = fs_save(FS_PATCHES, pt_write);
    if (rc != SV_OK) PT[ui.pt_slot % NPATCH] = *old;
    toast(sv_msg(rc, ok));
}
static void nm_do(void)                                  /* SEL on the name: the patch is written */
{
    patch_t *q = &PT[ui.pt_slot % NPATCH], old = *q;
    int32_t i = PT_NAME;
    while (i > 0 && (!ui.nm[i - 1] || ui.nm[i - 1] == ' ')) ui.nm[--i] = 0;
    if (ui.pt_mode == PM_TRK) {                          /* the track's name: in the project */
        memset(P.tname[ui.trk], 0, sizeof P.tname[0]);
        if (i) memcpy(P.tname[ui.trk], ui.nm, (uint32_t)i < sizeof P.tname[0] - 1u ? (uint32_t)i : sizeof P.tname[0] - 1u);
        changed(); toast(i ? "TRACK NAMED" : "BACK TO ITS OWN NAME");
        ui.ov = OV_PATCH;
        return;
    }
    if (ui.pt_mode == PM_SAVE) { memset(q, 0, sizeof *q); q->used = 0xA5u; q->role = ui.trk; q->p = P.kit[ui.trk]; }
    memset(q->name, 0, sizeof q->name);
    if (i) g_put(q->name, ui.nm); else pt_autoname(q->name, &q->p, q->role);
    pt_write_out(&old, ui.pt_mode == PM_SAVE ? "PATCH SAVED" : "NAME KEPT");
    ui.ov = ui.pt_mode == PM_SAVE ? OV_NONE : OV_PATCH;
}
static void pt_do(void)                                  /* SEL on the patches */
{
    patch_t *q = &PT[ui.pt_slot % NPATCH], old = *q;
    int have = q->used == 0xA5u;
    if (ui.pt_mode == PM_TRK) { nm_open(trk_name(ui.trk), sizeof P.tname[0] - 1u); return; }
    if (ui.pt_mode != PM_SAVE && !have) { toast("NOTHING IN THERE"); return; }
    if (ui.pt_mode == PM_LOAD) {
        wv_params_t now;
        if (q->p.eng != ui.pt_keep.eng) { toast(q->p.eng ? "A VA SOUND: FOR VA TRACKS" : "A DRUM SOUND: FOR DRUM TRACKS"); return; }
        pt_try();
        now = P.kit[ui.trk];
        P.kit[ui.trk] = ui.pt_keep; w8_snap(); P.kit[ui.trk] = now;
        ui.ov = OV_NONE; changed(); toast("PATCH LOADED  SEL+HOME UNDO");
        return;
    }
    if (ui.pt_mode == PM_NAME) { nm_open(q->name, PT_NAME); return; }
    if (have && !ui.sv_ask) { ui.sv_ask = 1; return; }
    ui.sv_ask = 0;
    if (ui.pt_mode == PM_DEL) { memset(q, 0, sizeof *q); pt_write_out(&old, "DELETED"); return; }
    if (have) nm_open(q->name, PT_NAME);
    else { char b[PT_NAME + 4u]; pt_autoname(b, &P.kit[ui.trk], ui.trk); nm_open(b, PT_NAME); }
}
static void song_out(uint32_t i)                         /* takes a row out; the rest moves up */
{
    for (; i + 1u < SONG_ROWS; i++) { SROW(i)[0] = SROW(i + 1u)[0]; SROW(i)[1] = SROW(i + 1u)[1]; }
    SROW(SONG_ROWS - 1u)[0] = 0; SROW(SONG_ROWS - 1u)[1] = 1;
}
static void pat_pick(uint32_t n)                         /* a pattern chosen by hand: the song stops leading */
{
    if (P.song_on) { P.song_on = 0; toast("SONG OFF"); }
    pat_go(n);
}
static const char *const RAND_ASK[8] = {"", "SEL AGAIN: SEED PATTERN", "SEL AGAIN: SEED KIT", "SEL AGAIN: MUTATE PATTERN", "SEL AGAIN: MUTATE KIT", "SEL AGAIN: CLEAR MODULATION", "SEL AGAIN: EVOLVE TO NEXT", "SEL AGAIN: RANDOM MODULATION"};
static const char *rand_ask(void)                        /* what a second SEL would do here */
{
    if (ui.page == PG_SEQ) return ui.sect[PG_SEQ] == 3u ? "SEL AGAIN: CLEAR THESE LOCKS" : "SEL AGAIN: SEED THIS TRACK";
    if (ui.page == PG_SOUND) return "SEL AGAIN: NEW SOUND";
    if (ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG) return "SEL AGAIN: TAKE THIS ROW OUT";
    return RAND_ASK[P.gen_what & 7u];
}
static void rand_here(void)                              /* what the page you are on means; SEL+HOME undoes it */
{
    if (ui.page == PG_SEQ && ui.sect[PG_SEQ] == 3u) { w8_snap(); while (step_locks(ui.trk, ui.cur)) lock_remove(ui.trk, ui.cur, 0); toast("LOCKS CLEARED  SEL+HOME UNDO"); changed(); }
    else if (ui.page == PG_SEQ) w8_run_what(1, 1u << ui.trk, 0);          /* this track's pattern */
    else if (ui.page == PG_SOUND) { w8_snap(); new_sound_for_track(1); }  /* this track's sound */
    else if (ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG) { w8_snap(); song_out(ui.song_cur); toast("ROW OUT  SEL+HOME UNDO"); }
    else w8_run_action();                                                /* elsewhere: the action chosen on HOME > MUTATE */
}
static void rec_toggle(void)
{
    uint32_t t, id;
    if (!ui.rec_arm) {
        for (t = 0; t < NT; t++) { ui.rec_kit[t] = P.kit[t]; ui.rec_mask[t][0] = ui.rec_mask[t][1] = 0; ui.rec_seen[t] = w8_hit_n[t]; }
        for (t = 0; t < NFX; t++) ui.rec_fx[t] = *fx_par(t);
        w8_snap();
        ui.rec_arm = 1; ui.rec_id = 0;
        toast(rq.run ? "RECORDING: KEYS AND KNOBS" : "REC ARMED: PRESS PLAY");
    } else {
        for (t = 0; t < NT; t++)                              /* the sounds go back; the locks stay on their steps */
            for (id = 1; id <= NLOCKDEF; id++) if (ui.rec_mask[t][id >> 5] >> (id & 31u) & 1u) w8_lock_restore(&P.kit[t], &ui.rec_kit[t], id);
        for (t = 0; t < NT; t++)
            for (id = NLOCKDEF + 1u; id <= NLOCKALL; id++) if (ui.rec_mask[t][id >> 5] >> (id & 31u) & 1u) *fx_par(id - NLOCKDEF - 1u) = ui.rec_fx[id - NLOCKDEF - 1u];
        ui.rec_arm = 0; ui.rec_id = 0;
        toast("RECORDING OFF  SEL+HOME UNDO");
        changed();
    }
}
static void sel_combo(uint32_t b)
{
    uint32_t t = ui.trk;
    ui.sel_used = 1;
    ui.ov = OV_NONE;
    if (b == BTN_EDIT) new_sound_for_track(1);
    else if (b == BTN_SEQ) {
        uint32_t s;
        if (ui.page == PG_SEQ && ui.sect[PG_SEQ] == 3u) {            /* on LOCKS: the track's locks, not its notes */
            w8_snap();
            for (s = 0; s < WS_STEPS; s++) PAT.t[t].step[s].lock = 0;
            memset(PAT.t[t].lock, 0, sizeof PAT.t[t].lock);
            toast("TRACK'S LOCKS CLEARED"); changed();
            return;
        }
        w8_snap();
        for (s = 0; s < WS_STEPS; s++) step_wipe(&PAT.t[t], s);
        toast("TRACK CLEARED  SEL+HOME UNDO");
    }
    else if (b == BTN_SAVE && ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG) {     /* on SONG: the song, not the pattern */
        uint32_t k;
        w8_snap();
        for (k = 0; k < SONG_ROWS; k++) { SROW(k)[0] = 0; SROW(k)[1] = 1; }
        ui.song_cur = 0; changed();
        toast("SONG CLEARED  SEL+HOME UNDO");
    }
    else if (b == BTN_SAVE) {
        uint32_t k, s2;
        w8_snap();
        for (k = 0; k < NT; k++) for (s2 = 0; s2 < WS_STEPS; s2++) step_wipe(&PAT.t[k], s2);
        toast("PATTERN CLEARED  SEL+HOME UNDO");
    }
    else if (b == BTN_HOME) w8_do_undo();
    else if (b == BTN_ARP) w8_run_what(3, scope_mask(P.gen_scope, t), AMT_PCT[P.gen_amt & 3u]);
    else if (b == BTN_FX) w8_run_what(4, scope_mask(P.gen_scope, t), AMT_PCT[P.gen_amt & 3u]);
    else if (b == BTN_GLO) w8_run_what(6, WG_ALL, AMT_PCT[P.gen_amt & 3u]);
    else if (b == BTN_REC) rec_toggle();
}
static void oct_go(int32_t dir)                          /* OCT: the keys' octave; on SEQ the page of sixteen steps */
{
    if (ui.page == PG_SEQ) {
        if (dir < 0 ? ui.spage > 0u : (ui.spage < 3u && (ui.spage + 1u) * 16u < PAT.t[ui.trk].len)) ui.spage = (uint8_t)((int32_t)ui.spage + dir);
        ui.cur = (uint8_t)(ui.spage * 16u + (ui.cur & 15u));
    } else ui.oct = (int8_t)clampi(ui.oct + dir, -2, 2);
}
static void ui_buttons(uint32_t pressed, uint32_t released)
{
    uint32_t b;
    /* OCT held and a knob turned: big steps. So the octave itself waits for the button to come up */
    if (pressed & 3u) { ui.oct_down |= (uint8_t)(pressed & 3u); ui.oct_used = 0; }
    if (released & 3u) {
        uint32_t r = released & 3u & ui.oct_down;
        ui.oct_down &= (uint8_t)~(released & 3u);
        if (r && ui.ov == OV_NAME) { if (r >> BTN_OCTM & 1u) nm_erase(); }
        else if (r && !ui.oct_used && ui.ov == OV_NONE) oct_go(r >> BTN_OCTP & 1u ? 1 : -1);
    }
    pressed &= ~3u;
    if (pressed >> BTN_SEL & 1u) { ui.sel_down = 1; ui.sel_used = 0; ui.sel_ms = fm1_ms; }
    if (ui.sel_down) {
        for (b = 0; b < 14u; b++)
            if (b != BTN_SEL && (pressed >> b & 1u))
                sel_combo(b);
        if (ui.sel_used) pressed = 0;
    }
    if (released >> BTN_SEL & 1u) {
        ui.sel_down = 0;
        if (ui.ov == OV_SEL) {
            ui.ov = OV_NONE;
        } else if (!ui.sel_used && ui.ov == OV_TPL) {
            ui.ov = OV_NONE; w8_set_template(ui.tpl_pick);
        } else if (!ui.sel_used && ui.ov == OV_NONE && fm1_ms - ui.sel_ms < 500u) {   /* a tap on SEL: randomize what this page holds, asked twice */
            if (ui.page == PG_SEQ && ui.sect[PG_SEQ] == 3u && !step_locks(ui.trk, ui.cur)) { ui.rand_ms = 0; toast("NO LOCKS ON THIS STEP"); }
            else if (ui.rand_ms && fm1_ms - ui.rand_ms <= 2000u) { ui.rand_ms = 0; rand_here(); }
            else { ui.rand_ms = fm1_ms ? fm1_ms : 1u; toast(rand_ask()); }
        } else if (!ui.sel_used && ui.ov == OV_SAVE) sv_do();
        else if (!ui.sel_used && ui.ov == OV_PATCH) pt_do();
        else if (!ui.sel_used && ui.ov == OV_NAME) nm_do();
    }
    if (!pressed)
        return;
    if (pressed & ~(1u << BTN_SEL)) ui.rand_ms = 0;
    if (ui.ov && ui.ov != OV_SEL) {
        if (pressed >> BTN_HOME & 1u || ((ui.ov == OV_SAVE || ui.ov == OV_PATCH || ui.ov == OV_NAME) && (pressed >> BTN_SAVE & 1u))) sv_cancel();
        return;
    }
    if (pressed >> BTN_HOME & 1u) go(PG_HOME);
    if (pressed >> BTN_EDIT & 1u) go(PG_SOUND);
    if (pressed >> BTN_SEQ & 1u) go(PG_SEQ);
    if (pressed >> BTN_ENV & 1u) go(PG_ENV);
    if (pressed >> BTN_LFO & 1u) go(PG_MOD);
    if (pressed >> BTN_FX & 1u) go(PG_FX);
    if (pressed >> BTN_ARP & 1u) go(PG_ARP);
    if (pressed >> BTN_GLO & 1u) go(PG_GLO);
    if (pressed >> BTN_PLAY & 1u) set_run(!rq.run);
    if (pressed >> BTN_REC & 1u) rec_toggle();           /* REC arms or disarms recording */
    if (pressed >> BTN_SAVE & 1u) sv_open();
}

static const uint8_t KEY_BLACK[27] = {0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 0, 1, 0};
static uint32_t key_rank(uint32_t k)             /* its place among the white keys, or among the black ones */
{
    uint32_t i, n = 0;
    for (i = 0; i < k; i++)
        n += KEY_BLACK[i] == KEY_BLACK[k];
    return n;
}
static void mute_key(uint32_t tr)                /* once: mute; twice within 300 ms: solo instead. Playing, it happens on the next 1 */
{
    ws_track_t *t = &PAT.t[tr];
    uint8_t bit = (uint8_t)(1u << tr);
    int two = ui.last_black == tr && fm1_ms - ui.last_black_ms < 300u;
    if (rq.run) {
        mute_tg ^= bit;
        if (two) { solo_tg ^= bit; ui.last_black = 0xFF; toast((t->solo ^ (solo_tg >> tr & 1u)) ? "SOLO ON THE 1" : "SOLO OFF ON THE 1"); return; }
    } else {
        t->mute ^= 1u;
        if (two) { t->solo ^= 1u; ui.last_black = 0xFF; toast(t->solo ? "SOLO" : "SOLO OFF"); return; }
    }
    ui.last_black = (uint8_t)tr;
    ui.last_black_ms = fm1_ms;
}
/* HOME: the bottom keys play tracks 1-8, the top keys mute (twice: solo). SEQ: the bottom keys are the sixteen steps of the page. Elsewhere
 * every key plays the track in view at its own pitch. SEL + a black key: mute, any page. */
static void ui_key(uint32_t k, int down)
{
    uint32_t r = key_rank(k), blk = KEY_BLACK[k];
    if (k >= 27u)
        return;
    if (down && ui.ov == OV_NAME) { nm_put(k < 26u ? (char)('A' + k) : ' '); return; }       /* the keys write */
    if (down && ui.oct_down && !ui.oct_used) { ui.oct_used = 1; oct_go(ui.oct_down >> BTN_OCTP & 1u ? 1 : -1); }      /* OCT and a key right after it: the octave first */
    if (!down) {
        uint32_t ht = ui.held_trk[k];
        if (ht < NT && P.arp_mode) arp_key(ui.held_note[k], 0);
        ui.held_trk[k] = 0xFF;
        if (ui.pk_held == (uint8_t)r) ui.pk_held = 0xFF;
        if (ui.held_key == (uint8_t)k) {
            ui.held_key = 0xFF;
            if (!ui.held_edit && ui.page == PG_SEQ && ui.sect[PG_SEQ] != 3u && fm1_ms - ui.held_ms < 350u) {            /* a tap toggles the step; a longer press, or any on LOCKS, only selects it */
                ws_step_t *e = w8_cur_step();
                if (e->vel) { w8_snap(); step_wipe(&PAT.t[ui.trk], ui.cur); }                  /* off it goes, with its ratchet, locks and the rest */
                else { e->vel = 100; e->prob = 100; if (!e->note) e->note = (uint8_t)step_note(ui.trk); }
                if (e->vel && !rq.run) { rq.aud_note[ui.trk] = e->note; rq.aud_chord = trk_chord(ui.trk) ? (uint8_t)(e->flags >> WS_F_CHORD_SHIFT) : 0u; rq.aud |= (uint8_t)(1u << ui.trk); }    /* a step switched on is heard */
                changed();
            }
        }
        return;
    }
    if (blk && r < NT && (ui.page == PG_HOME || ui.sel_down)) {
        mute_key(r);
        if (ui.page == PG_HOME) ui.trk = (uint8_t)r;                  /* whatever you touch on HOME is what EDIT, SEQ, FX... open on */
        if (ui.sel_down) ui.sel_used = 1;
        return;
    }
    if (ui.page == PG_ARP && ui.sect[PG_ARP] == AP_PAT && !blk && r < NPAT) {      /* PATTERNS: a key picks; a second one while it is held takes a copy */
        if (ui.pk_held < NPAT && ui.pk_held != r) {
            char *d = g_put(ui.toast_buf, "P");
            w8_snap_pat(r);
            pat_install(&BANK[r], &BANK[ui.pk_held]);
            d = g_int(d, ui.pk_held + 1); d = g_put(d, " COPIED TO P"); g_int(d, (int32_t)r + 1);
            toast(ui.toast_buf);
        } else { ui.pk_held = (uint8_t)r; pat_pick(r); }
        return;
    }
    if (ui.page == PG_ARP && ui.sect[PG_ARP] == AP_SONG && !blk && r < NPAT) {     /* SONG: a key writes its pattern into the row and goes on to the next */
        SROW(ui.song_cur)[0] = (uint8_t)(r + 1u);
        if (ui.song_cur + 1u < SONG_ROWS) ui.song_cur++;
        return;
    }
    if (ui.page == PG_HOME) {
        if (!blk && r < NT) { ui.trk = (uint8_t)r; if (!ui.key_done) { rq.aud_note[r] = 0; rq.aud |= (uint8_t)(1u << r); } }
        return;
    }
    if (ui.page == PG_SEQ && !blk && r < 16u) {              /* a step key: held, a knob edits the step; tapped, it toggles on release */
        uint32_t s = ui.spage * 16u + r;
        if (s < PAT.t[ui.trk].len) {
            ui.cur = (uint8_t)s;
            ui.held_key = (uint8_t)k;
            ui.held_edit = 0;
            ui.held_ms = fm1_ms;
        }
        return;
    }
    {
        int32_t note = 53 + (int32_t)k + ui.oct * 12;
        note = clampi(note, 12, 120);
        ui.held_trk[k] = ui.trk; ui.held_note[k] = (uint8_t)note;
        if (P.arp_mode) { arp_key((uint32_t)note, 1); return; }
        if (ui.key_done) return;                                 /* sounding already */
        rq.aud_note[ui.trk] = (uint8_t)note;
        rq.aud |= (uint8_t)(1u << ui.trk);
    }
}
/* what the audio interrupt plays for each key on this page; nothing where a key means something else (a step, a pattern, a mute, the arpeggiator's) */
static void live_table(void)
{
    uint32_t k;
    for (k = 0; k < 27u; k++) {
        uint32_t r = key_rank(k), t = 0, n = 0;
        if (ui.ov == OV_SAVE || ui.ov == OV_TPL || ui.ov == OV_NAME || (KEY_BLACK[k] && r < NT && (ui.page == PG_HOME || ui.sel_down))) ;
        else if (ui.page == PG_HOME) { if (!KEY_BLACK[k] && r < NT) t = r + 1u; }
        else if (ui.page == PG_ARP && ui.sect[PG_ARP] != AP_ARP && !KEY_BLACK[k] && r < NPAT) ;
        else if (ui.page == PG_SEQ && !KEY_BLACK[k] && r < 16u) ;
        else if (!P.arp_mode && !ui.oct_down) { t = ui.trk + 1u; n = (uint32_t)clampi(53 + (int32_t)k + ui.oct * 12, 12, 120); }
        live_trk[k] = 0; live_note[k] = (uint8_t)n; live_trk[k] = (uint8_t)t;       /* off while the note changes */
    }
}
static void keys_take(void)
{
    while (lk_r != lk_w) {
        uint32_t q = lk_r % LKQ, k = lk_q[q].key;
        ui.key_done = lk_q[q].trk != 0;
        ui_key(k & 0x7Fu, (k & 0x80u) != 0);
        ui.key_done = 0;
        lk_r++;
    }
}
static void ui_knobs(const int32_t *st)
{
    uint32_t pg = ui.page, k;
    int ch = 0;
    for (k = 2; k < 6u; k++)
        if (st[k]) { ui.hot = (int8_t)(k - 2u); ui.hot_ms = fm1_ms; }
    if (ui.sel_down && pg == PG_SEQ && ui.sect[PG_SEQ] == 3u && (ui.ov == OV_NONE || ui.ov == OV_SEL)) {       /* LOCKS: SEL held, a knob turned: that lock comes off */
        for (k = 0; k < 4u; k++) if (st[2u + k]) {
            ws_lock_t *l = step_locks(ui.trk, ui.cur);
            ui.sel_used = 1; ui.ov = OV_NONE;
            if (l && l->p[k] && fm1_ms - ui.lock_ms > 500u) { w8_snap(); lock_remove(ui.trk, ui.cur, k); toast("LOCK REMOVED  SEL+HOME UNDO"); changed(); }
            ui.lock_ms = fm1_ms;                         /* the rest of the same turn does nothing to the lock that moved up */
        }
        return;
    }
    if (ui.ov == OV_SAVE) {
        int32_t m = (int32_t)ui.sv_mode, d4 = st[5] + st[4] + st[0];
        for (k = 0; k < 7u; k++) if (st[k]) ui.sv_ask = 0;
        if (st[2] | st[3] | st[1] | st[6]) { ui.sv_slot = (uint8_t)clampi((int32_t)ui.sv_slot + st[2] + st[6] + 8 * (st[3] + st[1]), 0, NPROJ - 1); sv_look(); }
        if (d4) {
            m = clampi(m + (d4 > 0 ? 1 : -1), 0, SM_NEW);
            if (m == SM_NEW && ui.sv_mode != SM_NEW) for (k = 0; k < NPROJ; k++) if (!(ui.sv_used >> k & 1u)) { ui.sv_slot = (uint8_t)k; sv_look(); break; }       /* the first empty place */
            ui.sv_mode = (uint8_t)m;
        }
        return;
    }
    if (ui.ov == OV_NAME) {
        if (st[2]) { ui.nm_fresh = 0; ui.nm_at = (uint8_t)clampi((int32_t)ui.nm_at + st[2], 0, ui.nm_max - 1); }
        if (st[3] + st[6]) nm_turn(st[3] + st[6]);
        return;
    }
    if (ui.ov == OV_PATCH) {
        int32_t d1 = st[2] + st[6] + 8 * (st[3] + st[1]), d4 = st[5] + st[4] + st[0], n = (int32_t)ui.pt_slot;
        for (k = 0; k < 7u; k++) if (st[k]) ui.sv_ask = 0;
        if (d4) { pt_mode_set((uint32_t)clampi((int32_t)ui.pt_mode + (d4 > 0 ? 1 : -1), 0, PM_TRK)); d1 = 0; n = (int32_t)ui.pt_slot; }
        if (d1) {
            if (ui.pt_mode == PM_SAVE) n = clampi(n + d1, 0, NPATCH - 1);
            else for (n += d1 > 0 ? 1 : -1; ; n += d1 > 0 ? 1 : -1) {              /* the others: from one that is there to the next; LOAD skips the other engine's */
                if (n < 0 || n >= (int32_t)NPATCH) { n = (int32_t)ui.pt_slot; break; }
                if (pt_fits((uint32_t)n)) break;
            }
            ui.pt_slot = (uint8_t)n;
        }
        if (d1 || d4) pt_try();
        return;
    }
    if (ui.ov == OV_TPL) {
        uint32_t q;
        for (q = 0; q < 7u; q++) if (st[q]) ui.tpl_pick = (uint8_t)clampi((int32_t)ui.tpl_pick + (st[q] > 0 ? 1 : -1), 0, TP_N - 1);
        return;
    }
    if (ui.ov)
        return;
    if (st[0]) { int32_t n = (int32_t)sect_n(pg); ui.sect[pg] = (uint8_t)((((int32_t)ui.sect[pg] + st[0]) % n + n) % n);      /* round and round */ ui.hot = -1; }
    if (st[1]) ui.trk = (uint8_t)clampi((int32_t)ui.trk + st[1], 0, (int32_t)NT - 1);
    if (pg == PG_GLO && ui.sect[PG_GLO] == 4u) {         /* MANUAL: K1 and PRESET scroll, K2 goes by chapters */
        if (st[2] + st[6]) mn_scroll(st[2] + st[6]);
        if (st[3]) mn_chapter(st[3]);
        return;
    }
    if (st[6]) {                                 /* PRESET */
        if (pg == PG_SOUND) new_sound_for_track(st[6] > 0 ? 1 : -1);
        else if (pg == PG_SEQ && ui.sect[PG_SEQ] == 3u) {                /* LOCKS: on to the next step that has some */
            int32_t s = (int32_t)ui.cur, dir = st[6] > 0 ? 1 : -1, n = (int32_t)PAT.t[ui.trk].len;
            for (s += dir; s >= 0 && s < n; s += dir) if (step_locks(ui.trk, (uint32_t)s)) break;
            if (s >= 0 && s < n) { ui.cur = (uint8_t)s; ui.spage = (uint8_t)(ui.cur / 16u); }
            else toast("NO MORE LOCKED STEPS");
        }
        else if (pg == PG_SEQ) { ui.cur = (uint8_t)clampi((int32_t)ui.cur + st[6], 0, (int32_t)PAT.t[ui.trk].len - 1); ui.spage = (uint8_t)(ui.cur / 16u); }
        else if (pg == PG_FX && ui.sect[PG_FX] == 0u) { P.dly_mode = (uint8_t)clampi((int32_t)P.dly_mode + (st[6] > 0 ? 1 : -1), 0, DM_N - 1); ch = 1; }
        else if (pg == PG_FX && ui.sect[PG_FX] == 1u) { uint32_t q; for (q = 0; q < RV_UI - 1u && RV_PICK[q] != P.rev_mode; q++) { } P.rev_mode = RV_PICK[clampi((int32_t)q + (st[6] > 0 ? 1 : -1), 0, (int32_t)RV_UI - 1)]; ch = 1; }
        else if (pg == PG_ARP && ui.sect[PG_ARP] == AP_ARP) { P.arp_hold = (uint8_t)(st[6] > 0); if (!P.arp_hold && !ui.ar_down) arp_clear(); }
        else if (pg == PG_MOD && ui.sect[PG_MOD] >= MX_TRK) { uint8_t *s = ui.sect[PG_MOD] == MX_GLOB ? &ui.gslot : &ui.mslot; *s = (uint8_t)clampi((int32_t)*s + st[6], 0, MOD_SLOTS - 1); ui.hot = -1; }     /* the matrix: through its sixteen slots, and no further */
        else if (pg == PG_ARP && ui.sect[PG_ARP] == AP_PAT) pat_pick((uint32_t)clampi((int32_t)(pat_req < NPAT ? pat_req : P.cur_pat) + st[6], 0, NPAT - 1));
        else if (pg == PG_ARP && ui.sect[PG_ARP] == AP_SONG) ui.song_cur = (uint8_t)clampi((int32_t)ui.song_cur + st[6], 0, (int32_t)song_len() < (int32_t)SONG_ROWS ? (int32_t)song_len() : (int32_t)SONG_ROWS - 1);
        else if (pg == PG_GLO) { S.theme = (uint8_t)clampi((int32_t)S.theme + st[6], 0, NTHEME - 1); w8_theme_rnd = w8_theme_rnd * 1664525u + 1013904223u + fm1_ms; set_touch(); }
        else if (pg == PG_MOD && ui.sect[PG_MOD] < 4u) { P.lfo[ui.sect[PG_MOD]].restart = (uint8_t)(st[6] > 0); ch = 1; }
        else if (pg == PG_HOME) { ui.trk = (uint8_t)clampi((int32_t)ui.trk + st[6], 0, (int32_t)NT - 1); }
    }
    for (k = 0; k < 4u; k++) {
        kp_t p;
        if (!st[2u + k]) continue;
        if (pg == PG_SEQ && ui.held_key != 0xFFu && ui.sect[PG_SEQ] != 1u && ui.sect[PG_SEQ] != 3u) {   /* a held step: turning a knob edits it (and wakes an empty one) */
            ws_step_t *e = w8_cur_step();
            ui.held_edit = 1;
            if (!e->vel && !(ui.sect[PG_SEQ] == 0u && k == (trk_chord(ui.trk) ? 2u : 1u))) {   /* not for VELOCITY itself */ e->vel = 100; e->prob = 100; if (!e->note) e->note = (uint8_t)step_note(ui.trk); }
        }
        p = knob(pg, ui.sect[pg], k);
        if (p.fmt == F_NONE) continue;
        if (p.fmt == F_TMPL) {                   /* the template only changes once it is confirmed */
            uint32_t to = (uint32_t)clampi((int32_t)P.tmpl + (st[2u + k] > 0 ? 1 : -1), 0, TP_N - 1);
            if (to != P.tmpl) { ui.tpl_pick = (uint8_t)to; ui.ov = OV_TPL; return; }
            continue;
        }
        if (pg == PG_SEQ && ui.held_key != 0xFFu && !rq.run) { ui.aud_trk = ui.trk; ui.edit_ms = fm1_ms; ui.aud_note = w8_cur_step()->note; }   /* an edited step plays once the knob rests */
        {
            int32_t d = st[2u + k], span = p.hi - p.lo;
            if (ui.oct_down) { ui.oct_used = 1; d *= p.fmt == F_LEN || p.fmt == F_NOTE ? 4 : span >= 50 ? 10 : span >= 20 ? 4 : 1; }          /* OCT held: big steps */
            if (kp_rev(&p)) d = -d;
            if (p.fmt == F_PAT) { pat_pick((uint32_t)clampi((int32_t)(pat_req < NPAT ? pat_req : P.cur_pat) + d, 0, NPAT - 1)); continue; }
            if (p.fmt == F_ROW) { ui.song_cur = (uint8_t)clampi((int32_t)ui.song_cur + d, 0, (int32_t)song_len() < (int32_t)SONG_ROWS ? (int32_t)song_len() : (int32_t)SONG_ROWS - 1); continue; }
            if (p.fmt == F_MDST) {                   /* in the page's order; on TRACK only what the track's engine has */
                mslot_t *m = mx_slot();
                int gl = ui.sect[PG_MOD] == MX_GLOB;
                const uint8_t *ord = gl ? MD_GORD : MD_TORD;
                int32_t no = gl ? (int32_t)sizeof MD_GORD : (int32_t)sizeof MD_TORD, at = 0, j, way = d > 0 ? 1 : -1;
                for (j = 0; j < no; j++) if (ord[j] == m->dst) at = j;
                for (d = iabs(d); d; d--) { int32_t z = at + way; while (z >= 0 && z < no && !gl && !md_ok(ord[z], m->trk)) z += way; if (z < 0 || z >= no) break; at = z; }
                m->dst = ord[at];
            } else kp_set(&p, kp_get(&p) + d);
            if (p.fmt == F_ARM && !P.arp_mode) arp_clear();
            if (p.fmt == F_MPRE) mpre_apply(P.mpre);
            if (p.fmt == F_MSYNC) { set_touch(); if (S.msync_off) rq.ext = 0; toast(S.msync_off ? "MIDI CLOCK, START, STOP: IGNORED" : "MIDI CLOCK, START, STOP: FOLLOWED"); }
            if (p.fmt == F_USB) { usb_apply(); set_touch(); toast(S.usb8 ? "USB: TRACKS 1-8, NO EFFECTS" : "USB: THE STEREO MIX"); }
            if (pg == PG_SEQ && w8_cur_step()->vel && !w8_cur_step()->note) w8_cur_step()->note = (uint8_t)step_note(ui.trk);
        }
        if (p.fmt == F_LEDS) set_touch();
        if (pg == PG_GLO && ui.sect[PG_GLO] == 1u) { if (k == 0u) w8_theme_rnd = w8_theme_rnd * 1664525u + 1013904223u + fm1_ms; set_touch(); }
        if (pg == PG_GLO && ui.sect[PG_GLO] == 3u) set_touch();
        if (pg == PG_SOUND && S.preview) { ui.aud_trk = ui.trk; ui.edit_ms = fm1_ms; ui.aud_note = key_note[ui.trk]; }   /* PREVIEW: at the last note played */
        if (ui.rec_arm && rq.run) {                  /* recording: remember which sound parameter is being turned */
            const void *f = p.u ? (const void *)p.u : (const void *)p.s;
            uint32_t id = f >= (const void *)&P.kit[ui.trk] && f < (const void *)(&P.kit[ui.trk] + 1) ? w8_lock_id(&P.kit[ui.trk], f) : fx_lock_id(f);
            if (id) { ui.rec_id = (uint8_t)id; ui.rec_ms = fm1_ms; ui.rec_mask[ui.trk][id >> 5] |= 1u << (id & 31u); }
            if (id > NLOCKDEF) fx_own[id - NLOCKDEF - 1u] = 0xFF;                      /* the knob is heard now, whatever a step had locked */
        }
        ch = 1;
    }
    if (ch) {
        if (PAT.t[ui.trk].len < 1u) PAT.t[ui.trk].len = 1;
        if (ui.cur >= PAT.t[ui.trk].len) ui.cur = (uint8_t)(PAT.t[ui.trk].len - 1u);
        changed();
    }
}

/* MIDI in: clock, start / stop / continue; notes 36..43 play tracks 1-8, other notes play the track in view */
static uint32_t ext_ms;
static void ext_tempo(uint32_t at)                       /* MIDI clock in: its tempo, from when the clocks came in, two beats at a time */
{
    if (!rq.ext) { ext_t0 = at; ext_n = 0; return; }
    if (++ext_n >= 48u) {
        uint32_t dt = at - ext_t0;
        if (dt >= 200u && dt <= 3000u) {                 /* 40..600 BPM; anything else is a gap, not a tempo */
            uint32_t b10 = (1200000u + dt / 2u) / dt;
            ext_bpm10 = ext_bpm10 && (b10 > ext_bpm10 ? b10 - ext_bpm10 : ext_bpm10 - b10) < 30u ? (ext_bpm10 * 3u + b10 + 2u) / 4u : b10;
        }
        ext_t0 = at; ext_n = 0;
    }
}
static void midi_take(uint32_t pkt)
{
    uint32_t st = pkt >> 8 & 0xFFu, d1 = pkt >> 16 & 0x7Fu, d2 = pkt >> 24 & 0x7Fu;
    uint32_t ch = st & 0x0Fu;
    if (st >= 0xF8u && S.msync_off) return;                      /* MIDI SYNC off: a sound module, its own clock */
    if (st == 0xF8u) { ext_tempo(mi_at); ext_ms = fm1_ms; rq.ext = 1; rq.ext_ticks++; }
    else if (st == 0xFAu) set_run(1);
    else if (st == 0xFBu) rq.run = 1;
    else if (st == 0xFCu) set_run(0);
    else if (st < 0xF0u && ch < NT) {                            /* channels 1 to 8: the tracks, note on and off */
        uint32_t ty = st & 0xF0u;
        if (ty == 0x90u && d2) { midi_note_put(ch, d1, d2); if (P.kit[ch].eng) { key_note[ch] = (uint8_t)d1; key_ms[ch] = fm1_ms; } }
        else if (ty == 0x80u || ty == 0x90u) midi_note_put(ch, d1, 0);
        else if (ty == 0xB0u && (d1 == 120u || d1 == 123u)) midi_note_put(0xFFu, 0, 0);     /* all sound off, all notes off */
    }
    else if ((st & 0xF0u) == 0xB0u && (d1 == 120u || d1 == 123u)) midi_note_put(0xFFu, 0, 0);
    else if ((st & 0xF0u) == 0x90u && d2) {                      /* channels 9 to 16: notes 36 to 43 play the tracks, others the track in view */
        if (d1 >= 36u && d1 < 36u + NT) { rq.aud_note[d1 - 36u] = 0; rq.aud_vel[d1 - 36u] = (uint8_t)d2; rq.aud |= (uint8_t)(1u << (d1 - 36u)); }
        else if (P.arp_mode) arp_key(d1, 1);
        else { rq.aud_note[ui.trk] = (uint8_t)d1; rq.aud_vel[ui.trk] = (uint8_t)d2; rq.aud |= (uint8_t)(1u << ui.trk); }
    } else if ((st & 0xF0u) == 0x90u || (st & 0xF0u) == 0x80u) { if (P.arp_mode && !(d1 >= 36u && d1 < 36u + NT)) arp_key(d1, 0); }
}
/* power-on: the settings, then the last project saved or loaded (skip = the last start failed, or SAVE held: the default
 * project, so a save that crashes cannot lock the FM-1 in a loop). The sequencer waits for PLAY. */
static uint8_t boot_note;
static void ui_boot(int skip)
{
    uint32_t k;
    w8_theme_rnd ^= fm1_ms * 2654435761u;
    set_load();
    fs_scan();
    if (!skip) (void)old_take();                     /* the projects of 0.7.5, once */
    patches_load();
    if (!skip) defaults_first_boot();                /* a new FM-1: the starter project and the default patches */
    proj_starter();
    boot_note = skip ? 1 : 0;
    if (!skip) (void)proj_load(S.slot);
    ui.seen_pat = P.cur_pat;
    proj_sanitize();
    for (k = 0; k < 27u; k++)
        ui.held_trk[k] = 0xFF;
    ui.last_black = 0xFF;
    seq_restart();
    changed();
}
static void rec_poll(void)                               /* each hit on the selected track, while a knob is being turned, writes its lock */
{
    uint32_t t = ui.trk;
    if (!ui.rec_arm) return;
    if (w8_hit_n[t] != ui.rec_seen[t]) {
        ui.rec_seen[t] = w8_hit_n[t];
        if (ui.rec_id && fm1_ms - ui.rec_ms < 1500u) w8_lock_put(t, w8_hit_step[t], ui.rec_id, ui.rec_id > NLOCKDEF ? (*fx_par(ui.rec_id - NLOCKDEF - 1u) * 127u + fx_hi(ui.rec_id - NLOCKDEF - 1u) / 2u) / fx_hi(ui.rec_id - NLOCKDEF - 1u) : w8_lock_val(&P.kit[t], ui.rec_id));
    }
}
static void ui_frame_logic(void)
{
    if (song_done) { song_done = 0; rq.run = 1; set_run(0); toast("THE END"); }       /* the song's last row has played (ON END) */
    if (ui.seen_pat != P.cur_pat) {                  /* another pattern: the cursor stays on a step it has; a hit of the old one takes no lock here */
        uint32_t t;
        ui.seen_pat = P.cur_pat;
        for (t = 0; t < NT; t++) ui.rec_seen[t] = w8_hit_n[t];
        if (ui.cur >= PAT.t[ui.trk].len) ui.cur = (uint8_t)(PAT.t[ui.trk].len ? PAT.t[ui.trk].len - 1u : 0u);
        ui.spage = (uint8_t)(ui.cur / 16u);
        rates_update();
    }
    rq.rec = ui.rec_arm;
    if (ui.song_cur > song_len()) ui.song_cur = (uint8_t)song_len();
    rec_poll();
    if (ui.hot >= 0 && fm1_ms - ui.hot_ms > 1500u)
        ui.hot = -1;
    if (ui.sel_down && !ui.sel_used && ui.ov == OV_NONE && fm1_ms - ui.sel_ms > 500u)
        ui.ov = OV_SEL;                          /* SEL held alone: the list */
    if (ui.aud_trk != 0xFFu && fm1_ms - ui.edit_ms > 350u) {     /* an edited sound plays once the knob rests (stopped) */
        if (!rq.run) { rq.aud_note[ui.aud_trk] = ui.aud_note; rq.aud_chord = ui.aud_note && trk_chord(ui.aud_trk) ? (uint8_t)(w8_cur_step()->flags >> WS_F_CHORD_SHIFT) : 0u; rq.aud |= (uint8_t)(1u << ui.aud_trk); }
        ui.aud_note = 0;
        ui.aud_trk = 0xFF;
    }
    if (set_dirty && fm1_ms - set_dirty_ms > 2000u && !rq.run)
        set_save();
}

/* ---- the RESON8 link: the companion app (a web page, Web MIDI) saves and brings back whole projects and sound patches over USB MIDI SysEx.
 * A message: F0 7D 52 38 (7D: the non-commercial ID; "R8"), then 7-bit packed bytes (ota_pack7): command, sequence, its arguments. Each gets one
 * answer, the command + 0x40, the same sequence, a status, then its data; the app sends the next only then. A project goes as the bytes it is stored
 * as (pj_write's form, which every later version reads); a patch as its record (patch_t). Projects come in only while the FM-1 is stopped. */
enum { LK_HELLO = 1, LK_PINFO, LK_FREAD, LK_WBEGIN, LK_WDATA, LK_WEND, LK_PGET, LK_PPUT, LK_PSAVE };
enum { LK_OK, LK_BAD, LK_BUSY, LK_FULL, LK_FAIL, LK_NONE, LK_ORDER };
#define LK_CHUNK 512u
static uint8_t lk_in[600], lk_out[16 + LK_CHUNK], lk_wire[8 + (16 + LK_CHUNK) * 8u / 7u + 2u];
static uint32_t crc32_up(uint32_t c, const uint8_t *p, uint32_t n)                /* crc32() a piece at a time: start ~0, end ~c */
{
    uint32_t k;
    while (n--) { c ^= *p++; for (k = 0; k < 8u; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u))); }
    return c;
}
static uint32_t lk_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint8_t *lk_p32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); return p + 4; }
static void lk_send(uint32_t n)
{
    uint32_t w = 0;
    lk_wire[w++] = 0xF0; lk_wire[w++] = 0x7D; lk_wire[w++] = 0x52; lk_wire[w++] = 0x38;
    w += ota_pack7(lk_out, n, lk_wire + w);
    lk_wire[w++] = 0xF7;
#if FELUCCA_OTA
    (void)ota_wire_send(lk_wire, w);
#endif
}
static uint32_t lk_fsize(uint32_t id)                    /* a stored file's length: its parts are full but the last */
{
    int s = fs_find(id, 0);
    fs_head_t h;
    uint32_t parts, last;
    if (s < 0) return 0;
    parts = fs_map[s].parts;
    s = fs_find(id, parts - 1u);
    if (s < 0 || st_read(fs_addr((uint32_t)s), &h, sizeof h) || h.len > FS_PAY) return 0;
    last = h.len;
    return (parts - 1u) * FS_PAY + last;
}
static void lk_abort(void) { if (lk.on) { lk.on = 0; fs_scan(); } }   /* a project half in: its sectors go back (the old one is still whole) */
static void lk_frame(const uint8_t *fp, uint32_t fn)
{
    uint32_t n, cmd, st = LK_OK, o = 3;
    const uint8_t *a;
    if (fn < 5u || fp[1] != 0x52u || fp[2] != 0x38u) return;
    n = ota_unpack7(fp + 3, fn - 3u, lk_in, sizeof lk_in);
    if (n < 2u) return;
    cmd = lk_in[0]; a = lk_in + 2; n -= 2u;
    lk_out[0] = (uint8_t)(cmd | 0x40u); lk_out[1] = lk_in[1];
    switch (cmd) {
    case LK_HELLO: {                                     /* who it is, what it holds */
        static const char V[] = AX_VERSION;
        uint32_t i;
        for (i = 0; i < 12u; i++) lk_out[o++] = i < sizeof V - 1u ? (uint8_t)V[i] : 0;
        lk_out[o++] = NPROJ; lk_out[o++] = NPATCH;
        lk_p32(lk_out + o, proj_used()); o += 4;
        lk_out[o++] = (uint8_t)S.slot; lk_out[o++] = rq.run ? 1u : 0u;
        lk_out[o++] = (uint8_t)sizeof(patch_t); lk_out[o++] = (uint8_t)fs_free();
        lk_out[o++] = 1;                                 /* the link's version */
        break; }
    case LK_PINFO: {                                     /* a project: patterns, tempo, length */
        uint32_t np = 0, bpm = 0, id = n ? a[0] : 0xFFu;
        if (id >= NPROJ || !proj_peek(id, &np, &bpm)) { st = LK_NONE; break; }
        lk_out[o++] = (uint8_t)np; lk_out[o++] = (uint8_t)bpm;
        lk_p32(lk_out + o, lk_fsize(id)); o += 4;
        break; }
    case LK_FREAD: {                                     /* a piece of a stored project */
        uint32_t id = a[0], at, k, size;
        if (n < 7u || id >= NPROJ) { st = LK_BAD; break; }
        at = lk_u32(a + 1); k = (uint32_t)a[5] | (uint32_t)a[6] << 8;
        size = lk_fsize(id);
        if (!size) { st = LK_NONE; break; }
        if (k > LK_CHUNK) k = LK_CHUNK;
        if (at > size) at = size;
        if (k > size - at) k = size - at;
        lk_p32(lk_out + o, at); o += 4;
        while (k) {
            uint32_t part = at / FS_PAY, in = at % FS_PAY, m = FS_PAY - in;
            int s = fs_find(id, part);
            if (m > k) m = k;
            if (s < 0 || st_read(fs_addr((uint32_t)s) + FS_HEAD + in, lk_out + o, m)) { st = LK_FAIL; o = 3; break; }
            o += m; at += m; k -= m;
        }
        break; }
    case LK_WBEGIN: {                                    /* a project to come: where, how long, its crc */
        uint32_t id = a[0], total, parts;
        lk_abort();
        if (n < 9u || id >= NPROJ) { st = LK_BAD; break; }
        if (rq.run) { st = LK_BUSY; break; }
        if (!flash_ok) { st = LK_FAIL; break; }
        total = lk_u32(a + 1);
        if (total < sizeof(pj_head_t) + 64u || total > 40u * FS_PAY) { st = LK_BAD; break; }
        parts = (total + FS_PAY - 1u) / FS_PAY;
        if (parts > fs_free()) { st = LK_FULL; break; }
        memset(&fw, 0, sizeof fw);
        fw.id = (uint8_t)id; fw.seq = fs_seq++; fw.parts = parts;
        lk.on = 1; lk.id = (uint8_t)id; lk.at = 0; lk.total = total; lk.want = lk_u32(a + 5); lk.crc = 0xFFFFFFFFu; lk.ms = fm1_ms;
        break; }
    case LK_WDATA: {                                     /* the next piece, in order */
        uint32_t at;
        if (!lk.on) { st = LK_ORDER; break; }
        if (n < 4u) { st = LK_BAD; break; }
        at = lk_u32(a); a += 4; n -= 4u;
        if (at != lk.at || n > lk.total - lk.at) { st = LK_ORDER; break; }
        if (!at) {                                       /* the head says it is a project */
            pj_head_t h;
            memcpy(&h, a, sizeof h);
            if (n < sizeof h || h.ver != 1u || h.plen < 64u || h.plen > 8192u || h.npat > NPAT || (uint32_t)__builtin_popcount(h.mask) != h.npat) { lk_abort(); st = LK_BAD; break; }
        }
        lk.crc = crc32_up(lk.crc, a, n);
        fw_put(a, n);
        lk.at += n; lk.ms = fm1_ms;
        if (fw.err) { lk_abort(); st = LK_FAIL; }
        break; }
    case LK_WEND: {                                      /* all of it: checked, kept, the older version let go */
        if (!lk.on || lk.at != lk.total) { lk_abort(); st = LK_ORDER; break; }
        if (~lk.crc != lk.want) { lk_abort(); st = LK_BAD; break; }
        if (fw.n && !fw.err) fw_flush();
        lk.on = 0;
        if (fw.err || fw.part != fw.parts) { fs_scan(); st = LK_FAIL; break; }
        fs_drop(lk.id, fw.seq);
        if (!fr_open(lk.id)) { st = LK_FAIL; break; }
        if (lk.id == S.slot) proj_load(S.slot);          /* the one in hand: the FM-1 holds what came */
        toast("PROJECT RECEIVED");
        break; }
    case LK_PGET: {                                      /* a patch: what it is, then its record */
        uint32_t k = n ? a[0] : 0xFFu;
        if (k >= NPATCH) { st = LK_BAD; break; }
        lk_out[o++] = PT[k].used == 0xA5u; lk_out[o++] = PT[k].role; lk_out[o++] = PT[k].p.eng;
        memcpy(lk_out + o, PT[k].name, PT_NAME); o += PT_NAME;
        memcpy(lk_out + o, &PT[k], sizeof(patch_t)); o += (uint32_t)sizeof(patch_t);
        break; }
    case LK_PPUT: {                                      /* a patch into a place (not kept until PSAVE); an empty record clears it */
        uint32_t k = n ? a[0] : 0xFFu;
        patch_t q;
        if (k >= NPATCH || n != 1u + sizeof(patch_t)) { st = LK_BAD; break; }
        memcpy(&q, a + 1, sizeof q);
        if (q.used != 0xA5u) { memset(&PT[k], 0, sizeof PT[k]); break; }
        q.role %= NT; kit_sanitize(&q.p);
        q.name[PT_NAME] = 0; q.name[PT_NAME + 1u] = 0;
        { uint32_t i; for (i = 0; i < PT_NAME && q.name[i]; i++) if (q.name[i] < 32 || q.name[i] > 'Z') q.name[i] = ' '; }
        if (!q.name[0]) pt_autoname(q.name, &q.p, q.role);
        PT[k] = q;
        break; }
    case LK_PSAVE: {                                     /* the patch bank, kept */
        int rc;
        lk_abort();
        rc = fs_save(FS_PATCHES, pt_write);
        st = rc == SV_OK ? LK_OK : rc == SV_FULL ? LK_FULL : LK_FAIL;
        if (st == LK_OK) toast("PATCHES RECEIVED");
        break; }
    default: st = LK_BAD;
    }
    lk_out[2] = (uint8_t)st;
    lk_send(st == LK_OK ? o : 3u);
}
static void lk_poll(void) { if (lk.on && fm1_ms - lk.ms > 4000u) lk_abort(); }   /* the app went away mid-project */
