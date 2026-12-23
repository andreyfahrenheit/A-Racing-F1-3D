// =====================================================================
//  beeper.h -- tunes from the FX chip on the Arduboy speaker
//
//  A tune (midi2fx.py) is a list of 4-byte events: a Timer3 compare value
//  and how many compare matches the event lasts. Timer3 runs in CTC mode at
//  2 MHz and toggles the speaker pin (OC3A, PC6) in hardware, so a note costs
//  nothing while it sounds; the compare interrupt only counts the matches
//  down and, at zero, takes the next event from a small queue in RAM. The
//  timer measures every note itself, so the tempo does not wobble with the
//  frame rate.
//
//  The queue is refilled from the FX chip by snd_feed(), once a frame from
//  the main loop -- never from the interrupt, which must not touch the SPI
//  bus. Four events are at least 0.3 s of music, far more than a frame.
//
//  Timer1 stays GrayMode's; nothing here touches it.
// =====================================================================
#pragma once

static uint16_t snd_pos, snd_start;      // next event to queue, start of the tune
static uint8_t  snd_on;                  // a tune is being queued

#ifdef AR_HOST
// The simulator plays the tune itself (it has the same FX image).
extern void plat_tune(uint16_t addr);    // 0xFFFF = silence
extern void plat_engine(uint16_t top);   // 0 = off
static void snd_play(uint16_t a) { snd_on = 1; plat_tune(a); }
static void snd_stop(void) { if (snd_on) plat_tune(0xFFFF); snd_on = 0; }
static inline void snd_feed(void) {}
static void snd_engine(uint16_t top) { plat_engine(top); }
#else
#define SND_Q 4
static uint16_t snd_qo[SND_Q], snd_qt[SND_Q];
static volatile uint8_t snd_h, snd_t;    // queue: written at h, played from t
static volatile uint16_t snd_left;       // compare matches left in this event

ISR(TIMER3_COMPA_vect)
{
    if (--snd_left) return;
    uint8_t t = snd_t;
    if (t == snd_h) { TIMSK3 = 0; TCCR3A = 0; return; }   // ran dry: stop
    uint16_t o = snd_qo[t];
    snd_left = snd_qt[t];
    snd_t = (uint8_t)((t + 1) & (SND_Q - 1));
    TCCR3A = (o & 0x8000) ? 0 : _BV(COM3A0);              // a rest: pin let go
    OCR3A = o & 0x7FFF;
    TCNT3 = 0;
}

static uint8_t eng_on;

static void snd_stop(void)
{
    TIMSK3 = 0; TCCR3A = 0;
    eng_on = 0;
    snd_on = 0;
    snd_h = snd_t = 0;
}

static void snd_feed(void)
{
    while (snd_on && (uint8_t)((snd_h + 1) & (SND_Q - 1)) != snd_t) {
        fx_seek(snd_pos);
        uint16_t o = fx_u16(), c = fx_u16();
        fx_end();
        if (!c) {                                          // end: loop, or stop
            if (o) snd_pos = snd_start; else snd_on = 0;
            continue;
        }
        snd_pos += 4;
        uint8_t h = snd_h;
        snd_qo[h] = o; snd_qt[h] = c;
        snd_h = (uint8_t)((h + 1) & (SND_Q - 1));
        if (!TIMSK3) {                                     // idle: start it
            snd_left = 1;
            OCR3A = 200; TCNT3 = 0;
            TCCR3B = _BV(WGM32) | _BV(CS31);               // CTC, clk/8
            TIMSK3 = _BV(OCIE3A);
        }
    }
}

static void snd_play(uint16_t a)
{
    snd_stop();
    PRR1 &= (uint8_t)~_BV(PRTIM3);                         // Timer3 powered
    DDRC |= _BV(6) | _BV(7);                               // the speaker's two pins
    PORTC &= (uint8_t)~(_BV(6) | _BV(7));
    snd_pos = snd_start = a;
    snd_on = 1;
    snd_feed();
}

// The engine: a low, quiet put-put rather than a tone. Timer3 in fast PWM
// with the period in ICR3 and pulses only 1/32 of it wide -- a piezo driven
// with narrow pulses is much softer than with the 50% square the tunes use.
// top: clk/64 ticks (250 kHz / pitch), ~28 Hz idling to ~70 Hz flat out.
// With bit 15 set it is the tyres instead: a squeal around 1 kHz, wobbling,
// at 1/16 duty. Tunes have the timer first; the engine waits.
static void snd_engine(uint16_t top)
{
    if (snd_on) return;
    if (!top) {
        if (eng_on) { TCCR3A = 0; TCCR3B = 0; eng_on = 0; }
        return;
    }
    if (!eng_on) {
        PRR1 &= (uint8_t)~_BV(PRTIM3);
        DDRC |= _BV(6) | _BV(7);
        PORTC &= (uint8_t)~(_BV(6) | _BV(7));
        TIMSK3 = 0;
        TCCR3A = _BV(COM3A1) | _BV(WGM31);
        eng_on = 1;
    }
    uint8_t sq = (uint8_t)(top >> 15);
    top &= 0x7FFF;
    TCCR3B = (uint8_t)(_BV(WGM33) | _BV(WGM32) | (sq ? _BV(CS31) : (_BV(CS31) | _BV(CS30))));
    ICR3 = top;
    OCR3A = top >> (sq ? 4 : 5);
    if (TCNT3 >= top) TCNT3 = 0;        // a shorter period: do not run on to 65535
}
#endif
