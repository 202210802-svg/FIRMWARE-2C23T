#ifndef SCOPE_PLOT_MODULE_H
#define SCOPE_PLOT_MODULE_H

#include <stdint.h>

// The scope's picture: graticule and traces, edge to edge on the display.
// Pure drawing on top of gfx.c; no state.

enum { SCOPE_Y_DIVS = 8, SCOPE_SUBDIVS = 5 };

// Backgrounds. The number is stored in the settings; zero is the default.
typedef enum {
    SCOPE_GRID_BLUE,
    SCOPE_GRID_AMBER,
    SCOPE_GRID_BLACK, // lines only
    SCOPE_GRID_COUNT,
} scope_grid_t;

// The colours a theme draws its division lines and its centre axes with.
uint16_t scope_grid_line_color(uint8_t theme);
uint16_t scope_grid_axis_color(uint8_t theme);
// The light over rows y..y+h-1, and the division lines over the first lines_h
// of them (0: none). lines_h is a multiple of SCOPE_Y_DIVS, so that every
// division has the same whole number of rows.
void scope_grid_draw(uint8_t theme, uint16_t y, uint16_t h, uint16_t lines_h);
// Pixels from the centre axis to the n-th subdivision, across and down.
uint16_t scope_subdiv_x(uint8_t n);
uint16_t scope_subdiv_y(uint8_t n, uint16_t h);

// What one column of the display shows of a trace: rows top..bottom.
typedef struct { uint8_t top, bottom; } scope_column_t;

// Highest and lowest row a trace reaches inside the plot rows top..bottom.
scope_column_t scope_trace_extent(const scope_column_t *columns, uint16_t count, uint8_t top, uint8_t bottom);
// Light under the trace, fading out towards its lowest point.
void scope_trace_fill(const scope_column_t *columns, uint16_t count, int16_t x0, scope_column_t extent, uint16_t color);
// The trace itself with a soft edge. Reaches SCOPE_TRACE_HALO pixels further
// than the columns in every direction, but never outside top..bottom.
enum { SCOPE_TRACE_HALO = 2 };
void scope_trace_draw(const scope_column_t *columns, uint16_t count, int16_t x0,
                      int16_t top, int16_t bottom, uint16_t color);

#endif
