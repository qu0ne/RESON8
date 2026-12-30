/* SPDX-License-Identifier: GPL-3.0-only
 * RESON8: the projects and the sound patches in the flash. Included by w8_ui.c.
 * A small store of files in 72 sectors of 4 KiB (0x97000..0xDFFFF, without the settings sector 0xCF000): 32 projects and the patch bank.
 * A file takes as many sectors as it needs, so a project with one pattern is small and one with sixteen full ones still fits.
 * Saving writes the new file into free sectors first and only then lets go of the old one: losing power in the middle leaves the old project. */
#define AX_SET 0x000CF000u
#define FS_N 72u
#define FS_MAGIC 0x31533852u                     /* "R8S1" */
#define FS_HEAD 32u
#define FS_PAY (0x1000u - FS_HEAD)
#define NPROJ 32u
#define FS_PATCHES 0x80u                         /* the file id of the patch bank; projects are 0..31 */
#define OLD_STORE 0x000AF000u                    /* 0.7.5 and before: 16 slots of 8 KiB, a header and the project as it was in memory */
#define OLD_LEN 7400u
typedef struct { uint32_t magic; uint8_t id, part, parts, ver; uint32_t seq; uint16_t len, spare; uint32_t crc, hcrc; } fs_head_t;
typedef struct { uint8_t use, id, part, parts; uint32_t seq; } fs_ent_t;      /* use: 0 free, 1 a file's, 2 a project of 0.7.5 not yet taken over */
static fs_ent_t fs_map[FS_N] AX_POOL;
static uint32_t fs_seq, fs_next;
static uint8_t sv_sector[0x1000] AX_POOL;
static uint32_t fs_addr(uint32_t s) { return 0x97000u + s * 0x1000u + (s >= 56u ? 0x1000u : 0u); }
static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu, k;
    while (n--) {
        c ^= *p++;
        for (k = 0; k < 8u; k++)
            c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}
