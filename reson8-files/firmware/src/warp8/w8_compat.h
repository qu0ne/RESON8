/* SPDX-License-Identifier: GPL-3.0-only
 * WARP-8: the few libc calls the portable modules use. On a PC they are the real ones; in the firmware (W8_FW, one
 * translation unit, no libc headers) they are small loops, marked so the compiler cannot turn them back into calls
 * to themselves. */
#ifndef W8_COMPAT_H
#define W8_COMPAT_H
#include <stdint.h>
#ifdef W8_FW
#ifndef NULL
#define NULL ((void *)0)
#endif
/* optimised, but the empty asm in each loop keeps the compiler from turning the loop back into a call to memset (itself) */
static __attribute__((noinline)) void *w8_memset(void *d, int v, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    if (!((uintptr_t)p & 3u)) {                  /* words, four at a time: a note start clears a whole voice */
        uint32_t w = (uint8_t)v * 0x01010101u, *q = (uint32_t *)d;
        for (; n >= 16u; n -= 16u) { q[0] = w; q[1] = w; q[2] = w; q[3] = w; q += 4; __asm__ volatile("" : "+r"(q) : : "memory"); }
        for (; n >= 4u; n -= 4u) { *q++ = w; __asm__ volatile("" : "+r"(q) : : "memory"); }
        p = (uint8_t *)q;
    }
    while (n--) { *p++ = (uint8_t)v; __asm__ volatile("" : "+r"(p) : : "memory"); }
    return d;
}
static __attribute__((noinline)) void *w8_memcpy(void *d, const void *s, uint32_t n)
{
    uint8_t *p = (uint8_t *)d;
    const uint8_t *q = (const uint8_t *)s;
    if (!(((uintptr_t)p | (uintptr_t)q) & 3u)) { uint32_t *a = (uint32_t *)d; const uint32_t *b = (const uint32_t *)s; for (; n >= 4u; n -= 4u) { *a++ = *b++; __asm__ volatile("" : "+r"(a), "+r"(b) : : "memory"); } p = (uint8_t *)a; q = (const uint8_t *)b; }
    while (n--) { *p++ = *q++; __asm__ volatile("" : "+r"(p), "+r"(q) : : "memory"); }
    return d;
}
static __attribute__((noinline, optnone)) int w8_memcmp(const void *a, const void *b, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)a, *q = (const uint8_t *)b;
    for (; n; n--, p++, q++) if (*p != *q) return *p < *q ? -1 : 1;
    return 0;
}
#define memset w8_memset
#define memcpy w8_memcpy
#define memcmp w8_memcmp
#else
#include <string.h>
#endif
#endif
