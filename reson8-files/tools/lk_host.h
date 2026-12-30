/* the host side of the RESON8 link, for the tests: ota.c's 7-bit packing, and a wire that keeps the last answer */
#ifndef LK_HOST_H
#define LK_HOST_H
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
static uint8_t lkh_wire[2048]; static uint32_t lkh_wn;
static int ota_wire_send(const uint8_t *p, uint32_t n) { memcpy(lkh_wire, p, n); lkh_wn = n; return 0; }
#endif
