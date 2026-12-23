// =====================================================================
//  A-Racing F1 3D -- core engine, demo 2 (filled + dithered)
//
//  Flat-shaded solid polygons on a 1-bit 128x64 screen, in the spirit of
//  Virtua Racing. Shared verbatim by the Arduboy sketch and the host test
//  harness; contains no Arduino-specific code.
//
//  Two things shape the whole design:
//   * 2.5 KB of SRAM means nothing per-vertex can be cached, so faces are
//     transformed on demand and only a small draw list survives a frame.
//   * The Arduboy framebuffer is column-major (a byte is 8 stacked pixels),
//     so polygons are filled as vertical byte runs. A dither pattern that
//     repeats every 4 rows then fits a byte exactly twice, which makes the
//     tone of a column a single constant.
// =====================================================================
#pragma once
#include <stdint.h>
#include "tracks.h"
#include "car.h"
#include "opp.h"
#include "fxlite.h"

#ifdef AR_HOST
  #include <string.h>
  #define pgm_read_byte(a)  (*(const uint8_t *)(a))
  #define pgm_read_word(a)  (*(const uint16_t *)(a))
  #define RDB(a)            ((int8_t)(a))
  #define RDUB(a)           ((uint8_t)(a))
  #define RDW(a)            ((int16_t)(a))
  #define RDUW(a)           ((uint16_t)(a))
  #define RDPTR(a)          (a)
#else
  #include <avr/pgmspace.h>
  #define RDB(a)            ((int8_t)pgm_read_byte(&(a)))
  #define RDUB(a)           ((uint8_t)pgm_read_byte(&(a)))
  #define RDW(a)            ((int16_t)pgm_read_word(&(a)))
  #define RDUW(a)           ((uint16_t)pgm_read_word(&(a)))
  #define RDPTR(a)          ((const char *)pgm_read_word(&(a)))
#endif

typedef int32_t fx;                 // Q8 world units (1 unit = 256)
#define FX_ONE      256
#define TO_FX(i)    ((fx)(i) << 8)

// ------------------------------------------------------- screen / lens
#define SCR_W       128
#define SCR_H        64
// The backdrop -- a drawn sky and treeline over a grass dither -- replaces
// the black clear. Its picture fixes where the horizon is (bg.h); without it
// the old horizon at row 12 is used.
#ifndef BACKDROP
#define BACKDROP     1
#endif
#if BACKDROP
#define HORIZON      BG_HORIZON
#else
#define HORIZON      12
#endif
#define FOCAL        96             // ~67 deg horizontal field of view
#define NEAR_Z      (FX_ONE * 3)
// The re-modelled track is one road and nothing else: 120 triangles where the
// forest build had 233, and barely two per node instead of nearly four. That
// buys a longer view, which a wide circuit with 400-unit straights badly needs
// -- at 340 units the tarmac used to vanish into black less than four seconds
// ahead. The window in nodes grows with it, since a node is now ~42 units
// rather than ~25.
#define FAR_Z       500             // draw distance, world units
#define SEG_AHEAD    13             // road nodes drawn in front of the car
#define SEG_BEHIND    2
static uint8_t segBehind = SEG_BEHIND;
#define MAX_DRAW     36             // faces that can reach the screen at once (peak seen: 33)
#define SLAB_REACH   48             // farthest a face centre sits from its near edge

// -------------------------------------------------------------- angles
#define ANG_FULL   1024
#define ANG_MASK   1023
#define ANG_Q       256

// A quarter period at every fourth step, interpolated in between. The error
// is under two parts in sixteen thousand, and it gives back 384 bytes.
static const int16_t sinq[65] PROGMEM = {
0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756, 5139, 5520, 5897, 6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434, 9760, 10080, 10394, 10702, 11003, 11297, 11585, 11866, 12140, 12406, 12665, 12916, 13160, 13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978, 15137, 15286, 15426, 15557, 15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379, 16384 };

static int16_t sinq4(int16_t a)                 // a in 0..256
{
    uint8_t i = (uint8_t)(a >> 2), f = (uint8_t)(a & 3);
    int16_t lo = RDW(sinq[i]);
    if (!f) return lo;
    return (int16_t)(lo + (((int32_t)(RDW(sinq[i + 1]) - lo) * f) >> 2));
}
static int16_t fsin(int16_t a)
{
    a &= ANG_MASK;
    if (a <= 256)  return sinq4(a);
    if (a <= 512)  return sinq4(512 - a);
    if (a <= 768)  return (int16_t)(-sinq4(a - 512));
    return (int16_t)(-sinq4(1024 - a));
}
static int16_t fcos(int16_t a) { return fsin(a + ANG_Q); }

// ------------------------------------------------------------- dithering
// Ordered 4x4 Bayer. A framebuffer byte spans 8 rows = two whole periods, so
// the byte depends only on the column and the tone: 20 bytes of table, and a
// filled column is a run of identical bytes.
static const uint8_t dith[7][4] PROGMEM = {
    { 0x00, 0x00, 0x00, 0x00 },   // S0  #000000   0/16  black
    { 0x11, 0x00, 0x44, 0x00 },   // S1  #222222   2/16
    { 0x55, 0x00, 0x55, 0x00 },   // S2  #444444   4/16
    { 0x55, 0xAA, 0x55, 0xAA },   // S3  #808080   8/16  flat grey in GrayMode
    { 0x55, 0xBB, 0x55, 0xEE },   // S4  #999999  10/16
    { 0x55, 0xFF, 0x55, 0xFF },   // S5  #BBBBBB  12/16
    { 0xFF, 0xFF, 0xFF, 0xFF },   // S6  #FFFFFF  16/16  white
};

extern uint8_t *fb;                 // 1024 bytes, supplied by the platform

#ifdef AR_PROFILE
extern uint32_t pf_col, pf_tri, pf_div, pf_rot, pf_face, pf_byte, pf_hit;
#define PF(x) (x)++
#else
#define PF(x)
#endif


// The two .mtl files number their greys in opposite directions (see README),
// so which end of the ramp a model means is a per-model switch, not a fact.
extern uint8_t invTrack, invCar;
#define SHADE(s, inv)  ((uint8_t)((inv) ? 6 - (s) : (s)))

// face record flags in *_ss: bits 0-2 shade, 3-8 node, 9 two-sided,
// 14 three corners only
#define TRI_BIT 0x4000


// Per column, the topmost row already covered by something nearer. The track
// is drawn near to far, so anything below this line is settled and a farther
// polygon only has to paint what pokes out above it. On a ground-plane scene
// that turns ten painted columns per screen column into a little over one,
// and column setup is where most of a frame goes.
static uint8_t ytop[SCR_W];
static uint8_t occl = 1;

// Opaque vertical run: overwrites what is there, so it assigns through a mask
// rather than ORing.
// top and bottom masks of a run inside one byte (variable shifts are a loop on AVR)
static const uint8_t maskFrom[8] PROGMEM = { 0xFF, 0xFE, 0xFC, 0xF8, 0xF0, 0xE0, 0xC0, 0x80 };
static const uint8_t maskTo[8]   PROGMEM = { 0x01, 0x03, 0x07, 0x0F, 0x1F, 0x3F, 0x7F, 0xFF };
static inline __attribute__((always_inline)) void span(int16_t x, int16_t y0, int16_t y1, uint8_t shade)
{
    if (y0 < 0) y0 = 0;
    if (y1 > SCR_H - 1) y1 = SCR_H - 1;
    if (occl) {
        int16_t lim = (int16_t)ytop[x] - 1;
        // The line may only move up when this run actually touches what is
        // already covered. A run that stops short leaves a gap below it that
        // nothing has painted yet, and claiming otherwise punches holes in
        // the road -- which is exactly what happened the first time round.
        uint8_t joins = (y1 >= lim);
        if (y1 > lim) y1 = lim;
        if (y0 > y1) return;
        if (joins && y0 < (int16_t)ytop[x]) ytop[x] = (uint8_t)y0;
    }
    if (y0 > y1) return;
    uint8_t d = RDUB(dith[shade][x & 3]);
    uint8_t p0 = (uint8_t)(y0 >> 3), p1 = (uint8_t)(y1 >> 3);
#ifdef AR_PROFILE
    pf_byte += p1 - p0 + 1;
#endif
    uint8_t *p = fb + ((uint16_t)p0 << 7) + x;
    uint8_t m = RDUB(maskFrom[y0 & 7]), me = RDUB(maskTo[y1 & 7]);
    if (p0 == p1) {
        m &= me;
        *p = (uint8_t)((*p & ~m) | (d & m));
        return;
    }
    *p = (uint8_t)((*p & ~m) | (d & m));
    p += SCR_W;
    for (uint8_t q = (uint8_t)(p0 + 1); q < p1; q++) { *p = d; p += SCR_W; }
    *p = (uint8_t)((*p & ~me) | (d & me));
}

// ------------------------------------------------------------ 3x5 font
// font.h (fontgen.py): 0-9, A-Z, the HUD's lowercase and a few signs.
#include "font.h"
#define GL_G   (10 + 'G' - 'A')
#define GL_EX  (GL_LOWER + 12)     // '!'

// "km/h" in the same 5-row hand, column by column
static const uint8_t kmhLbl[17] PROGMEM = {
    0x1F,0x04,0x1A, 0x00,
    0x1E,0x02,0x1E,0x02,0x1C, 0x00,
    0x18,0x04,0x03, 0x00,
    0x1F,0x04,0x1C };