static int fs_find(uint32_t id, uint32_t part)
{
    uint32_t s;
    for (s = 0; s < FS_N; s++) if (fs_map[s].use == 1u && fs_map[s].id == id && fs_map[s].part == part) return (int)s;
    return -1;
}
static uint32_t fs_free(void)
{
    uint32_t s, n = 0;
    for (s = 0; s < FS_N; s++) n += !fs_map[s].use;
    return n;
}
static void fs_scan(void)                        /* reads every sector's header; of each file the newest complete version counts, the rest is free */
{
    uint32_t s, q;
    memset(fs_map, 0, sizeof fs_map);
    fs_seq = 1;
    if (!flash_ok) return;
    for (s = 0; s < FS_N; s++) {
        fs_head_t h;
        if (st_read(fs_addr(s), &h, sizeof h) || h.magic != FS_MAGIC || h.hcrc != crc32((const uint8_t *)&h, sizeof h - 4u) || h.part >= h.parts || h.len > FS_PAY) continue;
        fs_map[s] = (fs_ent_t){1, h.id, h.part, h.parts, h.seq};
        if (h.seq >= fs_seq) fs_seq = h.seq + 1u;
    }
    for (s = 0; s < FS_N; s++) {                 /* complete? */
        uint32_t n = 0;
        if (fs_map[s].use != 1u || fs_map[s].part) continue;
        for (q = 0; q < FS_N; q++) n += fs_map[q].use == 1u && fs_map[q].id == fs_map[s].id && fs_map[q].seq == fs_map[s].seq;
        if (n != fs_map[s].parts) fs_map[s].use = 3;
        else for (q = 0; q < FS_N; q++) if (q != s && fs_map[q].use == 1u && !fs_map[q].part && fs_map[q].id == fs_map[s].id && fs_map[q].seq > fs_map[s].seq) {
            uint32_t m = 0, z;                   /* an older version loses only to a complete newer one */
            for (z = 0; z < FS_N; z++) m += fs_map[z].use == 1u && fs_map[z].id == fs_map[q].id && fs_map[z].seq == fs_map[q].seq;
            if (m == fs_map[q].parts) { fs_map[s].use = 3; break; }
        }
    }
    for (s = 0; s < FS_N; s++) if (fs_map[s].use == 1u && fs_map[s].part) {      /* a part whose first sector did not make it */
        for (q = 0; q < FS_N; q++) if (fs_map[q].use == 1u && !fs_map[q].part && fs_map[q].id == fs_map[s].id && fs_map[q].seq == fs_map[s].seq) break;
        if (q == FS_N) fs_map[s].use = 3;
    }
    for (s = 0; s < FS_N; s++) if (fs_map[s].use == 3u) fs_map[s].use = 0;
    for (s = 0; s < 16u; s++) {                  /* the old slots: both their sectors are spoken for */
        uint32_t h[2], a = 24u + s * 2u;
        if (!st_read(OLD_STORE + s * 0x2000u, h, sizeof h) && h[0] == PROJ_MAGIC && h[1] == OLD_LEN) { fs_map[a].use = 2; fs_map[a].id = (uint8_t)s; fs_map[a + 1u].use = 2; fs_map[a + 1u].id = 0xFF; }
    }
}
static void fs_drop(uint32_t id, uint32_t below)       /* lets go of a file's versions older than `below` */
{
    uint32_t s, z = 0;
    for (s = 0; s < FS_N; s++) if (fs_map[s].use == 1u && fs_map[s].id == id && fs_map[s].seq < below) { (void)st_prog(fs_addr(s), &z, 4u); fs_map[s].use = 0; }
}
/* writing: the same calls run twice, first only counting, then for real */
static struct { uint32_t n, total, parts, part, seq; uint8_t dry, err, id; } fw;
static void fw_flush(void)
{
    uint32_t s, k;
    fs_head_t h;
    for (k = 0; k < FS_N; k++) { s = (fs_next + k) % FS_N; if (!fs_map[s].use) break; }
    if (k == FS_N || fw.err) { fw.err = 1; return; }
    fs_next = s + 1u;
    memset(&h, 0, sizeof h);
    h.magic = FS_MAGIC; h.id = fw.id; h.part = (uint8_t)fw.part; h.parts = (uint8_t)fw.parts; h.ver = 1; h.seq = fw.seq; h.len = (uint16_t)fw.n;
    h.crc = crc32(sv_sector, fw.n);
    h.hcrc = crc32((const uint8_t *)&h, sizeof h - 4u);
    fm1_wdt_feed();
    if (st_erase(fs_addr(s)) || st_prog(fs_addr(s) + FS_HEAD, sv_sector, fw.n) || st_prog(fs_addr(s), &h, sizeof h)) { fw.err = 1; return; }      /* the header last: it makes the sector count */
    fs_map[s] = (fs_ent_t){1, fw.id, (uint8_t)fw.part, (uint8_t)fw.parts, fw.seq};
    fw.part++; fw.n = 0;
}
static void fw_put(const void *src, uint32_t n)
{
    const uint8_t *p = src;
    if (fw.dry) { fw.total += n; return; }
    while (n && !fw.err) {
        uint32_t k = FS_PAY - fw.n;
        if (!k) { fw_flush(); continue; }
        if (k > n) k = n;
        memcpy(sv_sector + fw.n, p, k);
        fw.n += k; p += k; n -= k;
    }
}
/* reading: every sector is checked before any of it is used */
static struct { uint32_t pos, part, id, len; uint8_t err; const uint8_t *mem; } fr;   /* mem: reading from memory (the built-in starter), len its length */
static int fr_open(uint32_t id)
{
    uint32_t p, parts;
    int s = fs_find(id, 0);
    if (s < 0) return 0;
    parts = fs_map[s].parts;
    for (p = 0; p < parts; p++) {
        fs_head_t h;
        s = fs_find(id, p);
        if (s < 0 || st_read(fs_addr((uint32_t)s), &h, sizeof h) || h.len > FS_PAY || st_read(fs_addr((uint32_t)s) + FS_HEAD, sv_sector, h.len) || crc32(sv_sector, h.len) != h.crc) return 0;
        fm1_wdt_feed();
    }
    memset(&fr, 0, sizeof fr);
    fr.id = id; fr.part = 0xFFFFFFFFu;
    return 1;
}
static void fr_get(void *dst, uint32_t n)
{
    uint8_t *d = dst;
    if (fr.mem) {                                /* from memory: what is there, then nothing */
        uint32_t k = fr.pos < fr.len ? fr.len - fr.pos : 0u;
        if (k > n) k = n;
        memcpy(d, fr.mem + fr.pos, k); memset(d + k, 0, n - k);
        fr.pos += k; if (k < n) fr.err = 1;
        return;
    }
    while (n) {
        uint32_t k;
        if (fr.pos >= fr.len) {                  /* the next sector, whole, into memory */
            fs_head_t h;
            int s = fs_find(fr.id, ++fr.part);
            if (s < 0 || st_read(fs_addr((uint32_t)s), &h, sizeof h) || !h.len || h.len > FS_PAY || st_read(fs_addr((uint32_t)s) + FS_HEAD, sv_sector, h.len)) { fr.err = 1; fr.part--; memset(d, 0, n); return; }
            fr.len = h.len; fr.pos = 0;
        }
        k = fr.len - fr.pos;
        if (k > n) k = n;
        memcpy(d, sv_sector + fr.pos, k);
        fr.pos += k; d += k; n -= k;
    }
}

