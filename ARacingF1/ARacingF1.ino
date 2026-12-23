// =====================================================================
//  A-Racing F1 3D  --  demo 14 (Arduboy FX)
//  Arduboy / Arduboy FX, in the spirit of Virtua Racing (Sega, 1992).
//
//  Title:   UP/DOWN + A: START / OPTIONS / CREDITS
//  Set-up:  UP/DOWN = circuit or laps, LEFT/RIGHT = change, A = race, B = back
//  Race:    A = throttle   B = brake / reverse   LEFT/RIGHT = steer
//           UP = far / near camera      DOWN = grey / plain
//           B + UP = frame rate         B + DOWN = next GrayMode rate
//           UP + DOWN = leave the race
//
//  Needs an Arduboy FX: tracks, pictures and tunes are read from the FX
//  chip. Upload fxdata.bin as FX development data (or build a flash cart with
//  it), then this sketch. Nothing else to install.
//
//  The screens and the race are in game.h and core.h, shared with the
//  browser simulator; this file is only what is Arduboy-specific.
// =====================================================================
#include <Arduboy2.h>

// 1 = B + UP in a race shows where the frame's time goes (ms per phase) and
// how much stack was never used. Costs ~300 bytes of flash and 20 of RAM.
#define STOPWATCH 0

// Arduboy2Base, not Arduboy2: the text machinery and its 5x7 font are not
// needed, the game has its own 3x5 font.
Arduboy2Base arduboy;

#include "GrayMode.h"
#include "core.h"

uint8_t *fb;
Game     g;
Opp      opp[N_OPP];
uint8_t  invTrack = 0, invCar = 0;

// Grey (GrayMode.h): the panel starts its scan one row lower on every other
// refresh, so each row is seen mixed with the one below. If a slow band
// crawls through the picture, change GRAY_M3 in plat_gray() (M1..M5).
uint8_t plat_gray(uint8_t mode)
{
    grayStart(mode ? (uint8_t)GRAY_M3 : (uint8_t)GRAY_OFF);
    return GRAY_M3;
}
// Sound on/off is the Arduboy's own system setting: EEPROM byte 2, the one
// Arduboy2's audio class keeps (read and written here directly -- the class
// itself costs flash this sketch does not have).
#include <avr/eeprom.h>
#define EEPROM_SOUND ((uint8_t *)2)
void plat_sound(uint8_t on)
{
    eeprom_update_byte(EEPROM_SOUND, on);
}

// Stack check for the stopwatch screen: the free RAM between the variables
// and the stack is painted at start-up, and the paint that is still there
// later is stack that was never used.
#if STOPWATCH
extern uint8_t __heap_start;
static uint16_t stack_free(void)
{
    const uint8_t *p = &__heap_start;
    uint16_t n = 0;
    while (*p++ == 0xA5) n++;
    return n;
}
static void stack_paint(void)
{
    uint8_t *p = &__heap_start, here;
    while (p < &here - 24) *p++ = 0xA5;
}
#endif

#include "game.h"

void setup()
{
    // boot(), not begin(): no ARDUBOY logo and its code. flashlight() stays
    // (UP held at power-on rescues a board that will not take an upload).
#if STOPWATCH
    stack_paint();
#endif
    arduboy.boot();
    arduboy.display();
    arduboy.flashlight();
    sndOn = eeprom_read_byte(EEPROM_SOUND) != 0;
    arduboy.setFrameRate(30);
    fb = arduboy.getBuffer();
    fx_begin();
    grayStart(GRAY_M3);
}

void loop()
{
    if (!arduboy.nextFrame()) return;
    game_frame(arduboy.buttonsState(), (uint16_t)millis());
    // the grey interrupt must not cut into a screen transfer
    grayDisplay(arduboy, false);
}