// one pixel, white (ink 1) or black (0); everything that is not a polygon
// goes through here
static void __attribute__((noinline)) pix(int16_t x, int16_t y, uint8_t ink)
{
    if ((uint16_t)x >= SCR_W || (uint16_t)y >= SCR_H) return;
    uint8_t *p = fb + ((uint16_t)(y >> 3) << 7) + x, m = (uint8_t)(1 << (y & 7));
    if (ink) *p |= m; else *p &= (uint8_t)~m;
}
#define plot(x, y)   pix((x), (y), 1)
static void __attribute__((noinline)) fill(int16_t x0, int16_t y0, uint8_t w, uint8_t h, uint8_t ink)
{
    for (uint8_t j = 0; j < h; j++)
        for (uint8_t i = 0; i < w; i++) pix(x0 + i, y0 + j, ink);
}
static void __attribute__((noinline)) glyph_at(int16_t x, int16_t y, uint8_t gl, uint8_t ink)
{
    for (uint8_t c = 0; c < 3; c++) {
        uint8_t bits = RDUB(font3[gl * 3 + c]);
        for (uint8_t r = 0; r < 5; r++)
            if (bits & (1 << r)) pix(x + c, y + r, ink);
    }
}
// digits knocked out of whatever is behind them
static void number(int16_t x, int16_t y, uint16_t v, uint8_t digits)
{
    fill(x, y, (uint8_t)(digits * 4 - 1), 5, 0);
    while (digits--) { glyph_at(x + digits * 4, y, (uint8_t)(v % 10), 1); v /= 10; }
}

// =====================================================================
//  Game state
// =====================================================================
typedef struct {
    fx      px, py, pz;
    fx      vx, vz;
    int16_t yaw, camYaw, steer, yawRate, roll, pitch;
    uint8_t seg, offTrack, hitWall, lap, slide, gear, place;
    uint16_t lapTicks, lastLap;
    uint8_t crossed;
    uint8_t spin, ghost;            // crash: frames of spin left, then of blinking
    uint8_t count;                  // start countdown, frames
    uint8_t camNear;                // which view is asked for
    int16_t camT;                   // where the camera is: 0 far .. 256 near
    int8_t  spinDir;
    uint8_t laps;                   // the race distance
} Game;

extern Game g;

// =====================================================================
//  Handling -- arcade, in the AM2 manner
//
//  Not a simulation. The car points where you steer it; what the tyres
//  decide is whether the car goes there. When the lateral demand of the
//  requested yaw rate outruns the grip budget, a slide meter fills, grip
//  drops, and the velocity vector stops following the nose -- that is the
//  drift. A weathervane term pulls the nose back toward the direction of
//  travel so the slide is catchable on a d-pad, which has no small inputs.
// =====================================================================
// Top speed was 89 units a second -- eight car lengths -- which read as about
// half of the 320 km/h on the speedometer. 1140 is half as fast again, twelve
// car lengths a second. Everything that has to keep its feel at the higher
// speed is scaled with it: thrust per gear and the brake by the same 1.5, so
// the car still reaches top speed and stops in the same number of seconds,
// and the grip budget, so a slide still starts at the same yaw rate.
#define V_MAX     1140       // Q8 units/frame at 30 Hz (~134 u/s)
#define BRAKE       20
#define DRAG_SH      7
#define STEER_MAX   14       // angle steps per frame at full lock, low speed
#define STEER_RATE  40       // how fast the wheel winds on  (/256 per frame)
#define STEER_BACK  80       // ... and how fast it self-centres
#define STEER_FADE 120       // lock lost by V_MAX  (/256)
#define YAW_ACC      3       // the car has rotational inertia, so yaw ramps
#define GRIP_BUD   165       // lateral budget before the tyres let go
#define GRIP_ON    150       // sideways velocity killed per frame, gripping
#define GRIP_SLIDE  34       // ... and while sliding
#define GRIP_OFF    45       // ... on the grass
#define SLIDE_UP      4      // slide meter gain per unit of excess demand
#define SLIDE_DOWN    9      // ... and how fast it settles
#define BRAKE_SLIDE  14      // braking lightens the rear: this is brake-drift
#define POWER_SLIDE   3      // throttle sustains a slide once it is on
#define ALIGN        26      // weathervane: nose pulled toward the travel line
#define SCRUB        70      // speed lost to a slide
// Two chase views, as in Virtua Racing: the far one, and a near one that sits
// closer and lower behind the car. UP swaps them; the camera glides across in
// about half a second rather than cutting.
#define CAM_FAR_D   27
#define CAM_FAR_H   10
#ifndef CAM_NEAR_D
#define CAM_NEAR_D  17
#endif
#ifndef CAM_NEAR_H
#define CAM_NEAR_H   7
#endif
#define CAR_HALF     3       // half the car's width, world units
#define RUNOFF       7       // tarmac edge -> barrier, world units
#define BANK_G      70       // how hard a banked corner leans the car inward
#define N_OPP        5       // rivals in the field
#define OPP_LOD     50       // beyond this many units the low model is used
#define MAX_CARS     4       // cars drawn at once, nearest first
#define OPP_R2      40       // contact radius squared, world units

// A crash, the Virtua Racing way. Scraping a barrier or rubbing a rival only
// costs speed; hitting either hard spins the car flat on the road, it blinks,
// and it is put back on the centre of the track from a standstill. "Hard" is
// measured as the velocity going INTO the obstacle, so the same impact speed
// is forgiven at a glancing angle and punished head-on. The verge has already
// bled off a good part of the speed by the time the barrier is reached --
// flat out with the wheel held over for a third of a second arrives at about
// 200 into the wall, a two-frame flick at about 20 -- so an eighth of top
// speed sits between a mistake and a crash.
#define CRASH_WALL  (V_MAX / 8)
#define CRASH_OPP   (V_MAX / 4)  // closing speed on a rival
#define SPIN_STEPS  27           // ~0.9 s of spinning
#define SPIN_RATE   64           // angle steps per frame at the start of it
#define GHOST_STEPS 45           // blinking after the reset; rivals pass through

// laps are chosen in the menu (g.laps); five is Big Forest in the arcade game
#define RACE_LAPS   5

// start lights: three a second apart, then GO! for two thirds of a second
// while the race is already on
#define COUNT_STEP  30
#define GO_STEPS    20
#define COUNT_START (3 * COUNT_STEP + GO_STEPS)

// four speeds, falling torque. Nothing here needs to be a real gearbox --
// it exists because uneven acceleration is half of what the era felt like.
// constant thrust per gear; drag sets the top speed, the gear sets how hard
// it pulls to get there
static const uint8_t gearTq[4] PROGMEM = { 27, 20, 15, 11 };

// The circuit being driven: its descriptor, copied out of trackDefs.
static TrackDef T;

// The centreline lives on the FX chip, 17 bytes a node: the five fields that
// need a word, then the seven that fit a byte. Physics reads it constantly --
// the player's few nodes, each rival's two -- so the nodes last read are kept
// in a small direct-mapped cache; a miss is one short burst off the chip.
// CEN() keeps the old field numbering so nothing else had to change.
//   0 x  1 y  2 z  3 left  4 right  5 rightX  6 rightZ
//   7 cross-slope Q8  8 roll  9 speed %  10 heading  11 node length
static const uint8_t cenMap[12] PROGMEM = { 0,128,1,129,130,2,3,131,132,133,4,134 };
#define CEN_CACHE 16
static uint8_t cen_tag[CEN_CACHE];              // node + 1, 0 = empty
static uint8_t cen_buf[CEN_CACHE][CEN_REC];
#ifdef AR_PROFILE
extern uint32_t pf_cmiss;
#endif
static int16_t CEN(uint8_t i, uint8_t k)
{
    uint8_t sl = (uint8_t)(i & (CEN_CACHE - 1));
    uint8_t *p = cen_buf[sl];
    if (cen_tag[sl] != (uint8_t)(i + 1)) {
#ifdef AR_PROFILE
        pf_cmiss++;
#endif
        fx_seek(T.cen + (uint32_t)i * CEN_REC);
        for (uint8_t b = 0; b < CEN_REC; b++) p[b] = fx_read();
        fx_end();
        cen_tag[sl] = (uint8_t)(i + 1);
    }
    uint8_t m = RDUB(cenMap[k]);
    if (m & 128) return (int8_t)p[10 + (m & 7)];
    return (int16_t)(p[m * 2] | (p[m * 2 + 1] << 8));
}

// pick a circuit: its descriptor, and forget the old one's centreline
static void __attribute__((noinline)) track_load(uint8_t t)
{
#ifdef AR_HOST
    memcpy(&T, &trackDefs[t], sizeof T);
#else
    memcpy_P(&T, &trackDefs[t], sizeof T);
#endif
    memset(cen_tag, 0, sizeof cen_tag);
}

#ifdef AR_PROFILE
int32_t dbg_into;
#endif
static void __attribute__((noinline)) crash(int8_t dir)
{
    g.spin = SPIN_STEPS;
    g.spinDir = dir;
}

