// =====================================================================
//  fxlite.h -- reading the Arduboy FX flash chip, nothing else
//
//  The FX chip is a 16 MB SPI flash (W25Q128) sharing the SPI bus with the
//  display; its chip select is PD1. A read is the standard 0x03 command,
//  a 24-bit address, then one byte clocked out per byte wanted, for as long
//  as the chip stays selected. Development data sits at the end of the chip,
//  starting at page FX_DATA_PAGE (see fxdata.h), and every address here is
//  relative to it.
//
//  While the FX chip is selected the display is taken off the bus (its CS is
//  raised and put back as it was): otherwise every byte clocked out would be
//  clocked into the display too. GrayMode's interrupt leaves the bus alone
//  while PD1 is low, so reads are kept short -- one record or one strip of
//  the sky at a time -- to keep its row switch on time.
//
//  On the host the chip is a byte array loaded from fxdata.bin.
// =====================================================================
#pragma once
#include "fxdata.h"

#ifdef AR_HOST
extern const uint8_t *fx_mem;
extern uint32_t fx_pos;
#ifdef AR_PROFILE
extern uint32_t pf_fxs, pf_fxb;
#define FX_PF(x) (x)++
#else
#define FX_PF(x)
#endif
static inline void fx_seek(uint32_t a) { FX_PF(pf_fxs); fx_pos = a; }
static inline uint8_t fx_read(void) { FX_PF(pf_fxb); return fx_mem[fx_pos++]; }
static inline void fx_end(void) {}
static inline void fx_begin(void) {}
#else
#include <util/delay.h>
#include <avr/pgmspace.h>
#define FX_CS_BIT 1                       // PD1
static uint8_t fx_oled;                   // display select as it was

// Where the data starts. Uploaded as development data it is at the end of the
// chip (FX_DATA_PAGE). Put into a flash cart with the game, it is wherever the
// cart builder placed it -- and the builder says where by patching the
// program: a RETI opcode (0x9518) as a key in the unused interrupt vector at
// 0x0014, the data page right after it at 0x0016, high byte first. This is
// the convention the FX bootloader and the ArduboyFX library use.
static uint16_t fx_page = FX_DATA_PAGE;
static inline uint8_t fx_xfer(uint8_t b)
{
    SPDR = b;
    asm volatile("nop");
    while (!(SPSR & _BV(SPIF))) {}
    return SPDR;
}
// Reads are pipelined: the next byte is already being clocked out while the
// caller deals with this one, so a byte costs the 16 cycles of the transfer
// rather than the transfer plus the loop around it.
static void fx_seek(uint32_t a)
{
    a += (uint32_t)fx_page << 8;
    fx_oled = PORTD & _BV(CS_BIT);
    PORTD |= _BV(CS_BIT);                 // display off the bus
    PORTD &= ~_BV(FX_CS_BIT);             // FX chip on
    fx_xfer(0x03);
    fx_xfer((uint8_t)(a >> 16));
    fx_xfer((uint8_t)(a >> 8));
    fx_xfer((uint8_t)a);
    SPDR = 0;                             // first data byte on its way
}
static inline uint8_t fx_read(void)
{
    while (!(SPSR & _BV(SPIF))) {}
    uint8_t v = SPDR;
    SPDR = 0;                             // and the next one
    return v;
}
static void fx_end(void)
{
    while (!(SPSR & _BV(SPIF))) {}        // let the byte nobody wanted finish
    (void)SPDR;
    PORTD |= _BV(FX_CS_BIT);
    if (!fx_oled) PORTD &= ~_BV(CS_BIT);
}
// The bootloader may leave the chip in deep power-down: 0xAB wakes it.
static void fx_begin(void)
{
    if (pgm_read_word((const void *)0x0014) == 0x9518)
        fx_page = (uint16_t)((pgm_read_byte((const void *)0x0016) << 8) | pgm_read_byte((const void *)0x0017));
    PORTD |= _BV(FX_CS_BIT);
    DDRD |= _BV(FX_CS_BIT);
    fx_oled = PORTD & _BV(CS_BIT);
    PORTD |= _BV(CS_BIT);
    PORTD &= ~_BV(FX_CS_BIT);
    fx_xfer(0xAB);
    PORTD |= _BV(FX_CS_BIT);
    if (!fx_oled) PORTD &= ~_BV(CS_BIT);
    _delay_us(50);
}
#endif

static inline uint16_t fx_u16(void) { uint8_t lo = fx_read(); return (uint16_t)(lo | (fx_read() << 8)); }
