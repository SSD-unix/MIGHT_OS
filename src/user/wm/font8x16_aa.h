#ifndef MIGHT_FONT8X16_AA_H
#define MIGHT_FONT8X16_AA_H

#include <stdint.h>

extern const uint8_t font8x16_aa[][14][8];
extern const int     font8x16_aa_count;

static inline int font_index(uint32_t cp) {
    if (cp >= 0x20 && cp <= 0x7F) return (int)(cp - 0x20);
    if (cp >= 0x0410 && cp <= 0x044F) return (int)(96 + (cp - 0x0410));
    return -1;
}

#endif