/* ---- a project: a short head, the project struct, then each pattern that holds anything, packed: for a track its settings, a bit for each step that
 * plays, those steps, and the locks they use */
#define PK_HEAD ((uint32_t)__builtin_offsetof(ws_track_t, step))
typedef struct { uint8_t ver, spare; uint16_t plen, mask, npat; } pj_head_t;
static int pat_worth(const ws_pattern_t *p)            /* steps, or a track whose length or division was set */
{
    uint32_t t;
    if (pat_used(p)) return 1;
    for (t = 0; t < NT; t++) if (p->t[t].len != 16u || p->t[t].div != WS_DIV_1_16) return 1;
    return 0;
}
static void pj_write(void)
{
    pj_head_t h = {1, 0, sizeof(proj_t), 0, 0};
    uint32_t n, t, s;
    for (n = 0; n < NPAT; n++) if (pat_worth(&BANK[n])) { h.mask = (uint16_t)(h.mask | 1u << n); h.npat++; }
    fw_put(&h, sizeof h);
    fw_put(&P, sizeof P);
    for (n = 0; n < NPAT; n++) {
        const ws_pattern_t *p = &BANK[n];
        uint8_t g[8] = {p->gswing, p->fill, 0, 0, 0, 0, 0, 0};
        if (!(h.mask >> n & 1u)) continue;
        memcpy(g + 4, &p->seed, 4);
        fw_put(g, 8);
        for (t = 0; t < NT; t++) {
            const ws_track_t *k = &p->t[t];
            uint8_t on[8] = {0}, lk[4] = {0};
            for (s = 0; s < WS_STEPS; s++) if (k->step[s].vel) { on[s >> 3] |= (uint8_t)(1u << (s & 7u)); if (k->step[s].lock < WS_LOCKS) lk[k->step[s].lock >> 3] |= (uint8_t)(1u << (k->step[s].lock & 7u)); }
            lk[0] &= 0xFEu;
            fw_put(k, PK_HEAD); fw_put(on, 8); fw_put(lk, 4);
            for (s = 0; s < WS_STEPS; s++) if (k->step[s].vel) fw_put(&k->step[s], sizeof k->step[s]);
            for (s = 1; s < WS_LOCKS; s++) if (lk[s >> 3] >> (s & 7u) & 1u) fw_put(&k->lock[s], sizeof k->lock[s]);
        }
    }
}
static void pj_read(void)                              /* (proj_default has just made everything empty) */
{
    pj_head_t h;
    uint32_t n, t, s;
    uint8_t x;
    fr_get(&h, sizeof h);
    if (h.plen <= sizeof P) fr_get(&P, h.plen);
    else { fr_get(&P, sizeof P); for (n = sizeof P; n < h.plen; n++) fr_get(&x, 1); }
    for (n = 0; n < NPAT; n++) {
        ws_pattern_t *p = &BANK[n];
        uint8_t g[8];
        if (!(h.mask >> n & 1u)) continue;
        fr_get(g, 8);
        p->gswing = g[0]; p->fill = g[1]; memcpy(&p->seed, g + 4, 4);
        for (t = 0; t < NT; t++) {
            ws_track_t *k = &p->t[t];
            uint8_t on[8], lk[4];
            fr_get(k, PK_HEAD); fr_get(on, 8); fr_get(lk, 4);
            for (s = 0; s < WS_STEPS; s++) if (on[s >> 3] >> (s & 7u) & 1u) fr_get(&k->step[s], sizeof k->step[s]);
            for (s = 1; s < WS_LOCKS; s++) if (lk[s >> 3] >> (s & 7u) & 1u) fr_get(&k->lock[s], sizeof k->lock[s]);
        }
    }
}
enum { SV_OK, SV_FULL, SV_FAIL };
static int fs_save(uint32_t id, void (*body)(void))
{
    if (!flash_ok) return SV_FAIL;
    memset(&fw, 0, sizeof fw);
    fw.dry = 1; body();
    fw.parts = (fw.total + FS_PAY - 1u) / FS_PAY;
    if (fw.parts > fs_free()) return SV_FULL;
    fw.dry = 0; fw.id = (uint8_t)id; fw.seq = fs_seq++;
    body();
    if (fw.n && !fw.err) fw_flush();
    if (fw.err || fw.part != fw.parts) { fs_scan(); return SV_FAIL; }
    fs_drop(id, fw.seq);
    return fr_open(id) ? SV_OK : SV_FAIL;              /* read back and checked */
}
static void proj_sanitize(void);
static int proj_save(uint32_t id) { return fs_save(id, pj_write); }
static int proj_load(uint32_t id)
{
    uint8_t run = eng_run;
    if (!flash_ok || !fr_open(id)) return 0;
    eng_run = 0;                                       /* the audio waits while the project is swapped and checked */
    proj_default();
    pj_read();
    w8_pat = &BANK[P.cur_pat % NPAT];
    proj_sanitize();
    seq_restart();
    rates_update();
    eng_run = run;
    return 1;
}
static void proj_delete(uint32_t id) { fs_drop(id, 0xFFFFFFFFu); }

