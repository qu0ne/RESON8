/* SPDX-License-Identifier: GPL-3.0-only
 * AXIOM for the M-VAVE FM-1. Copyright (C) 2026 Stephen.
 * ax_gfx.c: the drawing layer. One 240x240 RGB565 frame in the pool, kept in the panel's byte order so a row goes
 * out by DMA straight from it. Each frame is drawn whole; g_flush sends only the rows that changed since the last
 * frame (a checksum per row), one row per transfer, so the main loop keeps serving the keys and MIDI meanwhile
 * (lcd.c's lcd_service runs while a transfer finishes). Integer maths only. */

#define GW 240
#define GH 240
#define RGB(r, g, b) ((uint16_t)((((uint32_t)(r) & 0xF8u) << 8) | (((uint32_t)(g) & 0xFCu) << 3) | ((uint32_t)(b) >> 3)))

static uint16_t gfb[GW * GH] AX_POOL;           /* big-endian RGB565 (the panel's order) */
static uint32_t g_rowsum[GH] AX_POOL;           /* the checksum of each row as last sent */
static uint8_t g_force = 1;                      /* the next flush sends every row */

static uint16_t g_be(uint16_t c) { return (uint16_t)((c >> 8) | (c << 8)); }

static void g_clear(uint16_t c)
{
    uint32_t i, v = g_be(c);
    uint32_t *p = (uint32_t *)gfb, w = v | v << 16;
    for (i = 0; i < GW * GH / 2u; i++)
        p[i] = w;
}
static void g_fill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)
{
    int32_t j, i;
    uint16_t v = g_be(c);
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > GW) w = GW - x;
    if (y + h > GH) h = GH - y;
    if (w <= 0 || h <= 0)
        return;
    for (j = y; j < y + h; j++) {
        uint16_t *p = &gfb[j * GW + x];
        for (i = 0; i < w; i++)
            p[i] = v;
    }
}
static void g_px(int32_t x, int32_t y, uint16_t c)
{
    if ((uint32_t)x < GW && (uint32_t)y < GH)
        gfb[y * GW + x] = g_be(c);
}
static void g_hline(int32_t x, int32_t y, int32_t w, uint16_t c) { g_fill(x, y, w, 1, c); }
static void g_vline(int32_t x, int32_t y, int32_t h, uint16_t c) { g_fill(x, y, 1, h, c); }
static void g_box(int32_t x, int32_t y, int32_t w, int32_t h, int32_t t, uint16_t c)
{
    g_fill(x, y, w, t, c);
    g_fill(x, y + h - t, w, t, c);
    g_fill(x, y + t, t, h - 2 * t, c);
    g_fill(x + w - t, y + t, t, h - 2 * t, c);
}

