// =====================================================================
//  game.h -- the screens around the race
//
//  title (START / OPTIONS / CREDITS) -> race set-up (circuit, laps) ->
//  race -> finish (the camera flies round the car) -> results.
//
//  Portable: the Arduboy sketch and the browser simulator both run this, so
//  what the simulator shows is what the board does. The platform supplies
//  plat_gray() (grey on/off/next rate) and plat_sound() (keep the sound
//  setting), and calls game_frame() once a frame with the buttons held and
//  the time in milliseconds.
// =====================================================================
#pragma once
#include "core.h"
#include "beeper.h"

extern uint8_t plat_gray(uint8_t mode);  // 0 off, 1 on, 2 next rate; returns the rate
extern void plat_sound(uint8_t on);

#ifndef NOINL
#define NOINL __attribute__((noinline))
#endif
enum { S_TITLE, S_SETUP, S_OPTS, S_CRED, S_RACE, S_FIN, S_RES };

#define STEP_MS   33        // one physics step (the handling is tuned at 30 Hz)
#define FIN_STEPS 105       // the fly-round after the flag, 3.5 s
#define FIN_TURN  10        // camera angle per step: a full turn in ~3.4 s

static uint8_t  st = S_TITLE, sel, btnPrev, menuTrack, menuLaps = RACE_LAPS;
static uint8_t  sndOn = 1, grey = 1;
#ifdef PERF
static uint8_t  showFps, fps, fpsCount;
static uint16_t fpsMark;
#endif
static uint8_t  finPlace, finT, lapSeen, lastPlace, passQuiet;
static uint16_t tick, lastMs, acc, raceTicks, bestLap;
static uint16_t curTune;

// ---------------------------------------------------------------- drawing
// columns x0.. (w of them) of pages pg.., from the FX chip at a, a page at a
// time: GrayMode's interrupt waits while the chip is selected
NOINL static void fx_box(uint32_t a, uint8_t pg, uint8_t np, uint8_t x0, uint8_t w)
{
    for (; np; np--, pg++, a += w) {
        fx_seek(a);
        uint8_t *p = fb + ((uint16_t)pg << 7) + x0;
        for (uint8_t x = w; x; x--) *p++ = fx_read();
        fx_end();
    }
}
NOINL static void fx_image(uint16_t a) { fx_box(a, 0, 8, 0, SCR_W); }
// a black box with a white rule round it, for text over a picture
// centred on x = 64
// a race time, M:SS.CC, ending at x
static const uint8_t timeDiv[5] PROGMEM = { 10, 10, 10, 6, 10 };
NOINL static void put_time(int16_t x, int16_t y, uint16_t ticks)
{
    uint16_t cs = (uint16_t)(((uint32_t)ticks * STEP_MS) / 10);   // to 655 s
    for (uint8_t i = 0; i < 5; i++) {
        uint8_t d = RDUB(timeDiv[i]);
        x -= 4;
        glyph_at(x, y, (uint8_t)(cs % d), 1);
        cs /= d;
        if (i == 1 || i == 3) { x -= 3; glyph_at(x, y, (uint8_t)(GL_LOWER + 12 - i), 1); }  // '.' ':'
    }
}

// ---------------------------------------------------------------- music
NOINL static void music(uint16_t a)
{
    if (a == curTune) return;
    curTune = a;
    if (sndOn) snd_play(a); else snd_stop();
}

// ---------------------------------------------------------------- screens
// The static menu text is drawn into the pictures by art.py.
NOINL static void draw_title(void)
{
    fx_image(FX_IMG_TITLE0 + sel * 1024u);               // one picture per pick
}

static const uint8_t txtLapS[] PROGMEM = { TX_SP, U('L'), U('A'), U('P'), U('S'), TX_END };
static const uint8_t txtLap[]  PROGMEM = { TX_SP, U('L'), U('A'), U('P'), TX_END };

// the picture has the treeline, the circuit's name and its outline (art.py)
// the turning outline (art.py): same numbers there
#define SPIN_N   48
#define SPIN_X   60
#define SPIN_W   68
#define SPIN_P0   3
#define SPIN_PG   5
NOINL static void draw_setup(void)
{
    fx_image(T.menu);
    fx_box(FX_SPIN + (uint16_t)((menuTrack * SPIN_N + (tick >> 1) % SPIN_N) * (SPIN_W * SPIN_PG)),   // under 64 KB to 4 circuits
           SPIN_P0, SPIN_PG, SPIN_X, SPIN_W);
    glyph_at(9, 42, menuLaps, 1);
    uint8_t xe[2];
    xe[0] = T.nameEnd;
    xe[1] = (uint8_t)text(13, 42, menuLaps == 1 ? txtLap : txtLapS, 1);
    int16_t y = (int16_t)(30 + sel * 12);
    glyph_at(4, y, GL_LOWER + 14, 1);                     // '<'
    glyph_at(xe[sel], y, GL_LOWER + 15, 1);               // '>'
}