static uint32_t proj_used(void)
{
    uint32_t s, m = 0;
    for (s = 0; s < FS_N; s++) if (fs_map[s].use == 1u && !fs_map[s].part && fs_map[s].id < NPROJ) m |= 1u << fs_map[s].id;
    return m;
}
/* what the SAVE screen says about a project without loading it */
static int proj_peek(uint32_t id, uint32_t *npat, uint32_t *bpm)
{
    pj_head_t h;
    uint8_t b;
    int s = fs_find(id, 0);
    if (s < 0 || st_read(fs_addr((uint32_t)s) + FS_HEAD, &h, sizeof h) || st_read(fs_addr((uint32_t)s) + FS_HEAD + (uint32_t)sizeof h + (uint32_t)__builtin_offsetof(proj_t, bpm), &b, 1)) return 0;
    *npat = h.npat; *bpm = b;
    return 1;
}

/* ---- sound patches: one bank of 128 for all projects. A patch is a track's whole sound; its pan and sends stay with the track that loads it. */
#define NPATCH 128u
#define PT_NAME 10u
typedef struct { uint8_t used, role, spare[2]; wv_params_t p; char name[PT_NAME + 2u]; } patch_t;      /* role: the track it was made on, which says what pitch it was heard at */
#define PT_V2 0x100u                                   /* in the count: the records have names (0.8.0 wrote 64 bytes without) */
static patch_t PT[NPATCH] AX_POOL;
static void pt_write(void)
{
    uint32_t n = NPATCH;
    while (n && PT[n - 1u].used != 0xA5u) n--;
    if (!n) n = 1;
    { uint32_t h = n | PT_V2; fw_put(&h, 4); }
    fw_put(PT, n * sizeof PT[0]);
}
static void pt_autoname(char *out, const wv_params_t *w, uint32_t role)      /* KICK 1, KICK 2...: the first that no patch has yet */
{
    uint32_t k, n;
    for (n = 1; n <= NPATCH + 1u; n++) {
        char *d = g_put(out, w->eng ? (role == TRK_MONO ? "MONO" : "POLY") : ROLE_NAME[role % NT]);
        if (n < 100u || (uint32_t)(d - out) < 7u) d = g_put(d, " ");
        g_int(d, (int32_t)n);
        for (k = 0; k < NPATCH; k++) if (PT[k].used == 0xA5u && PT[k].name != out) { const char *a = PT[k].name, *b = out; while (*a && *a == *b) { a++; b++; } if (*a == *b) break; }
        if (k == NPATCH) return;
    }
}
static void patches_load(void)
{
    uint32_t n = 0, v2, k;
    memset(PT, 0, sizeof PT);
    if (!flash_ok || !fr_open(FS_PATCHES)) return;
    fr_get(&n, 4);
    v2 = n & PT_V2; n &= ~PT_V2;
    if (n > NPATCH) return;
    for (k = 0; k < n; k++) fr_get(&PT[k], v2 ? sizeof PT[0] : 4u + sizeof(wv_params_t));
    for (n = 0; n < NPATCH; n++) if (PT[n].used == 0xA5u) {
        PT[n].role %= NT; kit_sanitize(&PT[n].p);
        PT[n].name[PT_NAME] = 0;
        for (k = 0; k < PT_NAME && PT[n].name[k]; k++) if (PT[n].name[k] < 32 || PT[n].name[k] > 'Z') PT[n].name[k] = ' ';
        if (!PT[n].name[0]) pt_autoname(PT[n].name, &PT[n].p, PT[n].role);
    }
}
/* ---- the projects of 0.7.5: at the first start each becomes a project of the same number, its pattern the first of sixteen. The old slot is let go only
 * once the new file has been read back. */