static int16_t latU;                // distance right of the centreline, units
static void track_query(void)
{
    int32_t best = 0x7FFFFFFF;
    uint8_t bi = g.seg;
    for (int8_t d = -4; d <= 4; d++) {
        uint8_t i = (uint8_t)((g.seg + d + CEN_N) & (CEN_N - 1));
        int32_t dx = (g.px >> 8) - CEN(i, 0), dz = (g.pz >> 8) - CEN(i, 2);
        int32_t d2 = dx * dx + dz * dz;
        if (d2 < best) { best = d2; bi = i; }
    }
    if (bi == 0 && g.seg >= CEN_N - 4 && !g.crossed) {
        g.lap++; g.lastLap = g.lapTicks; g.lapTicks = 0; g.crossed = 1;
    }
    if (bi > 4 && bi < CEN_N - 4) g.crossed = 0;
    g.seg = bi;

    // signed distance from the centreline, positive to the right of travel
    int16_t rx = CEN(bi, 5), rz = CEN(bi, 6);           // unit right vector, Q14
    fx dx = g.px - TO_FX(CEN(bi, 0));
    fx dz = g.pz - TO_FX(CEN(bi, 2));
    fx lat = ((int32_t)dx * rx + (int32_t)dz * rz) >> 14;
    latU = (int16_t)(lat >> 8);

    int16_t lim = (int16_t)((lat >= 0 ? CEN(bi, 4) : CEN(bi, 3)) - CAR_HALF);
    if (lim < 1) lim = 1;
    fx edge = TO_FX(lim);
    fx alat = lat < 0 ? -lat : lat;
    g.offTrack = alat > edge;

    // barrier: sit the car back on the limit, wipe the velocity into the wall
    // and scrub some speed. Scraping along it is meant to be survivable.
    g.hitWall = 0;
    fx wall = edge + TO_FX(RUNOFF);
    if (alat > wall) {
        fx push = alat - wall;
        if (lat < 0) push = -push;
        g.px -= ((int32_t)push * rx) >> 14;
        g.pz -= ((int32_t)push * rz) >> 14;
        fx vlat = ((int32_t)g.vx * rx + (int32_t)g.vz * rz) >> 14;
        if ((lat > 0) == (vlat > 0)) {
            fx into = vlat < 0 ? -vlat : vlat;
#ifdef AR_PROFILE
            if (into > dbg_into) dbg_into = into;
#endif
            if (into > CRASH_WALL && !g.spin && !g.ghost) crash(lat > 0 ? 1 : -1);
            g.vx -= ((int32_t)vlat * rx) >> 14;
            g.vz -= ((int32_t)vlat * rz) >> 14;
            g.vx -= g.vx >> 4;
            g.vz -= g.vz >> 4;
            g.hitWall = 1;
            // Straighten the nose along the barrier while scraping. Without
            // this a car that hits the wall head-on points into it, every
            // scrap of thrust goes into the wall, and it is stuck for good.
            {
                int16_t cs = fcos(g.yaw), sn = fsin(g.yaw);
                int32_t al = -(int32_t)rz * cs - (int32_t)rx * sn;
                g.yaw = (int16_t)((g.yaw + (al > 0 ? 3 : -3)) & ANG_MASK);
                g.yawRate -= g.yawRate >> 1;
            }
        }
    }
    // ---- the road is banked, so the surface under the car depends on how
    // far across it the car is sitting, and gravity leans it down the slope
    int16_t slope = CEN(bi, 7);
    fx surf = TO_FX(CEN(bi, 1)) + (((int32_t)lat * slope) >> 8);
    g.py += (surf - g.py) >> 2;
    int16_t wantRoll = CEN(bi, 8);
    g.roll += (int16_t)((wantRoll - g.roll) >> 2);
    // and climbs: the nose follows the road's rise over the nodes either side.
    // Angle steps = rise / run * 1024 / 2pi; nodes are ~42-47 units on every
    // circuit, so over two of them that is rise * 15/8 (a shift, no divide)
    {
        int16_t rise = (int16_t)(CEN((uint8_t)((bi + 1) & (CEN_N - 1)), 1) - CEN((uint8_t)((bi - 1) & (CEN_N - 1)), 1));
        g.pitch += (int16_t)((((rise * 15) >> 3) - g.pitch) >> 2);
    }
    if (slope) {
        fx pull = ((int32_t)slope * BANK_G) >> 8;
        g.vx -= ((int32_t)pull * rx) >> 14;
        g.vz -= ((int32_t)pull * rz) >> 14;
    }
}

static void opp_update(void);
static void opp_contact(void);

// ---- skid marks ------------------------------------------------------------
// Twelve points shared by every car, oldest overwritten first. A point is
// laid every few units while a car slides hard (or spins, or a rival takes a
// tight corner on the limit); one that continues its car's previous point
// is joined to it by two dark strips, one per rear wheel.
#define SKID_N     12
#define SKID_GAP    6       // units between points
#define SKID_BETA  18       // slip that leaves rubber: ~16 degrees
#define SKID_VLIM  62       // rivals: only in corners slower than this % of top speed
typedef struct { int16_t x, z; int8_t y; uint8_t info; } Skid;   // info: 0x80 used, 0x08 joined, 0-2 car
static Skid skid[SKID_N];
static uint8_t skidHead, skidOn;     // next slot; per car, whether its streak runs
static uint8_t skidNow;              // the player is sliding hard (the squeal)

// the newest point of car o at least `from` points old, or -1
static int8_t __attribute__((noinline)) skid_find(uint8_t o, uint8_t from)
{
    int8_t j = (int8_t)(skidHead - 1 - from);
    for (uint8_t a = from; a < SKID_N; a++, j--) {
        if (j < 0) j += SKID_N;
        if ((skid[j].info & 0x87) == (0x80 | o)) return j;
    }
    return -1;
}
static void __attribute__((noinline)) skid_mark(uint8_t o, uint8_t on, int16_t x, int16_t z, int8_t y)
{
    uint8_t bit = (uint8_t)(1 << o);
    if (!on) { skidOn &= (uint8_t)~bit; return; }
    if (skidOn & bit) {
        int8_t j = skid_find(o, 0);
        if (j >= 0) {
            int16_t dx = (int16_t)(x - skid[j].x), dz = (int16_t)(z - skid[j].z);
            if (dx < 0) dx = (int16_t)-dx;
            if (dz < 0) dz = (int16_t)-dz;
            if (dx + dz < SKID_GAP) return;
        }
    }
    Skid *k = &skid[skidHead];
    k->x = x; k->z = z; k->y = y;
    k->info = (uint8_t)(0x80 | o | ((skidOn & bit) ? 0x08 : 0));
    skidHead = (uint8_t)(skidHead + 1 == SKID_N ? 0 : skidHead + 1);
    skidOn |= bit;
}

// The spin itself: no control, the car turns flat on the road while what
// speed it had bleeds away, and the camera holds the line of the track rather
// than whirling with it. When it is over the car is put on the centreline
// where it stopped, pointing down the road, at a standstill.
static void spin_update(void)
{
    g.spin--;
    int16_t rate = (int16_t)(8 + ((int32_t)(SPIN_RATE - 8) * g.spin) / SPIN_STEPS);
    g.yaw = (int16_t)((g.yaw + g.spinDir * rate) & ANG_MASK);
    g.vx -= g.vx >> 2;
    g.vz -= g.vz >> 2;
    g.px += g.vx;
    g.pz += g.vz;
    g.steer = 0; g.yawRate = 0; g.slide = 0;
    track_query();
    int16_t head = CEN(g.seg, 10);
    int16_t d = (int16_t)((head - g.camYaw) & ANG_MASK);
    if (d > 512) d -= 1024;
    g.camYaw = (int16_t)((g.camYaw + (d >> 2)) & ANG_MASK);
    if (!g.spin) {
        fx lat = ((int32_t)(g.px - TO_FX(CEN(g.seg, 0))) * CEN(g.seg, 5)
                + (int32_t)(g.pz - TO_FX(CEN(g.seg, 2))) * CEN(g.seg, 6)) >> 14;
        g.px -= ((int32_t)lat * CEN(g.seg, 5)) >> 14;
        g.pz -= ((int32_t)lat * CEN(g.seg, 6)) >> 14;
        g.yaw = head;
        g.vx = g.vz = 0;
        g.ghost = GHOST_STEPS;
    }
}

// a fifth of the way there each frame, at least one step: eases out, done
// in about half a second
static void cam_glide(void)
{
    int16_t d = (int16_t)((g.camNear ? 256 : 0) - g.camT);
    int16_t st = d / 5;
    if (!st) st = d;
    g.camT += st;
}