// one picture per state, made by art.py
NOINL static void draw_options(void)
{
    fx_image(FX_IMG_OPTIONS0 + (((sel * 2 + sndOn) * 2 + camPick) << 10));
}

static const uint8_t rFin[] PROGMEM = { U('F'), U('I'), U('N'), U('I'), U('S'), U('H') };

NOINL static void draw_results(void)
{
    fx_image(FX_IMG_RESULTS);
    glyph_at(98, 26, finPlace, 1);
    ord_suffix(102, 26, finPlace, 1);
    put_time(110, 34, raceTicks);
    put_time(110, 42, bestLap);
}



// ---------------------------------------------------------------- race
NOINL static void race_start(void)
{
    game_init(menuTrack, menuLaps);
    st = S_RACE;
    raceTicks = bestLap = 0; lapSeen = 0;
    acc = 0;
    curTune = 0;
    lastPlace = N_OPP + 1;
    if (sndOn) snd_play(FX_SND_START); else snd_stop();
}

// a sound effect over the engine (the engine waits for it)
static void sfx(uint16_t a)
{
    curTune = 0;
    if (sndOn) snd_play(a);
}

// The engine's pitch: revs climb gently through each gear and drop at the
// change -- a low put-put, 250 kHz / top: ~28 Hz idling to ~70 Hz flat out.
// Sliding hard, the tyres squeal instead, ~1 kHz (bit 15: see snd_engine).
static uint16_t engine_top(void)
{
    if (skidNow) return (uint16_t)(0x8000u | (1800u + (tick * 37u & 255u)));   // ~1 kHz
    int16_t ax = (int16_t)g.vx, az = (int16_t)g.vz;                  // under V_MAX: 16 bits do
    if (ax < 0) ax = (int16_t)-ax;
    if (az < 0) az = (int16_t)-az;
    int16_t v = (int16_t)(ax > az ? ax + (az >> 1) : az + (ax >> 1));     // ~speed
    int16_t r = (int16_t)(v - g.gear * (V_MAX / 4));
    if (r < 0) r = 0;
    if (r > V_MAX / 4) r = V_MAX / 4;
    return (uint16_t)(9000u - (uint16_t)r * 12u - g.gear * 700u);
}

// Over the line: the car drives itself -- off the throttle, braking down to
// a cruise, steered back to the middle of the road -- while the camera
// swings round it once.
NOINL static void finish_start(void)
{
    st = S_FIN; finT = 0;
    finPlace = g.place;
    sfx(FX_SND_FANFARE);
    g.camNear = 1;                         // swing in close
    segBehind = 9;                         // it will look back down the road
}

NOINL static void finish_step(void)
{
    int16_t err = (int16_t)((CEN((uint8_t)((g.seg + 1) & (CEN_N - 1)), 10) - latU * 3 - g.yaw) & ANG_MASK);
    if (err > 512) err -= 1024;
    car_update(0, g.gear > 1, err < -8, err > 8);        // brake down to ~150 km/h
    g.camYaw = (int16_t)((g.yaw + (uint16_t)finT * FIN_TURN) & ANG_MASK);
    if (++finT >= FIN_STEPS) {
        st = S_RES;
        g.camNear = camPick;
        music(FX_SND_RESULTS);
    }
}

