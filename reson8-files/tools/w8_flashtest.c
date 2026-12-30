/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8: the project and settings storage, run against a model of the FM-1's flash that enforces the real rules
 * (4 KiB sectors, erase before programming, bits only go from 1 to 0). Not AX_HOST: the real st_ code paths run.
 *   gcc -O1 -Ifirmware/src -o w8_flashtest tools/w8_flashtest.c -lm && ./w8_flashtest [flash-0.7.5.bin projects-0.7.5.ref] */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define AX_POOL
#define AX_VERSION "v0.1.0"
static volatile uint32_t fm1_ms, eng_us_last = 1100;
static volatile uint8_t eng_run = 1;
static void fm1_wdt_feed(void) {}
static int flash_ok = 1;
static uint8_t FL[0x100000];
static unsigned violations, erases, progs;
static uint32_t lo = 0xFFFFFFFFu, hi;
static int die = -1;                             /* power fails after this many flash operations */
static int st_read(uint32_t a, void *b, uint32_t n) { if (a + n > sizeof FL) return 1; memcpy(b, FL + a, n); return 0; }
static int st_erase(uint32_t a)
{
    if (!die) return 0; if (die > 0) die--;
    if (a & 0xFFFu || a >= sizeof FL) { violations++; return 1; }
    memset(FL + a, 0xFF, 0x1000); erases++;
    if (a < lo) lo = a; if (a + 0x1000 > hi) hi = a + 0x1000;
    return 0;
}
static int st_prog(uint32_t a, const void *b, uint32_t n)
{
    uint32_t i; const uint8_t *p = b;
    if (!die) return 0; if (die > 0) { die--; if (!die) n /= 2; }          /* the last one is cut off half way */
    if (a + n > sizeof FL) { violations++; return 1; }
    for (i = 0; i < n; i++) { if ((FL[a + i] & p[i]) != p[i]) { violations++; return 1; } FL[a + i] &= p[i]; }
    progs++;
    if (a < lo) lo = a; if (a + n > hi) hi = a + n;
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

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static ws_pattern_t BK[NPAT];
static proj_t PK;
static void fill(uint32_t seed, uint32_t n)                  /* n patterns, with locks, chords and odd lengths */
{
    uint32_t i, q;
    proj_default(); P.seed = seed; P.bpm = (uint8_t)(60 + seed % 150); w8_set_template(seed & 1u);
    for (i = 0; i < n; i++) { pat_point(i); P.seed = seed * 31u + i; w8_run_what(1, WG_ALL, 0); for (q = 0; q < 12; q++) w8_lock_put(q % 8u, q * 3u, 1u + q, 10u + q); }
    for (i = 0; i < 6; i++) { P.song[i][0] = (uint8_t)(1u + (seed + i) % NPAT); P.song[i][1] = (uint8_t)(1u + i); }
    P.arp_mode = AR_UPDN; P.arp_oct = 3; pat_point(seed % n);
    proj_sanitize();                                         /* as a load leaves it: nothing on empty steps */
}
static void keep(void) { memcpy(BK, BANK, sizeof BK); PK = P; }
static int same(void) { return !memcmp(BK, BANK, sizeof BK) && !memcmp(&PK, &P, sizeof P) && w8_pat == &BANK[P.cur_pat]; }

/* the link, as the companion app drives it: a message in, its answer out */
static uint8_t lkr[1024]; static uint32_t lkrn;
static uint32_t lk_do(uint32_t cmd, const uint8_t *arg, uint32_t n)
{
    static uint8_t raw[700], fr[900]; static uint8_t seq;
    uint32_t w = 3; raw[0] = (uint8_t)cmd; raw[1] = ++seq; memcpy(raw + 2, arg, n);
    fr[0] = 0x7D; fr[1] = 0x52; fr[2] = 0x38; w += ota_pack7(raw, n + 2u, fr + 3);
    lkh_wn = 0; lk_frame(fr, w);
    if (lkh_wn < 6u) return 0xFF;
    lkrn = ota_unpack7(lkh_wire + 4, lkh_wn - 5u, lkr, sizeof lkr);
    if (lkr[0] != (cmd | 0x40u) || lkr[1] != seq) return 0xFE;
    return lkr[2];
}
static uint32_t lk_get(uint32_t id, uint8_t *out)       /* a whole project, read in pieces */
{
    uint8_t a[8]; uint32_t at = 0, size;
    a[0] = (uint8_t)id; if (lk_do(LK_PINFO, a, 1)) return 0; size = lk_u32(lkr + 5);
    while (at < size) { a[0] = (uint8_t)id; lk_p32(a + 1, at); a[5] = 0; a[6] = 2; if (lk_do(LK_FREAD, a, 7) || lk_u32(lkr + 3) != at) return 0; memcpy(out + at, lkr + 7, lkrn - 7u); at += lkrn - 7u; }
    return size;
}
static uint32_t lk_put(uint32_t id, const uint8_t *in, uint32_t size, uint32_t crc)
{
    uint8_t a[16 + 512]; uint32_t at = 0, st;
    a[0] = (uint8_t)id; lk_p32(a + 1, size); lk_p32(a + 5, crc); if ((st = lk_do(LK_WBEGIN, a, 9))) return st;
    while (at < size) { uint32_t k = size - at > 512u ? 512u : size - at; lk_p32(a, at); memcpy(a + 4, in + at, k); if ((st = lk_do(LK_WDATA, a, 4 + k))) return st; at += k; }
    return lk_do(LK_WEND, a, 0);
}
int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--device")) {     /* the companion app's tests: an FM-1 on stdin/stdout, a SysEx in hex a line */
        static char line[4096]; uint32_t k;
        flash_ok = 1; fs_scan();
        fill(5, 4); proj_save(0); fill(9, 12); proj_save(4); fill(13, 2); proj_save(17); S.slot = 4;
        memset(PT, 0, sizeof PT); for (k = 0; k < 6u; k++) { PT[k * 3u].used = 0xA5u; PT[k * 3u].role = (uint8_t)k; PT[k * 3u].p = P.kit[k]; pt_autoname(PT[k * 3u].name, &PT[k * 3u].p, k); } fs_save(FS_PATCHES, pt_write);
        while (fgets(line, sizeof line, stdin)) {
            static uint8_t fr[2048]; uint32_t n = 0, i, v;
            if (!strncmp(line, "RUN", 3)) { rq.run = line[3] == '1'; continue; }
            for (i = 0; line[i] && line[i + 1] && sscanf(line + i, "%2x", &v) == 1; i += 2) fr[n++] = (uint8_t)v;
            lkh_wn = 0; if (n > 2 && fr[0] == 0xF0) lk_frame(fr + 1, n - 2u);
            for (i = 0; i < lkh_wn; i++) printf("%02X", lkh_wire[i]); printf("\n"); fflush(stdout);
        }
        return 0;
    }
    uint32_t i, k, full, n, bad;
    memset(FL, 0xFF, sizeof FL);
    core_reset(); master_init(); ui_boot(0);
    CHECK(P.magic == PROJ_MAGIC && P.bpm == 156 && pat_used(&BANK[9]) && !pat_used(&BANK[10]) && S.slot == 0, "a blank flash starts with the starter project");
    CHECK(proj_used() == 1u && fs_find(FS_PATCHES, 0) >= 0 && PT[0].used == 0xA5u && !strcmp(PT[11].name, "MONO 1"), "and keeps it as P1, with the default patches");
    { proj_t pk = P; proj_default(); CHECK(proj_load(0) && !memcmp(&pk, &P, sizeof P), "P1 is the starter, as it was in hand"); }
    { uint32_t u = proj_used(); ui_boot(0); CHECK(proj_used() == u && P.bpm == 156, "a second start writes nothing again"); }
    memset(FL, 0xFF, sizeof FL); fs_scan(); memset(PT, 0, sizeof PT);      /* the rest starts from an empty store */
    CHECK(proj_used() == 0 && fs_free() == FS_N, "nothing is used in an empty store");
    fill(7, 5); keep();
    CHECK(proj_save(3) == SV_OK, "save"); CHECK(violations == 0, "flash rules while saving (%u)", violations);
    CHECK(lo >= 0x97000u && hi <= 0xE0000u, "only the store was touched: %05X .. %05X", lo, hi);
    CHECK(proj_used() == 8u, "only project 4 is there");
    proj_default(); CHECK(proj_load(3) && same(), "it comes back bit for bit");
    { uint32_t np, bp; CHECK(proj_peek(3, &np, &bp) && np == 5 && bp == P.bpm, "peek: %u patterns, %u bpm", np, bp); }
    CHECK(!proj_load(5) && same(), "an empty place is refused and changes nothing");
    { int s = fs_find(3, 0); FL[fs_addr((uint32_t)s) + 400] ^= 0x41; CHECK(!proj_load(3) && same(), "a damaged project is refused"); FL[fs_addr((uint32_t)s) + 400] ^= 0x41; CHECK(proj_load(3), "repaired"); }
    n = fs_free(); CHECK(proj_save(3) == SV_OK && fs_free() == n && proj_load(3) && same(), "saving again takes no more room");
    fs_scan(); CHECK(fs_free() == n && proj_used() == 8u && proj_load(3) && same(), "the same after a restart");
    /* 32 projects, each its own */
    for (i = 0; i < NPROJ; i++) { fill(50 + i, 1 + i % 3); CHECK(proj_save(i) == SV_OK, "save project %u", i); }
    fs_scan(); CHECK(proj_used() == 0xFFFFFFFFu, "all 32 there");
    for (i = 0; i < NPROJ; i++) { fill(50 + i, 1 + i % 3); keep(); CHECK(proj_load(i) && same(), "project %u comes back as itself", i); }
    printf("32 projects of 1-3 generated patterns leave %u of %u sectors free\n", fs_free(), FS_N);
    /* the worst pattern there can be, sixteen times; and a store that is full says so and loses nothing */
    for (i = 0; i < NPROJ; i++) proj_delete(i);
    CHECK(fs_free() == FS_N, "deleting gives all of it back");
    fill(9, 16); CHECK(proj_save(0) == SV_OK, "16 patterns"); printf("a project with 16 generated patterns takes %u KB\n", (FS_N - fs_free()) * 4u);
    for (k = 0; k < NPAT; k++) { uint32_t t, s; for (t = 0; t < NT; t++) { BANK[k].t[t].len = 64; for (s = 0; s < 64; s++) { BANK[k].t[t].step[s].vel = 99; BANK[k].t[t].step[s].note = (uint8_t)(1 + s); BANK[k].t[t].step[s].lock = (uint8_t)(s % 32u); } for (s = 1; s < 32; s++) { BANK[k].t[t].lock[s].p[0] = 5; BANK[k].t[t].lock[s].v[0] = (uint8_t)s; } } }
    proj_sanitize(); keep(); CHECK(proj_save(1) == SV_OK && proj_load(1) && same(), "every step of every track of 16 patterns"); full = FS_N - fs_free(); printf("with the fullest project there can be: %u of %u sectors used\n", full, FS_N);
    for (i = 2; i < 8 && proj_save(i) == SV_OK; i++) ; CHECK(i < 8 && proj_save(i) == SV_FULL && !(proj_used() >> i & 1u), "a full store says so"); CHECK(proj_load(1) && same() && proj_load(0), "and loses nothing");
    for (i = 0; i < NPROJ; i++) proj_delete(i);
    /* power lost at every single flash operation of a save: the old project or the new one, never neither */
    fill(21, 6); keep(); proj_save(2); { static uint8_t snap[sizeof FL]; static ws_pattern_t B2[NPAT]; static proj_t P2; uint32_t olds = 0, news = 0; memcpy(snap, FL, sizeof FL); fill(22, 7); memcpy(B2, BANK, sizeof B2); P2 = P;
      for (bad = 0, i = 0; i < 60; i++) { memcpy(FL, snap, sizeof FL); fs_scan(); memcpy(BANK, B2, sizeof B2); P = P2; pat_point(P.cur_pat); die = (int)i; (void)proj_save(2); die = -1; fs_scan(); proj_default();
        if (!proj_load(2)) bad++; else if (same()) olds++; else if (!memcmp(BANK, B2, sizeof B2) && !memcmp(&P, &P2, sizeof P2)) news++; else bad++; }
      CHECK(!bad, "power cuts that lost a project: %u", bad); printf("power cut at each of 60 points in a save: the old project %u times, the new one %u times, lost %u\n", olds, news, bad); }
    /* patches */
    memset(FL, 0xFF, sizeof FL); ui_boot(0); memset(FL, 0xFF, sizeof FL); fs_scan(); memset(PT, 0, sizeof PT); ui.trk = 2; P.kit[2].fold = 44; ui.page = PG_SOUND; sv_open(); CHECK(ui.ov == OV_PATCH && ui.pt_slot == 0, "SAVE on SOUND: the patches"); pt_do(); nm_do(); CHECK(PT[0].used == 0xA5u && ui.ov == OV_NONE, "patch saved");
    { int32_t st[16] = {0}; w8_set_template(TP_6DRUM_2VA); ui.trk = 7; P.kit[7].va_sus = 33; sv_open(); CHECK(ui.pt_slot == 1, "the next free one"); pt_do(); nm_do(); memset(PT, 0, sizeof PT); fs_scan(); patches_load(); CHECK(PT[0].p.fold == 44 && PT[1].p.va_sus == 33 && PT[1].p.eng == 1, "both back after a restart");
      ui.trk = 0; P.kit[0].fold = 1; P.kit[0].pan = -9; sv_open(); st[5] = 1; ui.pt_slot = 127; ui_knobs(st); st[5] = 0; st[2] = -1; ui_knobs(st); CHECK(ui.pt_slot == 0 && P.kit[0].fold == 44 && P.kit[0].pan == -9, "LOAD walks past the VA patch and is heard at once, the pan stays"); sv_cancel(); CHECK(P.kit[0].fold == 1, "HOME puts the sound back");
      sv_open(); st[2] = 0; st[5] = 1; ui.pt_slot = 0; ui_knobs(st); pt_do(); CHECK(P.kit[0].fold == 44 && ui.ov == OV_NONE, "SEL keeps it"); w8_do_undo(); CHECK(P.kit[0].fold == 1, "and undo takes it back"); }
    {   /* a bank written by 0.8.0: no names */
        static patch_t k2[2]; uint32_t n2 = 2; k2[0] = PT[0]; k2[1] = PT[1];
        memset(&fw, 0, sizeof fw); fw.id = FS_PATCHES; fw.parts = 1; fw.seq = fs_seq++; fw_put(&n2, 4); fw_put(&k2[0], 64); fw_put(&k2[1], 64); fw_flush(); fs_scan(); patches_load();
        CHECK(PT[0].p.fold == 44 && PT[1].p.va_sus == 33 && !strcmp(PT[0].name, "HAT 1") && !strcmp(PT[1].name, "POLY 1") && !PT[2].used, "0.8.0 patches come over and get names: %s, %s", PT[0].name, PT[1].name);
    }
    /* settings */
    S.theme = 2; S.accent = 7; S.light = 1; S.btn_off = 1; S.slot = 29; set_save(); memset(&S, 0, sizeof S); set_loaded = 0; set_load();
    CHECK(S.theme == 2 && S.accent == 7 && S.light == 1 && S.btn_off == 1 && S.slot == 29, "settings round trip");
    FL[0xCF000 + 2] ^= 0x10; set_loaded = 0; set_load(); CHECK(S.theme == 0 && S.slot == 0, "damaged settings fall back to defaults");
    /* an FM-1 that comes from 0.7.5, with fifteen projects saved by that very version */
    if (argc > 2) {
        static uint8_t ref[15][7400]; FILE *f = fopen(argv[1], "rb"), *g = fopen(argv[2], "rb"); uint32_t got = 0, cut; static uint8_t snap[sizeof FL];
        CHECK(f && g && fread(snap, 1, sizeof snap, f) == sizeof snap && fread(ref, 7400, 15, g) == 15, "the 0.7.5 image");
        for (cut = 0; cut < 4; cut++) {                       /* straight through; and with the power cut in the middle of it three times */
            memcpy(FL, snap, sizeof FL); set_loaded = 0; memset(&S, 0, sizeof S); set_load(); if (cut) { die = (int)cut * 37; ui_boot(0); die = -1; } ui_boot(0);
            CHECK(S.slot == 6 && S.theme == 2 && !S.light && P.bpm == 96, "its settings, and the last project loaded (%u bpm)", P.bpm); CHECK(proj_used() == 0xFFEFu, "projects there: %08X", proj_used());
            for (bad = 0, k = 0, i = 0; i < 16; i++) { const ws_pattern_t *o; uint32_t t, s; if (i == 4) continue; o = (const ws_pattern_t *)(ref[k] + 4);
                if (!proj_load(i)) { bad++; k++; continue; } if (memcmp(&P.kit, ref[k] + 6764, __builtin_offsetof(proj_t, gen_what) - 4)) bad++; if (memcmp(P.lfo, ref[k] + 6764 + __builtin_offsetof(proj_t, lfo) - 4, sizeof P.lfo + sizeof P.genv + sizeof P.mod)) bad++;
                for (t = 0; t < 8; t++) { if (memcmp(&BANK[0].t[t], &o->t[t], 12)) bad++; for (s = 0; s < 64; s++) if (o->t[t].step[s].vel) { got++; if (memcmp(&o->t[t].step[s], &BANK[0].t[t].step[s], 9) || (o->t[t].step[s].lock && memcmp(&o->t[t].lock[o->t[t].step[s].lock], &BANK[0].t[t].lock[o->t[t].step[s].lock], 8))) bad++; } } k++; }
            CHECK(!bad, "0.7.5 projects that changed: %u", bad);
        }
        printf("0.7.5 projects taken over: 15, %u steps compared, four times (three with the power cut on the way)\n", got / 4u); if (f) fclose(f); if (g) fclose(g);
    }
    {   /* the companion app: a project out and into another place, the same; a wrong crc, playing, a cut-off and a junk head refused, the old one kept; patches */
        static uint8_t img[48 * 1024], img2[48 * 1024]; uint32_t sz, sz2, st, k; uint8_t a[64];
        fill(77, 9); keep(); CHECK(proj_save(3) == SV_OK, "link: a project to send");
        CHECK(lk_do(LK_HELLO, a, 0) == LK_OK && lkr[15] == NPROJ && (lk_u32(lkr + 17) >> 3 & 1u), "link: hello");
        sz = lk_get(3, img); CHECK(sz > 1000u, "link: project read (%u B)", sz);
        proj_delete(9); proj_delete(11); S.slot = 0; rq.run = 1; CHECK(lk_put(9, img, sz, crc32(img, sz)) == LK_BUSY, "link: refused while playing"); rq.run = 0;
        CHECK(lk_put(9, img, sz, crc32(img, sz) ^ 1u) == LK_BAD, "link: a wrong crc refused"); CHECK(!(proj_used() >> 9 & 1u), "link: nothing left of it");
        CHECK(lk_put(9, img, sz, crc32(img, sz)) == LK_OK, "link: project written"); proj_default(); CHECK(proj_load(9) && same(), "link: it loads as it was sent");
        sz2 = lk_get(9, img2); CHECK(sz2 == sz && !memcmp(img, img2, sz), "link: and reads back the same bytes");
        img2[0] = 7; CHECK(lk_put(9, img2, sz, crc32(img2, sz)) == LK_BAD, "link: not a project: refused"); proj_default(); CHECK(proj_load(9) && same(), "link: the one there stays");
        a[0] = 9; lk_p32(a + 1, sz); lk_p32(a + 5, crc32(img, sz)); lk_do(LK_WBEGIN, a, 9); lk_p32(a, 0); memcpy(a + 4, img, 40); lk_do(LK_WDATA, a, 44); fm1_ms += 5000; lk_poll();
        CHECK(!lk.on && lk_do(LK_WEND, a, 0) == LK_ORDER, "link: the app gone half way: let go"); proj_default(); CHECK(proj_load(9) && same(), "link: and the one there stays");
        for (k = 0; k < 3u; k++) { die = 5 + (int)k * 3; st = lk_put(11, img, sz, crc32(img, sz)); die = -1; fs_scan(); }
        CHECK(lk_put(11, img, sz, crc32(img, sz)) == LK_OK && proj_load(11) && same(), "link: power cut three times while writing, then it goes in");
        memset(PT, 0, sizeof PT); PT[5].used = 0xA5u; PT[5].role = 4; PT[5].p = P.kit[4]; memcpy(PT[5].name, "SUB ONE", 7);
        a[0] = 5; CHECK(lk_do(LK_PGET, a, 1) == LK_OK && lkr[3] == 1 && !memcmp(lkr + 6, "SUB ONE", 7), "link: a patch read");
        { uint8_t rec[1 + sizeof(patch_t)]; rec[0] = 40; memcpy(rec + 1, lkr + 6 + PT_NAME, sizeof(patch_t)); CHECK(lk_do(LK_PPUT, rec, sizeof rec) == LK_OK, "link: a patch put");
          rec[0] = 41; memcpy(rec + 1, lkr + 6 + PT_NAME, sizeof(patch_t)); rec[1 + __builtin_offsetof(patch_t, name)] = 0; CHECK(lk_do(LK_PPUT, rec, sizeof rec) == LK_OK, "link: one with no name"); }
        CHECK(lk_do(LK_PSAVE, a, 0) == LK_OK, "link: patches kept"); memset(PT, 0, sizeof PT); patches_load();
        CHECK(PT[40].used == 0xA5u && !strcmp(PT[40].name, "SUB ONE") && !memcmp(&PT[40].p, &PT[5].p, sizeof PT[5].p) && PT[41].name[0], "link: patches back after a restart (%s / %s)", PT[40].name, PT[41].name);
        printf("link: a %u-byte project out and back in, refusals checked, patches through\n", sz);
    }
    CHECK(violations == 0, "no flash rule violations at all (%u)", violations);
    printf("%s\n", fails ? "SOME STORAGE TESTS FAILED" : "all storage tests passed");
    return fails != 0;
}