static void car_update(uint8_t up, uint8_t down, uint8_t left, uint8_t right)
{
    cam_glide();
    if (g.count > GO_STEPS) { g.count--; return; }   // lights: nobody moves
    if (g.count) g.count--;                          // GO! is still on screen
    if (g.spin) {
        spin_update();
        // marks while it spins; the reset onto the centreline ends the streak,
        // or a strip would join where it stopped to where it was put back
        skid_mark(N_OPP, skidNow = (g.spin != 0), (int16_t)(g.px >> 8), (int16_t)(g.pz >> 8), (int8_t)(g.py >> 8));
        opp_update();
        g.lapTicks++;
        return;
    }
    if (g.ghost) g.ghost--;

    // ---- the wheel winds on and self-centres, because a d-pad cannot ----
    int16_t want = left ? -256 : (right ? 256 : 0);
    int16_t rate = want ? STEER_RATE : STEER_BACK;
    int16_t ds = want - g.steer;
    if (ds >  rate) ds =  rate;
    if (ds < -rate) ds = -rate;
    g.steer += ds;

    int16_t c = fcos(g.yaw), s = fsin(g.yaw);
    fx vf = ((int32_t)g.vx * s + (int32_t)g.vz * c) >> 14;   // along the nose
    fx vl = ((int32_t)g.vx * c - (int32_t)g.vz * s) >> 14;   // out the side

    // ---- engine and brakes -------------------------------------------
    fx av = vf < 0 ? -vf : vf;
    uint8_t gear = (uint8_t)(av >= V_MAX * 3 / 4 ? 3 : av >= V_MAX / 2 ? 2
                           : av >= V_MAX / 4 ? 1 : 0);
    g.gear = gear;
    if (up && vf < V_MAX) vf += RDUB(gearTq[gear]);
    if (down) {
        // the brake stops the car; reverse is a separate, slow thing you get
        // only once it is already stopped
        if (vf > 0) { vf -= BRAKE; if (vf < 0) vf = 0; }
        else { vf -= BRAKE / 4; if (vf < -V_MAX / 8) vf = -V_MAX / 8; }
    }
    vf -= vf >> DRAG_SH;
    if (vf > V_MAX) vf = V_MAX;
    if (g.offTrack) vf -= vf >> 4;
    av = vf < 0 ? -vf : vf;

    // ---- how hard the driver is asking the car to rotate --------------
    int16_t auth = (int16_t)(256 - (int32_t)av * STEER_FADE / V_MAX);
    if (auth < 40) auth = 40;
    int16_t targetYaw = (int16_t)(((int32_t)g.steer * STEER_MAX * auth) >> 16);
    if (av < 60) targetYaw = (int16_t)(((int32_t)targetYaw * av) / 60);  // parked cars do not turn
    if (vf < 0) targetYaw = (int16_t)(-targetYaw);

    // ---- grip budget: lateral demand is speed times rotation ----------
    int16_t dem = (int16_t)(((int32_t)av * (targetYaw < 0 ? -targetYaw : targetYaw)) >> 5);
    int16_t bud = g.offTrack ? GRIP_BUD / 2 : GRIP_BUD;
    int16_t slide = g.slide;
    if (dem > bud) slide += (int16_t)(((dem - bud) * SLIDE_UP) >> 3);
    else           slide -= SLIDE_DOWN;
    if (down && av > V_MAX / 4) slide += BRAKE_SLIDE;      // lighten the rear
    if (up && slide > 40)       slide += POWER_SLIDE;      // and hold it there
    // at a crawl there is no such thing as a slide: any sideways scrap of
    // velocity reads as a huge slip angle and the car would spin on the spot
    if (av < 60) slide -= 16;
    if (slide < 0) slide = 0;
    if (slide > 255) slide = 255;
    g.slide = (uint8_t)slide;

    // ---- rotation has inertia -----------------------------------------
    int16_t dy = (int16_t)(targetYaw - g.yawRate);
    if (dy >  YAW_ACC) dy =  YAW_ACC;
    if (dy < -YAW_ACC) dy = -YAW_ACC;
    g.yawRate += dy;

    // ---- weathervane: the rear tyres drag the nose back into line -----
    // Kept out of yawRate on purpose. yawRate is the car answering the
    // wheel and must stay bounded by it; the weathervane is a transient
    // that would otherwise accumulate frame on frame and spin the car.
    fx den = av > 48 ? av : 48;
    int16_t beta = (int16_t)(((int32_t)vl << 6) / den);    // ~64 * tan(slip)
    if (beta > 255) beta = 255; else if (beta < -255) beta = -255;
    int16_t yawStep = g.yawRate;
    if (av > 48) yawStep = (int16_t)(yawStep + (((int32_t)beta * ALIGN) >> 8));

    // ---- what the tyres hold, and what becomes a slide ----------------
    int16_t k = g.offTrack ? GRIP_OFF
                           : (int16_t)(GRIP_ON - (((GRIP_ON - GRIP_SLIDE) * slide) >> 8));
    vl -= ((int32_t)vl * k) >> 8;
    if (av < 60) vl -= vl >> 1;            // and the same at a crawl

    // sliding sideways scrubs speed off, which is what stops a drift being
    // a free corner
    uint8_t hard;
    {
        int16_t ab = beta < 0 ? (int16_t)(-beta) : beta;
        vf -= (fx)(((int32_t)av * ab * SCRUB) >> 16);
        hard = ab >= SKID_BETA && av > V_MAX / 5;
    }

    // ---- back to the world with the OLD heading, then turn ------------
    g.vx = ((int32_t)vf * s + (int32_t)vl * c) >> 14;
    g.vz = ((int32_t)vf * c - (int32_t)vl * s) >> 14;
    g.yaw = (int16_t)((g.yaw + yawStep) & ANG_MASK);

    g.px += g.vx;
    g.pz += g.vz;
    track_query();
    skid_mark(N_OPP, skidNow = hard, (int16_t)(g.px >> 8), (int16_t)(g.pz >> 8), (int8_t)(g.py >> 8));

    int16_t d = (int16_t)((g.yaw - g.camYaw) & ANG_MASK);
    if (d > 512) d -= 1024;
    g.camYaw = (int16_t)((g.camYaw + (d >> 2)) & ANG_MASK);

    opp_update();
    opp_contact();
    g.lapTicks++;
}

// =====================================================================
//  Renderer
// =====================================================================
// z: sort key; bit 15 set for a car face (one pass never mixes the two)
typedef struct { uint8_t face; uint16_t z; } Draw;

static Draw dlist[MAX_DRAW];
static uint8_t dn;

static fx camX, camY, camZ;
static int16_t camC, camS, relC, relS;
static fx carCX, carCY, carCZ;      // car origin in camera space


// World -> camera for Q8 offsets. Multiplying a Q8 offset straight by a Q14
// sine overflows int32 past 512 units, and with the view out to 500 units a
// far corner of a far slab is past that: it wrapped to behind the camera and
// the near-plane clip turned the slab into a wedge across half the screen.
// Dropping two fraction bits first moves the limit to 2048 units and keeps a
// sixty-fourth of a unit, far below a pixel.
#define ROTX(dx, dz) ((((int32_t)(dx) >> 2) * camC - ((int32_t)(dz) >> 2) * camS) >> 12)
#define ROTZ(dx, dz) ((((int32_t)(dx) >> 2) * camS + ((int32_t)(dz) >> 2) * camC) >> 12)
// both at once, out of line: one copy of the four multiplies for every caller
static fx __attribute__((noinline)) cam_rot(fx dx, fx dz, fx *rx)
{
    *rx = ROTX(dx, dz);
    return ROTZ(dx, dz);
}

// near first when the occlusion line is in use, far first otherwise
#ifdef AR_PROFILE
uint8_t pf_peak;
#endif
static void dlist_add(uint8_t face, uint8_t src, int16_t z)
{
    if (dn >= MAX_DRAW) return;
#ifdef AR_PROFILE
    if (dn + 1 > pf_peak) pf_peak = (uint8_t)(dn + 1);
#endif
    uint8_t i = dn++;
    uint16_t k = (uint16_t)z | (src ? 0x8000u : 0);
    for (; i; i--) {
        uint16_t z0 = dlist[i - 1].z;
        if (occl ? z0 <= k : z0 >= k) break;
        dlist[i] = dlist[i - 1];
    }
    dlist[i].face = face; dlist[i].z = k;
}

// ---- convex polygon fill, walked column by column ------------------------
// Faces are triangles or flat convex quads (obj2h.py keeps a quad whole only
// when it is both), and near-plane clipping can add one corner, so the fill
// takes up to five. It walks the two chains from the leftmost corner to the
// rightmost together, one screen column at a time: a quad costs one span per
// column where its two triangles used to cost two, since they overlap across
// the diagonal in nearly every column of a road slab.
typedef struct { int16_t x, y; } Pt;

typedef struct { int32_t y, s; int16_t xend; uint8_t a, b; } Edge;

// make e the edge of its chain that covers column x, and its y at x
static void edge_at(Edge *e, const Pt *p, uint8_t n, uint8_t step, uint8_t hi, int16_t x)
{
    for (;;) {
        if (p[e->b].x > p[e->a].x && x <= p[e->b].x) break;
        if (e->b == hi) break;                       // the rightmost corner
        e->a = e->b;
        e->b = (uint8_t)(e->b + step);
        if (e->b >= n) e->b -= n;
    }
    int16_t dx = (int16_t)(p[e->b].x - p[e->a].x);
    int16_t dy = (int16_t)(p[e->b].y - p[e->a].y);
    // the common case fits 16 bits: a third of the price of the long divide
    if (dx <= 0) e->s = 0;
    else if (dy > -128 && dy < 128) e->s = (int16_t)(dy << 8) / dx;
    else e->s = ((int32_t)dy << 8) / dx;
    e->y = ((int32_t)p[e->a].y << 8) + e->s * (x - p[e->a].x);
    e->xend = p[e->b].x;
}

static void __attribute__((noinline)) poly(const Pt *p, uint8_t n, uint8_t shade)
{
    uint8_t lo = 0, hi = 0;
    for (uint8_t i = 1; i < n; i++) {
        if (p[i].x < p[lo].x) lo = i;
        if (p[i].x > p[hi].x) hi = i;
    }
    int16_t xL = p[lo].x, xR = p[hi].x;
    // a face thinner than a column costs more to set up than it paints
    if (xL == xR || xR < 0 || xL > SCR_W - 1) return;
    PF(pf_tri);
    int16_t x = xL < 0 ? 0 : xL;
    int16_t xend = xR > SCR_W - 1 ? SCR_W - 1 : xR;
    Edge A, B;
    A.a = lo; A.b = (uint8_t)(lo + 1 == n ? 0 : lo + 1);
    B.a = lo; B.b = (uint8_t)(lo ? lo - 1 : n - 1);
    edge_at(&A, p, n, 1, hi, x);
    edge_at(&B, p, n, (uint8_t)(n - 1), hi, x);
    for (; x <= xend; x++) {
        if (x > A.xend) edge_at(&A, p, n, 1, hi, x);
        if (x > B.xend) edge_at(&B, p, n, (uint8_t)(n - 1), hi, x);
        int16_t y0 = (int16_t)(A.y >> 8), y1 = (int16_t)(B.y >> 8);
        A.y += A.s; B.y += B.s;
        if (y0 > y1) { int16_t t = y0; y0 = y1; y1 = t; }
        // fully behind what is already settled: skip before paying for a call
        if (occl && y0 >= (int16_t)ytop[x]) continue;
        PF(pf_col);
        span(x, y0, y1, shade);
    }
}

// ---- projection and near-plane clipping ----------------------------------
// n / d for n >> 16 < d, so the quotient fits 16 bits: shift and subtract
static uint16_t udiv_32_16(uint32_t n, uint16_t d)
{
    uint16_t r = (uint16_t)(n >> 16), lo = (uint16_t)n, q = 0;
    for (uint8_t i = 0; i < 16; i++) {
        uint8_t c = (uint8_t)(r >> 15);
        r = (uint16_t)((r << 1) | (lo >> 15));
        lo <<= 1; q <<= 1;
        if (c || r >= d) { r -= d; q |= 1; }
    }
    return q;
}

