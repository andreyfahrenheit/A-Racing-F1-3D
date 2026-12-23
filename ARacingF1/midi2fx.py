#!/usr/bin/env python3
"""MIDI -> beeper tunes on the FX chip.

The Arduboy speaker plays one square wave at a time, so every tune is made
monophonic: a new note cuts the one sounding (the latest note wins), and the
gaps between notes are kept as rests.

Each event is 4 bytes, little-endian:
    ocr   Timer3 compare value: the tone is 1 MHz / (ocr + 1)  (prescaler 8,
          output toggled on every match). Bit 15 set = rest (output off).
    tog   how many compare matches the event lasts -- two per period of the
          tone, so the timer interrupt itself measures the duration and the
          main loop's frame rate does not matter.
A tune ends with tog = 0; ocr 1 there means "loop", 0 means "stop".

    TUNES: (name, file, transpose in semitones, loop)
"""
import struct, sys

TUNES = [
    ('menu',    'music/main_menu_3_179bpm.mid',        24, True),
    ('select',  'music/track_selection_140bpm.mid',    24, True),
    ('start',   'music/start_race_1-2-3-Go_120bpm.mid',24, False),
    ('results', 'music/result_screen_200bpm.mid',      24, True),
    ('fanfare', 'music/end_fanfare_220bpm.mid',         24, False),
]
# Sound effects written here as (MIDI note or None for a rest, seconds):
#   pass     -- a rival going by: a quick falling "neeow"
SYNTH = [
    ('pass', [(88, .03), (86, .03), (84, .03), (81, .03), (79, .035), (76, .04), (72, .045), (69, .05)]),
]
REST_HZ = 1000.0

def vlq(b, i):
    v = 0
    while True:
        c = b[i]; i += 1
        v = (v << 7) | (c & 127)
        if not c & 128: return v, i

def read_midi(path):
    b = open(path, 'rb').read()
    assert b[:4] == b'MThd'
    fmt, ntrk, div = struct.unpack('>HHH', b[8:14])
    i = 14; events = []; tempo = 500000
    for t in range(ntrk):
        assert b[i:i + 4] == b'MTrk'
        n = struct.unpack('>I', b[i + 4:i + 8])[0]; j = i + 8; end = j + n; i = end
        tick = 0; run = 0
        while j < end:
            d, j = vlq(b, j); tick += d
            st = b[j]
            if st & 128: j += 1
            else: st = run
            if st == 0xFF:
                ty = b[j]; ln, j = vlq(b, j + 1)
                if ty == 0x51: tempo = int.from_bytes(b[j:j + 3], 'big')
                j += ln
            elif st in (0xF0, 0xF7):
                ln, j = vlq(b, j); j += ln
            else:
                run = st; hi = st & 0xF0
                if hi in (0xC0, 0xD0): j += 1
                else:
                    k, v = b[j], b[j + 1]; j += 2
                    if hi == 0x90 and v: events.append((tick, 1, k))
                    elif hi == 0x80 or (hi == 0x90 and not v): events.append((tick, 0, k))
    events.sort()
    return events, div, tempo

def mono(events, div, tempo, trans):
    """[(note or None, seconds)] -- latest note wins, gaps become rests"""
    spt = tempo / 1e6 / div
    out = []; cur = None; t0 = 0
    last = max(t for t, _, _ in events)
    # length of the tune: round the end up to a whole beat so loops keep time
    total = -(-last // div) * div
    for t, on, k in events:
        if on:
            if t > t0: out.append((cur, (t - t0) * spt))
            cur = k + trans; t0 = t
        elif cur is not None and k + trans == cur:
            if t > t0: out.append((cur, (t - t0) * spt))
            cur = None; t0 = t
    if total > t0: out.append((cur, (total - t0) * spt))
    merged = []
    for n, d in out:
        if merged and merged[-1][0] is None and n is None: merged[-1] = (None, merged[-1][1] + d)
        else: merged.append((n, d))
    return merged

def encode(notes, loop):
    b = bytearray()
    for n, d in notes:
        if n is None:
            ocr = 0x8000 | int(round(1e6 / REST_HZ)) - 1; f = REST_HZ
        else:
            f = 440.0 * 2 ** ((n - 69) / 12.0)
            ocr = int(round(1e6 / f)) - 1; f = 1e6 / (ocr + 1)
        tog = max(1, int(round(d * 2 * f)))
        while tog > 65535: b += struct.pack('<HH', ocr, 65535); tog -= 65535
        b += struct.pack('<HH', ocr, tog)
    b += struct.pack('<HH', 1 if loop else 0, 0)
    return b

if __name__ == '__main__':
    for name, path, trans, loop in TUNES:
        ev, div, tempo = read_midi(path)
        notes = mono(ev, div, tempo, trans)
        keys = [n for n, _ in notes if n is not None]
        blob = encode(notes, loop)
        open('snd_%s.bin' % name, 'wb').write(blob)
        print("tune %-8s %3.0f bpm  %3d notes  %5.2f s  notes %d..%d (%.0f..%.0f Hz)  %d B"
              % (name, 60e6 / tempo, len(keys), sum(d for _, d in notes), min(keys), max(keys),
                 440 * 2 ** ((min(keys) - 69) / 12), 440 * 2 ** ((max(keys) - 69) / 12), len(blob)))
    for name, notes in SYNTH:
        blob = encode(notes, False)
        open('snd_%s.bin' % name, 'wb').write(blob)
        print("sfx  %-8s %5.2f s  %d B" % (name, sum(d for _, d in notes), len(blob)))
