/* SPDX-License-Identifier: GPL-2.0-only OR PolyForm-Noncommercial-1.0.0
 * ps5-led.h v1.2 (v1.2: colour 4 = a custom mix of all three channels (Dashboard colour picker), PswLed 5 bytes; default
 * ice blue 50 %; v1.1: colour 3 = ice (blue + white together), raw levels; colour blue/white/amber + brightness 0-100 %,
 * applied live, kept across restarts and set as early as possible) - shared by the firmware (HdmiProbeDxe, at the first ICC contact) and ps5pwr.
 * ICC indicator service 0x09, type 0x20, PS5 Linux ps5_led_set_raw(blue, white, orange) record: header 03 00 00 00, then
 * per channel {0x10+n, 01, 02, level, 05, 03, 00}; all three channels at 0 = the PS5 Linux off record (05 04 00).
 * Brightness: 0 % = off, 1 % = level 1 (the lowest the EMC takes), 100 % = 255.
 * Persistence: non-volatile UEFI variable "PswLed" = { colour, brightness, blue, white, amber } (5 bytes since v1.2, the last
 * three = the own mix in % - v1.1 wrote { colour, brightness }, still read; NV|BS|RT) under the PSWloader settings
 * GUID; ps5pwr writes it after a change has been stable for 2 s, the firmware reads it before Windows (also at a restart). */
#ifndef PS5_LED_H_
#define PS5_LED_H_
#define PS5_LED_SERVICE 0x09u
#define PS5_LED_TYPE    0x20u
#define PS5_LED_BYTES   25u
#define PS5_LED_BLUE    0u
#define PS5_LED_WHITE   1u
#define PS5_LED_AMBER   2u
#define PS5_LED_ICE     3u   /* v1.1: blue + white at the same level (light blue) */
#define PS5_LED_MIX     4u   /* v1.2: own mix (ps5_led_build_mix) */
#define PS5_LED_COLORS  5u
#define PS5_LED_DEFAULT_COLOR      PS5_LED_ICE   /* v1.2: ice blue 50 % */
#define PS5_LED_DEFAULT_BRIGHTNESS 50u
#define PS5_LED_DEFAULT_MIX        0x006464u     /* blue 100, white 100, amber 0 = ice */
#define PS5_LED_VAR_BYTES 5u
#define PS5_LED_VAR_NAME L"PswLed"
/* = PS5_POWER_PRESET_GUID of the firmware settings (5efc5ae0-b753-4f7a-a662-e34d15a6d8e5) */
#define PS5_LED_VAR_GUID_INIT { 0x5efc5ae0, 0xb753, 0x4f7a, { 0xa6, 0x62, 0xe3, 0x4d, 0x15, 0xa6, 0xd8, 0xe5 } }

static inline unsigned ps5_led_level(unsigned pct)
{
    if (pct == 0) return 0;
    if (pct > 100) pct = 100;
    return 1u + (pct - 1u) * 254u / 99u;
}
/* v1.2: own mix = blue | white << 8 | amber << 16, each 0..100 (share of the brightness) */
static inline int ps5_led_mix_ok(unsigned mix)
{
    return mix <= 0xffffffu && (mix & 0xff) <= 100 && ((mix >> 8) & 0xff) <= 100 && ((mix >> 16) & 0xff) <= 100;
}
/* raw levels per channel (0..255 each), PS5 Linux ps5_led_set_raw(); all 0 = the off record */
static inline unsigned ps5_led_build_raw(unsigned char b[PS5_LED_BYTES], unsigned blue, unsigned white, unsigned orange)
{
    unsigned lv[3] = { blue > 255 ? 255 : blue, white > 255 ? 255 : white, orange > 255 ? 255 : orange }, on = lv[0] | lv[1] | lv[2], i;
    b[0] = 0x03; b[1] = b[2] = b[3] = 0x00;
    for (i = 0; i < 3; i++) {
        unsigned char *r = b + 4 + 7 * i;
        r[0] = (unsigned char)(0x10 + i); r[1] = 0x01; r[2] = 0x02; r[3] = (unsigned char)(on ? lv[i] : 0);
        r[4] = 0x05; r[5] = (unsigned char)(on ? 0x03 : 0x04); r[6] = 0x00;
    }
    return PS5_LED_BYTES;
}
/* v1.2: own mix at a brightness - each channel = its share of the brightness level; a channel above 0 % never drops to
 * 0 while the brightness is above 0 % (the lowest level is 1); an invalid mix = ice */