static Pt __attribute__((noinline)) project(fx rx, fx ry, fx rz)
{
    Pt p;
    PF(pf_div);
    // FOCAL/z: the quotient fits 16 bits and the divisor does too once two
    // of z's eight fraction bits go, so a 32-by-16 divide does it -- half the
    // price of the general 32-bit one the compiler would call
    int32_t inv = udiv_32_16((uint32_t)FOCAL << 14, (uint16_t)(rz >> 2));
    int32_t x = (rx * inv) >> 16;
    int32_t y = (ry * inv) >> 16;
    if (x < -3000) x = -3000; else if (x > 3000) x = 3000;
    if (y < -3000) y = -3000; else if (y > 3000) y = 3000;
    p.x = (int16_t)(SCR_W / 2 + x);
    p.y = (int16_t)(HORIZON + y);
    return p;
}

// Clip a face of nv (3 or 4) corners against z = NEAR and fill what is left.
// Dropping such a face instead would punch a hole in the road under the car.
static void raster(fx *vx, fx *vy, fx *vz, uint8_t nv, uint8_t shade)
{
    fx cx[5], cy[5], cz[5];
    uint8_t n = 0;
    for (uint8_t i = 0; i < nv; i++) {
        uint8_t j = (uint8_t)(i + 1 == nv ? 0 : i + 1);
        uint8_t in = vz[i] >= NEAR_Z, jn = vz[j] >= NEAR_Z;
        if (in) { cx[n] = vx[i]; cy[n] = vy[i]; cz[n] = vz[i]; n++; }
        if (in != jn) {
            int32_t den = vz[j] - vz[i];
            if (!den) continue;
            int32_t t = (((int32_t)(NEAR_Z - vz[i])) << 8) / den;
            if (t < 0) t = 0; else if (t > 256) t = 256;
            cx[n] = vx[i] + (((vx[j] - vx[i]) * t) >> 8);
            cy[n] = vy[i] + (((vy[j] - vy[i]) * t) >> 8);
            cz[n] = NEAR_Z;
            n++;
        }
    }
    if (n < 3) return;
    Pt p[5];
    for (uint8_t i = 0; i < n; i++) p[i] = project(cx[i], cy[i], cz[i]);
    poly(p, n, shade);
}

// projected track corners of this frame, direct-mapped by vertex number
#define VC_N 16
static uint16_t vc_id[VC_N];
static Pt vc_pt[VC_N];

// ---- a track face from the FX chip ---------------------------------------
typedef struct { uint16_t id; int16_t x, z, y; } Corner;

// Pass 1 reads a face's flags, and its corners only if it is in the window;
// pass 2 reads it whole, vertex numbers included. Each is one short burst.
static uint16_t rec_head(uint8_t f)
{
    fx_seek(T.faces + (uint32_t)f * TRK_REC);
    return fx_u16();
}
static void rec_corners(Corner *c, uint8_t nv)
{
    for (uint8_t k = 0; k < nv; k++) {
        c[k].x = (int16_t)fx_u16();
        c[k].z = (int16_t)fx_u16();
        c[k].y = (int8_t)fx_read();
    }
}
static uint16_t rec_read(uint8_t f, Corner *c)
{
    uint16_t ss = rec_head(f);
    rec_corners(c, 4);
    for (uint8_t k = 0; k < 4; k++) c[k].id = fx_u16();
    fx_end();
    return ss;
}

// ---- pass 1: which faces can be seen, and how far away -------------------
static void collect_track(uint8_t road)
{
    // the faces are grouped by node and, in a node, road first, so the window
    // is read node by node; reach widens it for faces longer than a node
    int8_t rm = (int8_t)(road ? T.rroad : T.robj);
    for (int8_t dd = (int8_t)-(segBehind + rm); dd <= SEG_AHEAD + rm; dd++) {
      uint8_t n = (uint8_t)((g.seg + dd) & (CEN_N - 1));
      fx_seek(T.nodes + n * 2u);                   // first face, first non-road, next node's first
      uint8_t f0 = fx_read(), f1 = fx_read(), f2 = fx_read();
      fx_end();
      uint8_t lo = road ? f0 : f1, hi = road ? f1 : f2;
      for (uint8_t f = lo; f < hi; f++) {
        Corner c[4];
        uint16_t ss = rec_head(f);
        uint8_t seg = (uint8_t)((ss >> 3) & (CEN_N - 1));
        uint8_t reach = (uint8_t)((ss >> 10) & 15);
        uint8_t d = (uint8_t)((seg - g.seg) & (CEN_N - 1));
        // A face belongs to the node nearest its centre, but a pit building
        // runs past several: it stays in the window while any of it does.
        if (d > SEG_AHEAD + reach && d < CEN_N - segBehind - reach) { fx_end(); continue; }
        rec_corners(c, (ss & TRI_BIT) ? 3 : 4);
        fx_end();
        PF(pf_face);
        // The centre and the normal of a track face used to be stored -- two
        // kilobytes of a thirty-kilobyte part. They are cheaper to work out
        // from the three vertices than to keep, now that flash is the thing
        // in short supply: three reads and a cross product, once per face in
        // the window, for about one percent of the frame.
        // 16-bit indices: the track is past 255 corners now
        int16_t ax = c[0].x, ay = c[0].y, az = c[0].z;
        int16_t bx = c[1].x, by = c[1].y, bz = c[1].z;
        int16_t cx2 = c[2].x, cy2 = c[2].y, cz2 = c[2].z;
        // (sum * 21845 + 32768) >> 16 is sum/3 rounded, not floored: the
        // truncating version biases every centre a third of a unit toward
        // the camera, which is enough to reshuffle the draw order
        int32_t dx, dy, dz;
        if (ss & TRI_BIT) {
            dx = ((((int32_t)(ax + bx + cx2) * 21845 + 32768) >> 16));
            dy = ((((int32_t)(ay + by + cy2) * 21845 + 32768) >> 16));
            dz = ((((int32_t)(az + bz + cz2) * 21845 + 32768) >> 16));
        } else {                                     // a quad: the mean of four is a shift
            dx = ((int32_t)ax + bx + cx2 + c[3].x + 2) >> 2;
            dy = ((int32_t)ay + by + cy2 + c[3].y + 2) >> 2;
            dz = ((int32_t)az + bz + cz2 + c[3].z + 2) >> 2;
        }
        dx -= camX >> 8; dy -= camY >> 8; dz -= camZ >> 8;
        // A face whose every edge belongs to nothing else is a standalone
        // sheet -- the stylised trees. A sheet has no inside, so there is no
        // back to cull and it is drawn from either side.
        if (!(ss & 0x200)) {
            int16_t ux = bx - ax, uy = by - ay, uz = bz - az;
            int16_t wx = cx2 - ax, wy = cy2 - ay, wz = cz2 - az;
            // an unnormalised normal is enough: only its sign matters here,
            // and the largest component on this track is under 4000, so the
            // dot product below stays four hundred times inside int32
            int32_t nx = (int32_t)uy * wz - (int32_t)uz * wy;
            int32_t ny = (int32_t)uz * wx - (int32_t)ux * wz;
            int32_t nz = (int32_t)ux * wy - (int32_t)uy * wx;
            if (nx * -dx + ny * -dy + nz * -dz <= 0) continue;
        }
        PF(pf_rot);
        int32_t rz = ((int32_t)dx * camS + (int32_t)dz * camC) >> 14;
        // The centre decides only whether a face is clearly out of view. A
        // road slab is 44 units long, so the one the camera stands on has its
        // centre BEHIND the lens while its front half fills the bottom of the
        // screen -- culling on "centre behind the camera" dropped exactly that
        // slab the moment slabs stopped being split into triangles. Keep
        // anything whose centre is within a slab of the lens and let the
        // near-plane clip in raster() cut it to what is really in front.
        int16_t big = (int16_t)(reach * 42);         // half its length, roughly
        if (rz < -(SLAB_REACH + big) || rz > FAR_Z + big) continue;
        int32_t rx = ((int32_t)dx * camC - (int32_t)dz * camS) >> 14;
        if (rz > 0 && (rx > rz * 2 + 40 + big || rx < -(rz * 2 + 40 + big))) continue;
        // Order by road node first and depth second. Sorting purely on the
        // centre of a face is a bad bet for the long polygons in the banks and
        // the grandstand -- their middle can sit nearer than the piece of road
        // they belong behind, and the track shows through them. Nodes along
        // the road are strictly ordered, so leading with that settles it.
        // order by the node of the face's NEAREST part: a building that runs
        // alongside us must be drawn before the road it hides further on
        if (d > SEG_AHEAD + reach) d = 0;            // just behind us: nearest
        else if (occl) d = d > reach ? (uint8_t)(d - reach) : 0;
        // node, then depth; rz can be a little negative (a slab under the lens),
        // so two nodes of headroom keep the key positive -- bit 15 marks a car
        dlist_add(f, 0, (int16_t)((d + 2) * 512 + (rz > 511 ? 511 : rz)));
      }
    }
}

// ---- actors: the player's car and the rivals share one transform --------
static fx actCX, actCY, actCZ;
static int16_t actM[9];             // model -> camera rotation, Q14 (roll, pitch, heading)
// the model being drawn: the full car, or the rivals' far model
typedef struct { const int8_t *v, *n, *c; const uint8_t *f; const uint16_t *ss; uint8_t nf; } Model;
static const Model models[2] PROGMEM = {
    { car_v, car_n, car_c, car_f, car_ss, CAR_NF },
    { opp_v, opp_n, opp_c, opp_f, opp_ss, OPP_NF } };
static Model mdl;
#define m_v  mdl.v
#define m_n  mdl.n
#define m_c  mdl.c
#define m_f  mdl.f
#define m_ss mdl.ss
#define m_nf mdl.nf
static uint8_t m_inv;

