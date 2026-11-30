/* test_ps5_led.c - ps5-led.h against the PS5 Linux records (drivers/ps5/led/core.c).
 * build: gcc -Wall -Werror -o t test_ps5_led.c && ./t */
#include <stdio.h>
#include <string.h>
#include "ps5-led.h"
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
int main(void) {
    static const unsigned char off[25] = { 0x03,0x00,0x00,0x00, 0x10,0x01,0x02,0x00,0x05,0x04,0x00, 0x11,0x01,0x02,0x00,0x05,0x04,0x00, 0x12,0x01,0x02,0x00,0x05,0x04,0x00 };
    unsigned char b[25]; unsigned c, p;
    CHECK(ps5_led_build(b, PS5_LED_WHITE, 0) == 25 && !memcmp(b, off, 25));             /* 0 % = the Linux off record */
    ps5_led_build(b, PS5_LED_BLUE, 100);                                                /* ps5_led_set_raw(255, 0, 0) */
    { unsigned char raw[25] = { 0x03,0,0,0, 0x10,1,2,255,5,3,0, 0x11,1,2,0,5,3,0, 0x12,1,2,0,5,3,0 }; CHECK(!memcmp(b, raw, 25)); }
    ps5_led_build(b, PS5_LED_AMBER, 1); CHECK(b[21] == 1 && b[7] == 0 && b[14] == 0);    /* 1 % = level 1, orange channel */
    ps5_led_build(b, PS5_LED_WHITE, 50); CHECK(b[14] == ps5_led_level(50) && b[7] == 0 && b[21] == 0);
    for (p = 1; p <= 100; p++) CHECK(ps5_led_level(p) >= 1 && ps5_led_level(p) <= 255 && (p == 1 || ps5_led_level(p) >= ps5_led_level(p - 1)));
    CHECK(ps5_led_level(100) == 255 && ps5_led_level(250) == 255 && ps5_led_level(0) == 0);
    for (c = 0; c < 3; c++) { ps5_led_build(b, c, 100); CHECK(b[4] == 0x10 && b[11] == 0x11 && b[18] == 0x12 && b[7 + 7 * c] == 255); }
    ps5_led_build(b, 7, 100); CHECK(b[7] == 255 && b[14] == 255 && b[21] == 0);          /* bad colour -> default ice (v1.2) */
    { unsigned co = 9, pc = 9, mx = 9; unsigned char v[5];                               /* v1.2: own mix + PswLed 5 bytes */
      ps5_led_build_mix(b, 100, 0x326400); CHECK(b[7] == 0 && b[14] == 255 && b[21] == 128);   /* white 100 %, amber 50 % */
      ps5_led_build_mix(b, 1, 0x010101); CHECK(b[7] == 1 && b[14] == 1 && b[21] == 1);         /* never 0 while > 0 % */
      ps5_led_build_mix(b, 0, 0x646464); CHECK(!memcmp(b, off, 25));
      ps5_led_build_mix(b, 100, 0); CHECK(!memcmp(b, off, 25));
      ps5_led_build_mix(b, 100, 0x656464); CHECK(b[7] == 255 && b[14] == 255 && b[21] == 0);   /* invalid mix -> ice */
      ps5_led_build_cfg(b, PS5_LED_MIX, 100, 0x640000); CHECK(b[21] == 255 && b[7] == 0);
      ps5_led_build_cfg(b, PS5_LED_BLUE, 100, 0x640000); CHECK(b[7] == 255 && b[21] == 0);     /* mix only for colour 4 */
      ps5_led_var_make(v, PS5_LED_MIX, 40, 0x1e3264);
      CHECK(ps5_led_var_parse(v, 5, &co, &pc, &mx) && co == 4 && pc == 40 && mx == 0x1e3264);
      v[0] = 1; v[1] = 70; CHECK(ps5_led_var_parse(v, 2, &co, &pc, &mx) && co == 1 && pc == 70 && mx == PS5_LED_DEFAULT_MIX);
      v[0] = 4; CHECK(!ps5_led_var_parse(v, 2, &co, &pc, &mx));                          /* v1.1 form has no mix */
      v[0] = 5; CHECK(!ps5_led_var_parse(v, 5, &co, &pc, &mx));
      v[0] = 4; v[4] = 101; CHECK(!ps5_led_var_parse(v, 5, &co, &pc, &mx));
      CHECK(!ps5_led_var_parse(v, 3, &co, &pc, &mx));
      CHECK(PS5_LED_DEFAULT_COLOR == PS5_LED_ICE && PS5_LED_DEFAULT_BRIGHTNESS == 50); }
    ps5_led_build(b, PS5_LED_ICE, 100); CHECK(b[7] == 255 && b[14] == 255 && b[21] == 0);  /* ice = blue + white together */
    ps5_led_build_raw(b, 0, 0, 0); CHECK(!memcmp(b, off, 25));
    ps5_led_build_raw(b, 300, 128, 7); CHECK(b[7] == 255 && b[14] == 128 && b[21] == 7 && b[9] == 3);
    printf(fails ? "%d FAILED\n" : "ps5-led: all ok\n", fails); return fails != 0;
}