// ---------------------------------------------------------------- frame
static void game_frame(uint8_t btn, uint16_t now)
{
    uint8_t hit = (uint8_t)(btn & ~btnPrev);
    btnPrev = btn;
    tick++;
    snd_feed();

    if (st == S_RACE || st == S_FIN) {
        if (st == S_RACE) {
            if ((btn & (UP_BUTTON | DOWN_BUTTON)) == (UP_BUTTON | DOWN_BUTTON) &&
                (hit & (UP_BUTTON | DOWN_BUTTON))) {          // UP+DOWN: leave the race
                st = S_SETUP; sel = 0; curTune = 0; music(FX_SND_SELECT);
                return;
            }
            if (hit & UP_BUTTON) {
#ifdef PERF
                if (btn & B_BUTTON) showFps ^= 1; else
#endif
                camPick = g.camNear ^= 1;
            }
            if (hit & DOWN_BUTTON) {
                grey ^= 1; plat_gray(grey);
            }
        }
        PERF_AT(8);
        acc += (uint16_t)(now - lastMs);
        lastMs = now;
        if (acc > STEP_MS * 4) acc = STEP_MS * 4;          // never spiral after a stall
        while (acc >= STEP_MS && st != S_RES) {
            acc -= STEP_MS;
            if (st == S_FIN) { finish_step(); continue; }
            if (g.count <= GO_STEPS) raceTicks++;
            car_update((uint8_t)(btn & A_BUTTON), (uint8_t)(btn & B_BUTTON),
                       (uint8_t)(btn & LEFT_BUTTON), (uint8_t)(btn & RIGHT_BUTTON));
            if (g.lap != lapSeen) {
                lapSeen = g.lap;
                if (!bestLap || g.lastLap < bestLap) bestLap = g.lastLap;
                if (g.lap >= g.laps) finish_start();
            }
        }
        PERF_AT(0);
        // overtaken: the whoosh of the car going by
        // -- once, then not again for ~4 s: a rival alongside swaps places back
        // and forth, and every swap used to whoosh
        if (passQuiet) passQuiet--;
        else if (st == S_RACE && !g.count && g.place > lastPlace) { sfx(FX_SND_PASS); passQuiet = 60; }
        lastPlace = g.place;
        if (st != S_RES) snd_engine(sndOn ? engine_top() : 0);
        if (st != S_RES) {
            render();
            PERF_AT(7);
            if (st == S_FIN) {
                for (uint8_t i = 0; i < 6; i++)
                    big_glyph((int16_t)(28 + i * 12), 18, pgm_read_byte(rFin + i), 3);
                big_glyph(53, 40, finPlace, 2);
                ord_suffix(61, 40, finPlace, 2);
            }
#ifdef PERF
            // the stopwatch (STOPWATCH 1 in the sketch): fps, unused stack, ms per phase
            if (showFps) {
                number(1, 57, fps, 2);
                number(12, 57, stack_free(), 3);
                for (uint8_t i = 0; i < 9; i++) number((int16_t)(1 + i * 9), 50, (uint16_t)((perf[i] + 512) >> 10), 2);   // ~ms
            }
            if (++fpsCount >= 16) {
                uint16_t dt = (uint16_t)(now - fpsMark);
                fps = dt ? (uint8_t)(16000u / dt > 99 ? 99 : 16000u / dt) : 0;
                fpsMark = now; fpsCount = 0;
            }
#endif
            return;
        }
    }

    // ---- the menus ----
    lastMs = now;
    uint8_t n = (st == S_SETUP || st == S_OPTS) ? 2 : 3;
    if (hit & UP_BUTTON)   sel = (uint8_t)(sel ? sel - 1 : n - 1);
    if (hit & DOWN_BUTTON) sel = (uint8_t)(sel + 1 < n ? sel + 1 : 0);
    int8_t lr = (hit & RIGHT_BUTTON) ? 1 : (hit & LEFT_BUTTON) ? -1 : 0;

    switch (st) {
    case S_TITLE:
        music(FX_SND_MENU);
        if (hit & A_BUTTON) {
            st = (uint8_t)(S_SETUP + sel);
            if (sel == 0) track_load(menuTrack);
            sel = 0;
            return;
        }
        draw_title();
        break;
    case S_SETUP:
        music(FX_SND_SELECT);
        if (lr) {
            if (sel == 0) {
                menuTrack = (uint8_t)((menuTrack + N_TRACKS + lr) % N_TRACKS);
                track_load(menuTrack);
            } else {
                menuLaps = (uint8_t)(menuLaps + lr);
                if (menuLaps < 1) menuLaps = 9;
                if (menuLaps > 9) menuLaps = 1;
            }
        }
        if (hit & A_BUTTON) { race_start(); return; }
        if (hit & B_BUTTON) { st = S_TITLE; sel = 0; return; }
        draw_setup();
        break;
    case S_OPTS:
        music(FX_SND_MENU);
        if (lr || (hit & A_BUTTON)) {
            if (sel == 0) {
                sndOn ^= 1; plat_sound(sndOn);
                curTune = 0;
                music(FX_SND_MENU);
            } else camPick ^= 1;
        }
        if (hit & B_BUTTON) { st = S_TITLE; sel = 1; return; }
        draw_options();
        break;
    case S_CRED:
        music(FX_SND_MENU);
        if (hit & (A_BUTTON | B_BUTTON)) { st = S_TITLE; sel = 2; return; }
        fx_image(FX_IMG_CREDITS);
        break;
    default:                                   // S_RES: on to the next race's set-up
        if (hit & (A_BUTTON | B_BUTTON)) { st = S_SETUP; sel = 0; return; }
        draw_results();
        break;
    }
}