static void __attribute__((noinline)) model_pick(uint8_t lo)
{
#ifdef AR_HOST
    mdl = models[lo];
#else
    memcpy_P(&mdl, &models[lo], sizeof mdl);
#endif
}

// The car's rotation as one matrix: roll about its nose-to-tail axis, then
// pitch (nose up on a climb), then heading relative to the camera. Built once
// a car; every corner and normal is then three dot products.
static int16_t __attribute__((noinline)) qmul(int16_t a, int16_t b)   // Q14 product
{
    return (int16_t)(((int32_t)a * b) >> 14);
}
static void actor_setup(fx wx, fx wy, fx wz, int16_t yaw, int16_t roll, int16_t pitch)
{
    fx dx = wx - camX, dz = wz - camZ;
    actCZ = cam_rot(dx, dz, &actCX);
    actCY = camY - wy;
    int16_t rel = (int16_t)((yaw - g.camYaw) & ANG_MASK);
    int16_t cY = fcos(rel), sY = fsin(rel), cR = fcos(roll), sR = fsin(roll);
    int16_t cP = fcos(pitch), sP = fsin(pitch);
    int16_t t = qmul(sY, sP), u = qmul(cY, sP);
    int16_t *m = actM;
    m[0] = (int16_t)(qmul(cY, cR) - qmul(t, sR));
    m[1] = (int16_t)(-qmul(cY, sR) - qmul(t, cR));
    m[2] = qmul(sY, cP);
    m[3] = qmul(cP, sR);
    m[4] = qmul(cP, cR);
    m[5] = sP;
    m[6] = (int16_t)(-qmul(u, sR) - qmul(sY, cR));
    m[7] = (int16_t)(qmul(sY, sR) - qmul(u, cR));
    m[8] = qmul(cY, cP);
}
static void __attribute__((noinline)) act_rot(int8_t x, int8_t y, int8_t z, int32_t *o)
{
    const int16_t *m = actM;
    for (uint8_t k = 0; k < 3; k++, m += 3)
        o[k] = ((int32_t)m[0] * x + (int32_t)m[1] * y + (int32_t)m[2] * z) >> 14;
}

// model space (1/16 unit) -> camera space (Q8)
static void __attribute__((noinline)) actor_xf(int8_t mx, int8_t my, int8_t mz, fx *ox, fx *oy, fx *oz)
{
    int32_t o[3];
    act_rot(mx, my, mz, o);
    *ox = actCX + (o[0] << 4);
    *oy = actCY - (o[1] << 4);
    *oz = actCZ + (o[2] << 4);
}

static void collect_actor(void)
{
    for (uint8_t f = 0; f < m_nf; f++) {
        fx rx, ry, rz;
        actor_xf(RDB(m_c[f * 3 + 0]), RDB(m_c[f * 3 + 1]), RDB(m_c[f * 3 + 2]), &rx, &ry, &rz);
        if (rz < NEAR_Z) continue;
        int32_t n[3];
        act_rot(RDB(m_n[f * 3 + 0]), RDB(m_n[f * 3 + 1]), RDB(m_n[f * 3 + 2]), n);
        // camera at the origin looking down +z, so "away" from it is -(point);
        // the normal's y is up, the camera's down
        if (n[0] * -rx + n[1] * ry + n[2] * -rz <= 0) continue;
        dlist_add(f, 1, (int16_t)(rz >> 8));
    }
}

// ---- pass 2: draw them ---------------------------------------------------
static void draw_list(void)
{
    for (uint8_t i = 0; i < dn; i++) {
        fx vx[4], vy[4], vz[4];
        uint8_t f = dlist[i].face, nv;
        if (!(dlist[i].z & 0x8000u)) {
            Corner c[4];
            uint16_t ss = rec_read(f, c);
            uint8_t shade = SHADE(ss & 7, invTrack);
            nv = (ss & TRI_BIT) ? 3 : 4;
            // Neighbouring faces share corners -- a road slab with the slabs
            // before and after it and with the banks either side -- and they
            // are drawn one after another, near to far. A corner that is
            // already on screen is taken from the cache instead of being
            // rotated and divided again. Only corners in front of the near
            // plane are kept; a face that needs clipping takes the long way.
            Pt pc[4];
            uint8_t clip = 0;
            for (uint8_t k = 0; k < nv; k++) {
                uint16_t vi = c[k].id;
                uint8_t sl = (uint8_t)(vi & (VC_N - 1));
                if (vc_id[sl] == vi) { pc[k] = vc_pt[sl]; PF(pf_hit); continue; }
                fx dx = TO_FX(c[k].x) - camX;
                fx dz = TO_FX(c[k].z) - camZ;
                PF(pf_rot);
                fx rx, rz = cam_rot(dx, dz, &rx);
                if (rz < NEAR_Z) { clip = 1; break; }
                pc[k] = project(rx, camY - TO_FX(c[k].y), rz);
                vc_id[sl] = vi; vc_pt[sl] = pc[k];
            }
            if (!clip) { poly(pc, nv, shade); continue; }
            for (uint8_t k = 0; k < nv; k++) {
                fx dx = TO_FX(c[k].x) - camX;
                fx dz = TO_FX(c[k].z) - camZ;
                PF(pf_rot);
                vz[k] = cam_rot(dx, dz, &vx[k]);
                vy[k] = camY - TO_FX(c[k].y);
            }
            raster(vx, vy, vz, nv, shade);
        } else {
            uint8_t shade = SHADE(RDUW(m_ss[f]) & 7, m_inv);
            nv = (RDUW(m_ss[f]) & TRI_BIT) ? 3 : 4;
            for (uint8_t k = 0; k < nv; k++) {
                uint8_t vi = RDUB(m_f[f * 4 + k]);
                PF(pf_rot);
                actor_xf(RDB(m_v[vi * 3 + 0]), RDB(m_v[vi * 3 + 1]), RDB(m_v[vi * 3 + 2]),
                         &vx[k], &vy[k], &vz[k]);
            }
            raster(vx, vy, vz, nv, shade);
        }
    }
}

// =====================================================================
//  Rivals
//
//  They run on rails: a node on the centreline, a fraction across it, their
//  own line left or right of centre and their own nerve. Position and
//  heading come out of the track table, so a rival costs a handful of
//  multiplies -- the whole field is under a percent of the frame. What you
//  pay for is drawing the ones you can see, which is why they get a second,
//  much cheaper model once they are far enough away.
// =====================================================================
typedef struct {
    uint8_t  seg, frac, lap, skill;
    int8_t   lane;
    int16_t  spd;
} Opp;

extern Opp opp[N_OPP];

static void opp_pos(uint8_t i, fx *x, fx *y, fx *z, int16_t *yaw)
{
    uint8_t s = opp[i].seg, s1 = (uint8_t)((s + 1) & (CEN_N - 1));
    int16_t fr = opp[i].frac;
    fx q[3];
    for (uint8_t k = 0; k < 3; k++) {               // x, y, z between the two nodes
        int16_t a = CEN(s, k);
        q[k] = TO_FX(a) + (int32_t)(int16_t)(CEN(s1, k) - a) * fr;
    }
    fx px = q[0], py = q[1], pz = q[2];
    fx lane = TO_FX(opp[i].lane);
    px += ((int32_t)lane * CEN(s, 5)) >> 14;
    pz += ((int32_t)lane * CEN(s, 6)) >> 14;
    py += ((int32_t)lane * CEN(s, 7)) >> 8;          // banking lifts the outside
    int16_t h0 = CEN(s, 10), h1 = CEN(s1, 10);
    int16_t dh = (int16_t)((h1 - h0) & ANG_MASK);
    if (dh > 512) dh -= 1024;
    *x = px; *y = py; *z = pz;
    *yaw = (int16_t)((h0 + (((int32_t)dh * fr) >> 8)) & ANG_MASK);
}

// one car along the racing line: the rivals, and the player's after the flag
static void opp_step(uint8_t i)
{
    {
        int16_t lim = (int16_t)(((int32_t)V_MAX * CEN(opp[i].seg, 9)) / 100);
        int16_t target = (int16_t)(((int32_t)lim * opp[i].skill) >> 6);
        // A rival speeds up and slows down the way the player's car can --
        // thrust of the gear it is in less drag, and the same brake -- rather
        // than easing towards the limit over a second. Easing let it reach
        // the apex of a tight corner still fast, and on a twisty circuit that
        // was worth twenty seconds over a race.
        {
            int16_t sp = opp[i].spd;
            uint8_t gr = (uint8_t)(sp >= V_MAX * 3 / 4 ? 3 : sp >= V_MAX / 2 ? 2 : sp >= V_MAX / 4 ? 1 : 0);
            int16_t acc = (int16_t)(RDUB(gearTq[gr]) - (sp >> DRAG_SH));
            int16_t dv = (int16_t)(target - sp);
            if (dv > acc) dv = acc;
            if (dv < -BRAKE) dv = -BRAKE;
            opp[i].spd = (int16_t)(sp + dv);
        }
        if (opp[i].spd < 24) opp[i].spd = 24;
        // frac advances by (world units moved / node length) * 256, which is
        // just spd/len -- but len is 42 here against 25 before, and a
        // truncating divide then throws away up to 4% of the step and pins a
        // car at the 24-unit floor to a dead stop. Round it.
        int16_t nl = CEN(opp[i].seg, 11);
        uint16_t f = (uint16_t)(opp[i].frac + ((opp[i].spd + (nl >> 1)) / nl));
        while (f >= 256) {
            f -= 256;
            opp[i].seg = (uint8_t)((opp[i].seg + 1) & (CEN_N - 1));
            if (opp[i].seg == 0) opp[i].lap++;
        }
        opp[i].frac = (uint8_t)f;
    }
}
static void opp_update(void)
{
    for (uint8_t i = 0; i < N_OPP; i++) {
        opp_step(i);
        // a rival on the limit of a tight corner, near enough to be seen
        uint8_t s = opp[i].seg, d = (uint8_t)((s - g.seg) & (CEN_N - 1)), on = 0;
        int16_t v = CEN(s, 9);
        // on the limit: above ~7/8 of the corner's speed (V_MAX * v% / 128)
        if ((d <= SEG_AHEAD || d >= CEN_N - 3) && v < SKID_VLIM)
            on = opp[i].spd > (int16_t)(((int32_t)V_MAX * v) >> 7);
        fx x = 0, y = 0, z = 0; int16_t yw;
        if (on) opp_pos(i, &x, &y, &z, &yw);
        skid_mark(i, on, (int16_t)(x >> 8), (int16_t)(z >> 8), (int8_t)(y >> 8));
    }
}

