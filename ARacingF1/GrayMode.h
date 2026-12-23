// GrayMode.h - the DoomFX grayscale for any Arduboy (FX) sketch.
//
// How it works
// ------------
// The display controller is told to start its scan one row lower on every other panel
// refresh ("display start line" 0 / 1, command 0x40 | n). So every physical row of the
// panel shows its own row of the screen buffer and the row below it in turns, ~90 times a
// second each, and the eye mixes them:
//
//     row y = 1, row y+1 = 1  ->  white
//     row y = 1, row y+1 = 0  ->  gray (50 %)
//     row y = 0, row y+1 = 0  ->  black
//
// so dither patterns (a checkerboard, every other line, a 4x4 Bayer pattern) read as
// half-tones instead of dots. Nothing is drawn twice: the game keeps one buffer and one
// display() per frame, and costs nothing in speed. The price: vertical detail is softened
// (each pixel is the mean of two rows), and rows 0 and 63 are seen half the time.
//
// Timer 1 sends the toggles. The panel's own refresh is made faster and steadier with a
// short pre-charge (0xD9 0x11, ~180 Hz instead of ~144 Hz). The toggles have to follow the
// panel's refresh: if the rates differ, the moment of the switch crawls through the
// picture as a slowly moving band. The panel's oscillator differs a little between
// consoles and drifts with temperature and supply, so the rate is a setting:
// GRAY_M1..GRAY_M5 = 179.0, 179.5, 180.0 (default), 180.5, 181.0 Hz.
//
// Rules for the sketch
// --------------------
// * Timer 1 belongs to this code (ArduboyPlaytune uses it; Arduboy2Beep, ArduboyTones and
//   ATMlib do not).
// * Call grayDisplay() instead of arduboy.display() (FX::display() works the same way:
//   wrap it in grayBusy = true / grayEnd()). The interrupt must not put a command on the
//   SPI bus in the middle of a screen transfer.
// * FX reads are safe: the interrupt waits while the FX chip is selected (PD1 low). But
//   end every FX read with FX::readEnd(), never by raising the chip select yourself while
//   a byte is still being sent - DoomFX had exactly that bug (the next read got garbage).
// * The bottom row (63) is only shown half of the time; keep important pixels off it.
//
// Usage
//   #include "GrayMode.h"
//   setup():  arduboy.begin(); grayStart(GRAY_M3);
//   loop():   ... draw ...; grayDisplay(arduboy);   (instead of arduboy.display())
//   grayStop() returns to plain black and white.

#pragma once
#include <Arduboy2.h>
#include <util/delay.h>

enum { GRAY_OFF, GRAY_M1, GRAY_M2, GRAY_M3, GRAY_M4, GRAY_M5 };

// Timer 1 at clk/64: 4 us per tick (a finer step than DoomFX's 64 us game clock; a cleaner
// switch). Period of the toggles in ticks, Q8: 250000 * 256 / Hz.
static const uint32_t GRAY_PERIOD[5] PROGMEM = {
  357542UL,   // M1 179.0 Hz
  356546UL,   // M2 179.5 Hz
  355556UL,   // M3 180.0 Hz
  354571UL,   // M4 180.5 Hz
  353591UL};  // M5 181.0 Hz

static volatile bool grayBusy;      // true while the sketch itself uses the display
static uint32_t grayPer, grayNext;  // period and the next toggle, ticks Q8
static uint8_t grayPhase;

// one command byte to the display; CS and D/C are put back as they were
static inline void grayCmd(uint8_t c) {
  SPDR = c;
  while (!(SPSR & _BV(SPIF))) {}
  (void)SPDR;
}

ISR(TIMER1_COMPA_vect) {
  // the display is being drawn (grayBusy) or the FX chip is reading (PD1 low): try again
  // in 32 us; the toggle is a little late, which the eye does not see
  if (grayBusy || !(PIND & _BV(1))) { OCR1A = TCNT1 + 8; return; }
  const uint8_t saved = PORTD;
  PORTD &= ~(_BV(DC_BIT) | _BV(CS_BIT));        // command mode, display selected
  grayPhase ^= 1;
  grayCmd(0x40 | grayPhase);                    // display start line 0 / 1
  PORTD = (PORTD & ~(_BV(DC_BIT) | _BV(CS_BIT))) | (saved & (_BV(DC_BIT) | _BV(CS_BIT)));
  grayNext += grayPer;                          // the fraction is carried: the mean rate is exact
  OCR1A = (uint16_t)(grayNext >> 8);
}

// a display command from the sketch, with the interrupt held off
static void __attribute__((noinline)) grayOledCmd(uint8_t c) {
  uint8_t s = SREG;
  cli();
  const uint8_t saved = PORTD;
  PORTD &= ~(_BV(DC_BIT) | _BV(CS_BIT));
  grayCmd(c);
  PORTD = (PORTD & ~(_BV(DC_BIT) | _BV(CS_BIT))) | (saved & (_BV(DC_BIT) | _BV(CS_BIT)));
  SREG = s;
}

static void grayStop() {
  TIMSK1 = 0;
  grayOledCmd(0xA8); grayOledCmd(63);   // 64 rows again
  grayOledCmd(0xD9); grayOledCmd(0xF1); // Arduboy's usual pre-charge
  grayOledCmd(0x40);                    // start line 0
}

// mode: GRAY_M1..GRAY_M5, or GRAY_OFF
static void grayStart(uint8_t mode) {
  grayStop();
  if (mode == GRAY_OFF) return;
  if (!(DDRD & _BV(1))) { PORTD |= _BV(1); DDRD |= _BV(1); }   // no FX library: keep the FX chip (PD1) deselected
  grayOledCmd(0xA8); grayOledCmd(62);   // 63 rows while blending: row 63 never wraps onto row 0
  grayOledCmd(0xD9); grayOledCmd(0x11); // short pre-charge: the panel refreshes at ~180 Hz
  grayPer = pgm_read_dword(&GRAY_PERIOD[mode - 1]);
  TCCR1A = 0;
  TCCR1B = _BV(CS11) | _BV(CS10);       // clk / 64
  uint8_t s = SREG;
  cli();
  grayNext = (uint32_t)(uint16_t)(TCNT1 + 50) << 8;
  OCR1A = (uint16_t)(grayNext >> 8);
  TIFR1 = _BV(OCF1A);
  SREG = s;
  TIMSK1 = _BV(OCIE1A);
}

// arduboy.display() that the interrupt keeps away from
template <class A> static void grayDisplay(A &arduboy, bool clear = true) {
  grayBusy = true;
  arduboy.display(clear);
  _delay_us(2);                         // the last byte leaves the SPI shift register
  grayBusy = false;
}
// for FX::display() and other display transfers: grayBusy = true; ...; grayEnd();
static inline void grayEnd() { _delay_us(2); grayBusy = false; }

// ---------------------------------------------------------------- drawing helpers
// 4x4 Bayer thresholds: level 0 (black) .. 16 (white)
static const uint8_t GRAY_BAYER[4][4] PROGMEM = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static inline bool grayPixel(uint8_t x, uint8_t y, uint8_t level) {
  return pgm_read_byte(&GRAY_BAYER[y & 3][x & 3]) < level;
}
// a filled rectangle in one of 17 levels (0 black .. 8 mid gray .. 16 white)
static void grayRect(Arduboy2Base &a, int16_t x0, int16_t y0, uint8_t w, uint8_t h, uint8_t level) {
  for (int16_t y = y0; y < y0 + h; y++)
    for (int16_t x = x0; x < x0 + w; x++) a.drawPixel(x, y, grayPixel(x, y, level) ? WHITE : BLACK);
}