static uint32_t old_take(void)
{
    uint32_t s, n = 0, z = 0;
    uint8_t *b = (uint8_t *)PT;                        /* 8 KiB that nobody needs yet */
    if (!flash_ok) return 0;
    for (s = 0; s < 16u; s++) {
        uint32_t h[4], a = OLD_STORE + s * 0x2000u;
        if (fs_map[24u + s * 2u].use != 2u) continue;
        if (fs_find(s, 0) < 0 && !st_read(a, h, sizeof h) && !st_read(a + 16u, b, OLD_LEN) && crc32(b, OLD_LEN) == h[2]) {
            proj_default();
            memcpy(&BANK[0], b + 4, sizeof(ws_pattern_t));
            memcpy(&P.kit, b + 4 + sizeof(ws_pattern_t), (uint32_t)__builtin_offsetof(proj_t, cur_pat) - (uint32_t)__builtin_offsetof(proj_t, kit));
            proj_sanitize();
            if (proj_save(s) != SV_OK) continue;
            n++;
        }
        (void)st_prog(a, &z, 4u);
        fs_map[24u + s * 2u].use = 0; fs_map[25u + s * 2u].use = 0;
    }
    return n;
}
_Static_assert(sizeof(ws_pattern_t) == 6760u && __builtin_offsetof(proj_t, cur_pat) - 4u <= OLD_LEN - 6764u && __builtin_offsetof(proj_t, cur_pat) - 4u > OLD_LEN - 6768u, "the projects of 0.7.5 are read as they were laid out");
_Static_assert(sizeof PT >= OLD_LEN, "room to read one");

/* ---- the defaults r0dian / qu0ne made: a starter project and twelve patches (w8_defaults.h). A new FM-1 opens the starter (and keeps it as P1);
 * one with no patches saved gets these. Nothing already saved is ever touched. */
#include "w8_defaults.h"
_Static_assert(DEF_PATCH_SIZE == sizeof(patch_t), "the default patches were saved with another patch layout: regenerate w8_defaults.h");
static const uint8_t *raw_p;
static uint32_t raw_n;
static void raw_body(void) { fw_put(raw_p, raw_n); }
static int fs_put_raw(uint32_t id, const uint8_t *p, uint32_t n) { raw_p = p; raw_n = n; return fs_save(id, raw_body); }   /* a file as it is stored */
static void proj_starter(void)                   /* the starter, into memory */
{
    uint8_t run = eng_run;
    eng_run = 0;
    proj_default();
    memset(&fr, 0, sizeof fr); fr.mem = STARTER; fr.len = STARTER_LEN;
    pj_read();
    memset(&fr, 0, sizeof fr);
    w8_pat = &BANK[P.cur_pat % NPAT];
    proj_sanitize();
    eng_run = run;
}
static void patches_default(void)                /* the twelve, in their places */
{
    uint32_t k;
    memset(PT, 0, sizeof PT);
    for (k = 0; k < DEF_PATCHES; k++) {
        patch_t *q = &PT[DEF_PATCH_AT[k] % NPATCH];
        memcpy(q, DEF_PATCH[k], sizeof *q);
        q->role %= NT; kit_sanitize(&q->p); q->name[PT_NAME] = 0;
    }
}
static void defaults_first_boot(void)            /* a store with nothing in it: the starter as P1, the patches as the library */
{
    if (!flash_ok) return;
    if (fs_find(FS_PATCHES, 0) < 0) { patches_default(); (void)fs_save(FS_PATCHES, pt_write); }
    if (!proj_used()) { if (fs_put_raw(0, STARTER, STARTER_LEN) == SV_OK) S.slot = 0; }
}