// Contact. Circle against circle is plenty for cars this size, and the
// response is the arcade one: shove both apart, and the one who caused it
// loses more speed than the one who did not.
static void opp_contact(void)
{
    if (g.ghost) return;                 // just reset: the field drives through
    for (uint8_t i = 0; i < N_OPP; i++) {
        fx ox, oy, oz; int16_t oyaw;
        opp_pos(i, &ox, &oy, &oz, &oyaw);
        int32_t dx = (g.px - ox) >> 8, dz = (g.pz - oz) >> 8;
        int32_t d2 = dx * dx + dz * dz;
        if (d2 >= OPP_R2 || d2 == 0) continue;
        int32_t ax = dx < 0 ? -dx : dx, az = dz < 0 ? -dz : dz;
        int32_t d = (ax > az) ? ax + (az >> 1) : az + (ax >> 1);   // cheap length
        if (d < 1) d = 1;
        int32_t push = 7 - d;
        if (push < 1) push = 1;
        {   // how fast the two were closing along the line between them
            int16_t ovx = (int16_t)(((int32_t)opp[i].spd * fsin(oyaw)) >> 14);
            int16_t ovz = (int16_t)(((int32_t)opp[i].spd * fcos(oyaw)) >> 14);
            int32_t close = -(((int32_t)(g.vx - ovx) * dx + (int32_t)(g.vz - ovz) * dz) / d);
            if (close > CRASH_OPP && !g.spin) crash(dx * CEN(g.seg, 5) + dz * CEN(g.seg, 6) > 0 ? 1 : -1);
        }
        g.px += TO_FX(dx * push) / d;
        g.pz += TO_FX(dz * push) / d;
        g.vx -= g.vx >> 3;
        g.vz -= g.vz >> 3;
        opp[i].spd -= opp[i].spd >> 4;
        opp[i].lane = (int8_t)(opp[i].lane + (dx * CEN(opp[i].seg, 5)
                              + dz * CEN(opp[i].seg, 6) > 0 ? -1 : 1));
        if (opp[i].lane > 12) opp[i].lane = 12;
        if (opp[i].lane < -12) opp[i].lane = -12;
    }
}

// A glyph blown up `big` times, white with a one-pixel black outline so it
// reads over any of the tones behind it.
static void big_glyph(int16_t x, int16_t y, uint8_t gl, uint8_t big)
{
    for (uint8_t pass = 0; pass < 2; pass++)
        for (uint8_t c = 0; c < 3; c++) {
            uint8_t bits = RDUB(font3[gl * 3 + c]);
            for (uint8_t r = 0; r < 5; r++)
                if (bits & (1 << r)) {
                    uint8_t o = (uint8_t)(1 - pass);       // the outline pass is a pixel bigger
                    fill(x + c * big - o, y + r * big - o, (uint8_t)(big + 2 * o), (uint8_t)(big + 2 * o), pass);
                }
        }
}

// 3x5 text. ink 1 = white, 0 = black; returns the x after the last glyph.
// Texts are stored as glyph numbers (no character lookup in the program):
// U('A') is a capital, LC_x the HUD's lowercase, TX_SP a space, TX_END the end.
#define U(c)    ((c) - 'A' + 10)
#define LC_a    (GL_LOWER + 0)
#define LC_p    (GL_LOWER + 1)
#define LC_s    (GL_LOWER + 2)
#define LC_o    (GL_LOWER + 3)
#define TX_CO   (GL_LOWER + 9)
#define TX_SP   0xFE
#define TX_END  0xFF
static int16_t text(int16_t x, int16_t y, const uint8_t *s, uint8_t ink)
{
    uint8_t c;
    while ((c = pgm_read_byte(s++)) != TX_END) {
        if (c != TX_SP) glyph_at(x, y, c, ink);
        x += 4;
    }
    return x;
}
static const uint8_t txtLaps[] PROGMEM = { U('L'), LC_a, LC_p, LC_s, TX_CO, TX_END };
static const uint8_t txtPos[]  PROGMEM = { U('P'), LC_o, LC_s, TX_CO, TX_END };
// "st" "nd" "rd" "th"
static const uint8_t ordGl[8] PROGMEM = {
    GL_LOWER + 2, GL_LOWER + 4, GL_LOWER + 6, GL_LOWER + 7,
    GL_LOWER + 8, GL_LOWER + 7, GL_LOWER + 4, GL_LOWER + 5 };

// "st" "nd" "rd" "th" after a place, at `big` times size (1 = plain text)
static void ord_suffix(int16_t x, int16_t y, uint8_t place, uint8_t big)
{
    const uint8_t *p = ordGl + (place < 4 ? (place - 1) * 2 : 6);
    for (uint8_t k = 0; k < 2; k++, p++) {
        if (big > 1) big_glyph(x + k * 4 * big, y, RDUB(*p), big);
        else glyph_at(x + k * 4, y, RDUB(*p), 1);
    }
}

static void draw_hud(void)
{
    // a black strip behind the readouts: rows 0-6 of the top page
    for (uint8_t x = 0; x < SCR_W; x++) fb[x] &= 0x80;

    fx vf = ((int32_t)g.vx * fsin(g.yaw) + (int32_t)g.vz * fcos(g.yaw)) >> 14;
    if (vf < 0) vf = -vf;
    uint16_t kmh = (uint16_t)(((int32_t)vf * 320) / V_MAX);
    if (kmh > 999) kmh = 999;
    number(92, 1, kmh, 3);
    for (uint8_t c = 0; c < sizeof(kmhLbl); c++) {
        uint8_t bits = RDUB(kmhLbl[c]);
        for (uint8_t r = 0; r < 5; r++) if (bits & (1 << r)) plot(107 + c, 1 + r);
    }
    // "Laps:2/5"   "Pos:4th/6"
    int16_t x = text(1, 1, txtLaps, 1);
    glyph_at(x, 1, (uint8_t)(g.lap < g.laps ? g.lap + 1 : g.laps), 1);
    glyph_at(x + 4, 1, GL_LOWER + 10, 1);                  // '/'
    glyph_at(x + 8, 1, g.laps, 1);
    x = text(40, 1, txtPos, 1);
    glyph_at(x, 1, g.place, 1);
    ord_suffix(x + 4, 1, g.place, 1);
    glyph_at(x + 12, 1, GL_LOWER + 10, 1);
    glyph_at(x + 16, 1, N_OPP + 1, 1);
    // the start: 3, 2, 1 a second each with the field held, then GO!
    if (g.count > GO_STEPS) {
        big_glyph(58, 22, (uint8_t)((g.count - GO_STEPS - 1) / COUNT_STEP + 1), 4);
    } else if (g.count) {
        big_glyph(42, 22, GL_G, 4); big_glyph(58, 22, 0, 4); big_glyph(74, 22, GL_EX, 4);
    }
}

#if BACKDROP
static void draw_backdrop(void);
#endif

#if BACKDROP
// Sky and treeline slide sideways as the camera turns: 128 columns repeat
// five times round a full turn (640 columns, close to the 610 the lens would
// give, and it never shows a seam). The grass below stays put.
static void draw_backdrop(void)
{
    uint8_t off = (uint8_t)(((uint16_t)g.camYaw * 5) >> 3);
    uint8_t *p = fb;
    off &= 127;
    for (uint8_t pg = 0; pg < BG_PAGES; pg++) {     // two strips a page: the wrap
        uint32_t row = T.sky + ((uint16_t)pg << 7);
        fx_seek(row + off);
        for (uint8_t x = off; x < SCR_W; x++) *p++ = fx_read();
        fx_end();
        if (off) {
            fx_seek(row);
            for (uint8_t x = 0; x < off; x++) *p++ = fx_read();
            fx_end();
        }
    }
    for (uint8_t pg = BG_PAGES; pg < 8; pg++)
        for (uint8_t x = 0; x < SCR_W; x++) *p++ = T.ground[x & 3];
}
#endif

// ---- the on-board stopwatch (B + UP in a race) ---------------------------
// Where a frame's time goes on the real board, in ms: a running average per
// phase. 0 physics, 1 sky, 2 road: find, 3 road: draw, 4 scenery: find,
// 5 scenery: draw, 6 cars, 7 HUD, 8 the rest (screen transfer, loop).
#if !defined(AR_HOST) && STOPWATCH
#define PERF 1
static uint16_t perfT, perf[9];
static void __attribute__((noinline)) perf_at(uint8_t i)
{
    uint16_t t = (uint16_t)micros(), dt = (uint16_t)(t - perfT);
    perfT = t;
    perf[i] = (uint16_t)(perf[i] - (perf[i] >> 3) + (dt >> 3));
}
#define PERF_AT(i) perf_at(i)
#elif defined(AR_PROFILE)
// host: what each phase did -- columns, bytes, faces filled, divides, rotations
uint32_t pf_ph[9][6];
static void PERF_AT(uint8_t i)
{
    static uint32_t last[6];
    uint32_t now[6] = { pf_col, pf_byte, pf_tri, pf_div, pf_rot, pf_face };
    for (uint8_t k = 0; k < 6; k++) { pf_ph[i][k] += now[k] - last[k]; last[k] = now[k]; }
}
#else
#define PERF_AT(i)
#endif