static inline unsigned ps5_led_build_mix(unsigned char b[PS5_LED_BYTES], unsigned pct, unsigned mix)
{
    unsigned lv = ps5_led_level(pct), ch[3], i;
    if (!ps5_led_mix_ok(mix)) mix = PS5_LED_DEFAULT_MIX;
    for (i = 0; i < 3; i++) {
        unsigned m = (mix >> (8 * i)) & 0xff;
        ch[i] = (!m || !lv) ? 0 : (lv * m + 50) / 100;
        if (m && lv && !ch[i]) ch[i] = 1;
    }
    return ps5_led_build_raw(b, ch[0], ch[1], ch[2]);
}
/* colour 0 blue, 1 white, 2 amber, 3 ice (blue + white), 4 own mix (here: ice); anything else = the default colour */
static inline unsigned ps5_led_build(unsigned char b[PS5_LED_BYTES], unsigned color, unsigned pct)
{
    unsigned lv = ps5_led_level(pct);
    if (color >= PS5_LED_COLORS) color = PS5_LED_DEFAULT_COLOR;
    if (color == PS5_LED_MIX) return ps5_led_build_mix(b, pct, PS5_LED_DEFAULT_MIX);
    if (color == PS5_LED_ICE) return ps5_led_build_raw(b, lv, lv, 0);
    return ps5_led_build_raw(b, color == 0 ? lv : 0, color == 1 ? lv : 0, color == 2 ? lv : 0);
}
/* v1.2: colour + brightness + own mix (used for colour 4 only) */
static inline unsigned ps5_led_build_cfg(unsigned char b[PS5_LED_BYTES], unsigned color, unsigned pct, unsigned mix)
{
    return color == PS5_LED_MIX ? ps5_led_build_mix(b, pct, mix) : ps5_led_build(b, color, pct);
}
/* v1.2: PswLed -> colour, brightness, mix; 1 when usable (5 bytes, or the 2 bytes of v1.1 without a mix) */
static inline int ps5_led_var_parse(const unsigned char *v, unsigned len, unsigned *color, unsigned *pct, unsigned *mix)
{
    if ((len != 2 && len != PS5_LED_VAR_BYTES) || v[0] >= PS5_LED_COLORS || v[1] > 100) return 0;
    if (len == 2 && v[0] == PS5_LED_MIX) return 0;
    if (len == PS5_LED_VAR_BYTES && (v[2] > 100 || v[3] > 100 || v[4] > 100)) return 0;
    *color = v[0]; *pct = v[1];
    *mix = len == PS5_LED_VAR_BYTES ? (unsigned)v[2] | (unsigned)v[3] << 8 | (unsigned)v[4] << 16 : PS5_LED_DEFAULT_MIX;
    return 1;
}
static inline void ps5_led_var_make(unsigned char v[PS5_LED_VAR_BYTES], unsigned color, unsigned pct, unsigned mix)
{
    if (!ps5_led_mix_ok(mix)) mix = PS5_LED_DEFAULT_MIX;
    v[0] = (unsigned char)color; v[1] = (unsigned char)pct;
    v[2] = (unsigned char)(mix & 0xff); v[3] = (unsigned char)((mix >> 8) & 0xff); v[4] = (unsigned char)((mix >> 16) & 0xff);
}
#endif
