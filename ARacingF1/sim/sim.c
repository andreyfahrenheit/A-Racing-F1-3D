/* The game for the browser: core.h + game.h compiled to WebAssembly.
 * Same code as on the Arduboy; the page supplies the screen, the buttons,
 * the FX chip (fxdata.bin) and the speaker. */
#define AR_HOST
#include <stdint.h>
#include <string.h>

/* the Arduboy2 button bits */
#define LEFT_BUTTON  32
#define RIGHT_BUTTON 64
#define UP_BUTTON    128
#define DOWN_BUTTON  16
#define A_BUTTON     8
#define B_BUTTON     4

#define IMPORT(n) __attribute__((import_module("env"), import_name(n)))
#define EXPORT(n) __attribute__((export_name(n)))

void *memset(void *d, int c, size_t n) { uint8_t *p = d; while (n--) *p++ = (uint8_t)c; return d; }
void *memcpy(void *d, const void *s, size_t n) { uint8_t *p = d; const uint8_t *q = s; while (n--) *p++ = *q++; return d; }

static uint8_t fx_buf[1 << 18];
const uint8_t *fx_mem = fx_buf;
uint32_t fx_pos;

#include "../core.h"

uint8_t fbuf[1024];
uint8_t *fb = fbuf;
Game g;
Opp opp[N_OPP];
uint8_t invTrack = 0, invCar = 0;

IMPORT("plat_tune")  void js_tune(uint32_t a);
IMPORT("plat_gray")  uint32_t js_gray(uint32_t m);
IMPORT("plat_sound") void js_sound(uint32_t on);
IMPORT("plat_engine") void js_engine(uint32_t top);
void plat_engine(uint16_t top) { js_engine(top); }
void plat_tune(uint16_t a) { js_tune(a); }
uint8_t plat_gray(uint8_t m) { return (uint8_t)js_gray(m); }
void plat_sound(uint8_t on) { js_sound(on); }

#include "../game.h"

EXPORT("fx")    uint8_t *ex_fx(void) { return fx_buf; }
EXPORT("fb")    uint8_t *ex_fb(void) { return fbuf; }
EXPORT("frame") void ex_frame(uint32_t btn, uint32_t now) { game_frame((uint8_t)btn, (uint16_t)now); }
EXPORT("sound") void ex_sound(uint32_t on) { sndOn = (uint8_t)on; }
EXPORT("state") uint32_t ex_state(void) { return st; }

/* test only: a driver for recordings -- aims ahead along the centreline,
 * pulled back to the middle, and brakes to the corner speeds the track carries */
static int32_t ap_pct = 95, ap_lead = 3, ap_ahead = 2, ap_lat = 4;
EXPORT("autoset") void ex_autoset(int32_t pct, int32_t lead, int32_t ahead, int32_t lat)
{ ap_pct = pct; ap_lead = lead; ap_ahead = ahead; ap_lat = lat; }
EXPORT("autodrive") uint32_t ex_auto(void)
{
    uint8_t s2 = (uint8_t)((g.seg + ap_ahead) & (CEN_N - 1));
    int16_t err = (int16_t)((CEN(s2, 10) - latU * ap_lat - g.yaw) & ANG_MASK);
    if (err > 512) err -= 1024;
    err -= g.yawRate * ap_lead;
    fx vf = ((int32_t)g.vx * fsin(g.yaw) + (int32_t)g.vz * fcos(g.yaw)) >> 14;
    int16_t vl = 100;
    for (uint8_t k = 1; k <= 3; k++) { int16_t v = CEN((uint8_t)((g.seg + k) & (CEN_N - 1)), 9); if (v < vl) vl = v; }
    int32_t lim = (int32_t)V_MAX * vl / 100 * ap_pct / 100;
    uint32_t b = 0;
    if (vf < lim) b |= A_BUTTON; else if (vf > lim + 60) b |= B_BUTTON;
    if (err < -5) b |= LEFT_BUTTON;
    if (err > 5) b |= RIGHT_BUTTON;
    return b;
}
EXPORT("speed") int32_t ex_speed(void) { return ((int32_t)g.vx * fsin(g.yaw) + (int32_t)g.vz * fcos(g.yaw)) >> 14; }
EXPORT("place") int32_t ex_place(void) { return g.place; }
EXPORT("lap") uint32_t ex_lap(void) { return g.lap | (g.camYaw << 8); }