// Skid marks lie on the road: drawn after it, before anything standing on
// it. Each joined pair of points is two strips, one per rear wheel, a
// pixel or two thick; only near ones are worth the projections.
// across the line of the marks, 1/256 units: the inner and outer edge of
// each rear wheel's strip (wheels 1.8 units out, strips 0.7 wide)
static const int16_t skidK[4] PROGMEM = { -550, -371, 371, 550 };
static void __attribute__((noinline)) draw_skids(void)
{
#ifdef NOSKID
    return;
#endif
    int8_t age = (int8_t)SKID_N;
    for (uint8_t i = skidHead; age--; ) {                // oldest first
        const Skid *a = &skid[i];
        if (++i == SKID_N) i = 0;
        if ((a->info & 0x88) != 0x88) continue;
        int8_t p = skid_find(a->info & 7, (uint8_t)(age + 1));
        if (p < 0) continue;
        const Skid *b = &skid[p];
        int16_t dx = (int16_t)(a->x - b->x), dz = (int16_t)(a->z - b->z);
        int16_t ax = dx < 0 ? (int16_t)-dx : dx, az = dz < 0 ? (int16_t)-dz : dz;
        int16_t len = (int16_t)(ax > az ? ax + (az >> 1) : az + (ax >> 1));
        if (!len || len > 40) continue;             // a stale join across the map
        int16_t ux = (int16_t)(dz * 256 / len), uz = (int16_t)(-dx * 256 / len);   // unit across
        for (uint8_t w = 0; w < 4; w += 2) {
            fx vx[4], vy[4], vz[4];
            for (uint8_t c = 0; c < 4; c++) {        // a, b at one edge; b, a at the other
                const Skid *k = (c == 1 || c == 2) ? b : a;
                int16_t kk = RDW(skidK[w + (c >> 1)]);
                vz[c] = cam_rot(TO_FX(k->x) + (((int32_t)ux * kk) >> 8) - camX,
                                TO_FX(k->z) + (((int32_t)uz * kk) >> 8) - camZ, &vx[c]);
                vy[c] = camY - TO_FX(k->y);
            }
            if (vz[0] > TO_FX(160)) continue;        // too far to see
            raster(vx, vy, vz, 4, 0);
        }
    }
}

// the chase camera glides between the far and the near view: distance
// and height in sixteenths of a unit, 0 = far .. 256 = near
static void cam_setup(void)
{
    int32_t cd = ((int32_t)CAM_FAR_D * (256 - g.camT) + (int32_t)CAM_NEAR_D * g.camT) >> 4;
    int32_t ch = ((int32_t)CAM_FAR_H * (256 - g.camT) + (int32_t)CAM_NEAR_H * g.camT) >> 4;
    camS = fsin(g.camYaw); camC = fcos(g.camYaw);
    camX = g.px - (((int32_t)camS * cd) >> 10);
    camZ = g.pz - (((int32_t)camC * cd) >> 10);
    camY = g.py + (ch << 4);
}


static void render(void)
{
#if BACKDROP
    draw_backdrop();
#else
    memset(fb, 0, 1024);
#endif
    PERF_AT(1);

    cam_setup();

    if (occl) { uint8_t i = SCR_W; while (i--) ytop[i] = SCR_H; }
    memset(vc_id, 0xFF, sizeof(vc_id));
    // The road first, near to far against the occlusion line: it is most of
    // the screen, and nothing on it can be in front of anything else on it.
    dn = 0;
    collect_track(1);
    PERF_AT(2);
    draw_list();
    PERF_AT(3);

    // Then everything that stands on the road -- banks, buildings, trees --
    // far to near, plain painter's order. The occlusion line only knows about
    // what is joined to the ground below it, so with it a tree further off
    // was painted straight over the face of a nearer building: they are
    // drawn back to front instead, and the road under them is already done.
    uint8_t keep = occl; occl = 0;
    draw_skids();
    dn = 0;
    collect_track(0);
    PERF_AT(4);
    draw_list();
    PERF_AT(5);

    // Every car on screen gets its own pass, ordered far to near. Sharing one
    // list is what made the player's car blink in demo 2, and cars are opaque
    // anyway, so the world underneath them is already settled.
    uint8_t order[N_OPP + 1], cnt = 0;
    int16_t dep[N_OPP + 1];
    for (uint8_t i = 0; i <= N_OPP; i++) {
        fx wx, wy, wz; int16_t wyaw;
        if (i == N_OPP) { wx = g.px; wy = g.py; wz = g.pz; wyaw = g.yaw; }
        else {
            uint8_t d = (uint8_t)((opp[i].seg - g.seg) & (CEN_N - 1));
            if (d > SEG_AHEAD && d < CEN_N - segBehind) continue;
            opp_pos(i, &wx, &wy, &wz, &wyaw);
        }
        fx dx = wx - camX, dz = wz - camZ;
        fx rx;
        int32_t rz = cam_rot(dx, dz, &rx) >> 8;
        if (rz < 2 || rz > FAR_Z) continue;
        rx >>= 8;
        if (rx > rz * 2 + 30 || rx < -(rz * 2 + 30)) continue;
        uint8_t k = cnt++;
        while (k && dep[k - 1] < (int16_t)rz) { dep[k] = dep[k - 1]; order[k] = order[k - 1]; k--; }
        dep[k] = (int16_t)rz; order[k] = i;
    }
    // Only the nearest few are worth drawing. A rival two hundred units away
    // is four pixels wide and still costs a full pass, so the tail of the
    // field is simply dropped -- it is the same trick the era used, and the
    // frames it saves are the crowded ones where they are needed.
    uint8_t first = cnt > MAX_CARS ? (uint8_t)(cnt - MAX_CARS) : 0;
    for (uint8_t j = first; j < cnt; j++) {
        uint8_t i = order[j];
        fx wx, wy, wz; int16_t wyaw, wroll, wpitch;
        if (i == N_OPP) {
            // blink through the second half of a spin and after the reset
            if ((g.ghost || (g.spin && g.spin < SPIN_STEPS / 2)) && (g.lapTicks & 4)) continue;
            wx = g.px; wy = g.py; wz = g.pz; wyaw = g.yaw; wroll = g.roll; wpitch = g.pitch;
            model_pick(0); m_inv = invCar;
        } else {
            uint8_t s = opp[i].seg;
            opp_pos(i, &wx, &wy, &wz, &wyaw);
            wroll = CEN(s, 8);
            wpitch = (int16_t)(((CEN((uint8_t)((s + 1) & (CEN_N - 1)), 1) - CEN(s, 1)) * 15) >> 2);   // over one node
            model_pick(dep[j] > OPP_LOD); m_inv = invCar;
        }
        actor_setup(wx, wy, wz, wyaw, wroll, wpitch);
        dn = 0;
        collect_actor();
        draw_list();
    }
    occl = keep;
    PERF_AT(6);

    // where the player sits in the field
    {   // distance round the lap in 1/256 of a node, the player's included
        int32_t ax = (g.px >> 8) - CEN(g.seg, 0), az = (g.pz >> 8) - CEN(g.seg, 2);
        int32_t along = (-ax * CEN(g.seg, 6) + az * CEN(g.seg, 5)) >> 6;   // x256
        int16_t fr = (int16_t)(along / CEN(g.seg, 11));
        if (fr < 0) fr = 0; else if (fr > 255) fr = 255;
        int32_t mine = ((int32_t)g.lap * CEN_N + g.seg) * 256 + fr;
        uint8_t p = 1;
        for (uint8_t i = 0; i < N_OPP; i++)
            if (((int32_t)opp[i].lap * CEN_N + opp[i].seg) * 256 + opp[i].frac > mine) p++;
        g.place = p;
    }
    draw_hud();
}

static uint8_t camPick = 0;         // far view by default; kept between races

static void game_init(uint8_t track, uint8_t laps)
{
    track_load(track);
    memset(&g, 0, sizeof(g));
    g.laps = laps;
    segBehind = SEG_BEHIND;
    memset(skid, 0, sizeof skid);
    skidHead = skidOn = skidNow = 0;
    g.camNear = camPick;
    g.camT = camPick ? 256 : 0;
    g.px = TO_FX(CEN(0, 0));
    g.py = TO_FX(CEN(0, 1));
    g.pz = TO_FX(CEN(0, 2));
    g.yaw = g.camYaw = CEN(0, 10);        // the road's own heading at the line
    g.count = COUNT_START;
    g.seg = 0;
    g.crossed = 1;
    g.place = N_OPP + 1;

    // The grid: rows of two, quickest at the front. Measured in world units,
    // not in nodes -- a node is 42 units on this circuit against 25 on the
    // old one, and spacing the field two nodes apart would have left the
    // leader 400 units up the road, out of sight before the lights went out.
    // Three rows of ~22 units is about two car lengths, as the arcade grids
    // were, and the wide road takes two abreast with room to spare.
    for (uint8_t i = 0; i < N_OPP; i++) {
        uint16_t u = (uint16_t)(20 + (i >> 1) * 22);
        uint8_t s = g.seg;
        while (u >= (uint16_t)CEN(s, 11)) {
            u -= (uint16_t)CEN(s, 11);
            s = (uint8_t)((s + 1) & (CEN_N - 1));
        }
        opp[i].seg = s;
        opp[i].frac = (uint8_t)((uint16_t)(u << 8) / (uint16_t)CEN(s, 11));   // u < a node: fits
        opp[i].lap = 0;
        opp[i].lane = (int8_t)(i == N_OPP - 1 ? 0 : ((i & 1) ? 9 : -9));
        opp[i].skill = (uint8_t)(T.pace - i * 2);    // /64 of the node limit
        opp[i].spd = V_MAX / 3;
    }
}
