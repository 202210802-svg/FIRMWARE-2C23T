#ifndef SCOPE_STRIP_MODULE_H
#define SCOPE_STRIP_MODULE_H

#include <stdint.h>

// The scope's readings: rows of plain text over the foot of the picture. Views
// with an axis down there (FFT, Bode) end above them instead.
typedef struct {
    uint8_t cols;
    uint8_t rows;
    uint8_t row_h;
    uint8_t dense; // small type; the last step also shortens long labels
} scope_strip_t;

enum {
    SCOPE_STRIP_MAX_CELLS = 16,
    SCOPE_STRIP_ROW_H = 15,       // medium values
    SCOPE_STRIP_DENSE_ROW_H = 12, // small values
};

scope_strip_t scope_strip_layout(uint8_t cells);
// Rows and padding, rounded up to a multiple of SCOPE_STRIP_UNIT: what is left
// of the plot always divides into eight equal divisions.
enum { SCOPE_STRIP_PAD = 6, SCOPE_STRIP_UNIT = 8 };
uint8_t scope_strip_height(uint8_t cells);
// Drops decimals from "12.345 V" one at a time; 0 once there is none left.
uint8_t scope_strip_shorten(char *value);

#endif
