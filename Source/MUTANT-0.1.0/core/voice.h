#pragma once
#include <stdint.h>

// Ross Fish / Moffenzeef GMØ and MSG adaptations. See CREDITS.md.
// Fixed point sample positions (Q14), lengths in cells. No audio buffers.
struct Voice {
    uint32_t pos=0, step=0;
    uint16_t first=0, end=0, phase=0, inc=0;
    uint8_t mode=0, wrap=0;
    bool loop=false, active=false;
};

inline uint32_t wide(int n) { return uint32_t(n); }
#ifdef __AVR__
#include <avr/pgmspace.h>
inline int readCell(const uint8_t* d, int i) { return pgm_read_byte(d+i); }
#else
inline int readCell(const uint8_t* d, int i) { return d[i]; }
#endif
// BEGIN SHARED
inline void strike(Voice& v) {
    v.pos = wide(v.first) << 14;
    v.phase = v.inc;
    v.active = true;
}

inline int shape(int mode, int raw, int wrap, int phase) {
    if (mode != 2) return ((raw + wrap) & 255) - 128;
    int a = phase >> 8;
    int tri = a < 128 ? a : 255 - a;
    int byte = raw < 128 ? raw : raw - 256;
    // Signed-byte product, arithmetic shift and PWM wrap from MSG Wavetable AM.
    return (((byte * tri) >> 6) & 255) - 128;
}

inline int tick(Voice& v, const uint8_t* data, int offset) {
    if (!v.active) return 0;
    int cell = v.pos >> 14;
    // The MSG modulator advances on source cells, including skipped cells.
    int out = shape(v.mode, readCell(data,offset+cell), v.wrap, v.phase);
    v.pos += v.step;
    int crossed = (v.pos >> 14) - cell;
    if (crossed) v.phase = (v.phase + crossed*v.inc) & 65535;
    if ((v.pos >> 14) >= v.end) {
        if (v.loop) v.pos -= wide(v.end - v.first) << 14;
        else v.active = false;
    }
    return out;
}
// END SHARED