/* a over the pixel already there, alpha 0..15 */
static uint16_t g_mix(uint16_t bg, uint16_t fg, uint32_t a)
{
    uint32_t rb = bg & 0xF81Fu, gg = bg & 0x07E0u, rf = fg & 0xF81Fu, gf = fg & 0x07E0u;
    rb = (rb + (((rf - rb) * a) >> 4)) & 0xF81Fu;
    gg = (gg + (((gf - gg) * a) >> 4)) & 0x07E0u;
    return (uint16_t)(rb | gg);
}
static void g_blend(int32_t x, int32_t y, uint16_t c, uint32_t a)
{
    uint16_t *p;
    if ((uint32_t)x >= GW || (uint32_t)y >= GH || !a)
        return;
    p = &gfb[y * GW + x];
    *p = a >= 15u ? g_be(c) : g_be(g_mix(g_be(*p), c, a));
}
/* a line, Bresenham, 1 px */
static void g_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    int32_t sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    for (;;) {
        g_px(x0, y0, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
/* a filled disc, radius in px */
static void g_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    int32_t y, x;
    for (y = -r; y <= r; y++)
        for (x = -r; x <= r; x++)
            if (x * x + y * y <= r * r + r / 2)
                g_px(cx + x, cy + y, c);
}
static void g_circle(int32_t cx, int32_t cy, int32_t r, uint16_t c)       /* outline, midpoint */
{
    int32_t x = r, y = 0, e = 1 - r;
    while (x >= y) {
        g_px(cx + x, cy + y, c); g_px(cx - x, cy + y, c); g_px(cx + x, cy - y, c); g_px(cx - x, cy - y, c);
        g_px(cx + y, cy + x, c); g_px(cx - y, cy + x, c); g_px(cx + y, cy - x, c); g_px(cx - y, cy - x, c);
        y++;
        if (e < 0)
            e += 2 * y + 1;
        else {
            x--;
            e += 2 * (y - x) + 1;
        }
    }
}
/* the point at angle k of n on a circle of radius r (from the top, clockwise), via the sine table */
static void g_polar(int32_t cx, int32_t cy, int32_t r, uint32_t k, uint32_t n, int32_t *x, int32_t *y)
{
    uint32_t a = n ? (k * 1024u / n) & 1023u : 0u;
    *x = cx + (r * AX_SIN[a] + 16384) / 32768;
    *y = cy - (r * AX_SIN[(a + 256u) & 1023u] + 16384) / 32768;
}

/* ---- text: 4-bit anti-aliased glyphs (ax_fonts.h). y is the top of the line box */
static const ax_font_t *g_fs, *g_fm, *g_fl, *g_fx;   /* the current font set (Audiowide or VT323: GLO > DESIGN) */
static int32_t g_char(const ax_font_t *f, int32_t x, int32_t y, uint32_t ch, uint16_t c)
{
    const ax_glyph_t *g;
    const uint8_t *b;
    uint32_t r, k, rb;
    if (ch < f->first || ch > f->last)
        ch = '?';
    g = &f->g[ch - f->first];
    if (g->w) {
        b = f->bits + g->off;
        rb = (g->w + 1u) / 2u;
        for (r = 0; r < g->h; r++)
            for (k = 0; k < g->w; k++) {
                uint32_t v = b[r * rb + k / 2u];
                g_blend(x + g->xo + (int32_t)k, y + g->yo + (int32_t)r, c, k & 1u ? v & 15u : v >> 4);
            }
    }
    return g->adv;
}
static int32_t g_text_w(const ax_font_t *f, const char *s)
{
    int32_t w = 0;
    for (; *s; s++) {
        uint32_t ch = (uint8_t)*s;
        if (ch < f->first || ch > f->last)
            ch = '?';
        w += f->g[ch - f->first].adv;
    }
    return w;
}
static int32_t g_text(const ax_font_t *f, int32_t x, int32_t y, const char *s, uint16_t c)
{
    int32_t x0 = x;
    for (; *s; s++)
        x += g_char(f, x, y, (uint8_t)*s, c);
    return x - x0;
}
static void g_text_r(const ax_font_t *f, int32_t xr, int32_t y, const char *s, uint16_t c) { g_text(f, xr - g_text_w(f, s), y, s, c); }
static void g_text_c(const ax_font_t *f, int32_t xc, int32_t y, const char *s, uint16_t c) { g_text(f, xc - g_text_w(f, s) / 2, y, s, c); }
/* fits s into w px: drops characters from the end */
static void g_text_fit(const ax_font_t *f, int32_t x, int32_t y, int32_t w, const char *s, uint16_t c)
{
    char b[24];
    uint32_t n = 0;
    while (s[n] && n < sizeof b - 1u) {
        b[n] = s[n];
        n++;
    }
    b[n] = 0;
    while (n && g_text_w(f, b) > w)
        b[--n] = 0;
    g_text(f, x, y, b, c);
}

/* ---- numbers into text (no printf in the firmware) */
static char *g_put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *g_int(char *d, int32_t v)
{
    char t[12];
    uint32_t n = 0, u;
    if (v < 0) {
        *d++ = '-';
        u = (uint32_t)-v;
    } else {
        u = (uint32_t)v;
    }
    do {
        t[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    while (n)
        *d++ = t[--n];
    *d = 0;
    return d;
}

/* ---- out to the panel: only the rows that changed */
static void g_begin(void)
{
#ifndef AX_HOST
    lcd_sync();                                  /* the last row of the previous frame may still be going out */
#endif
}
static void g_flush(void)
{
    int32_t y = 0;
    while (y < GH) {
        int32_t y0, y1;
        uint32_t s = 0, i;
        const uint32_t *p = (const uint32_t *)&gfb[y * GW];
        for (i = 0; i < GW / 2u; i++)
            s = (s << 5 | s >> 27) ^ p[i];
        if (!g_force && s == g_rowsum[y]) {
            y++;
            continue;
        }
        g_rowsum[y] = s;
        y0 = y;
        y1 = y;
        for (y++; y < GH; y++) {                 /* the run of changed rows below it */
            uint32_t t = 0;
            p = (const uint32_t *)&gfb[y * GW];
            for (i = 0; i < GW / 2u; i++)
                t = (t << 5 | t >> 27) ^ p[i];
            if (!g_force && t == g_rowsum[y])
                break;
            g_rowsum[y] = t;
            y1 = y;
        }
#ifndef AX_HOST
        lcd_window(0, (uint32_t)y0, GW - 1u, (uint32_t)y1);
        for (i = (uint32_t)y0; i <= (uint32_t)y1; i++)
            lcd_data(&gfb[i * GW], GW * 2u);
#else
        (void)y0;
        (void)y1;
#endif
    }
    g_force = 0;
}
