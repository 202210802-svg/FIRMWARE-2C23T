#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../tools/host_display.h"
#include "../src/font.c"
#include "../src/scope_plot.h"
#include "../src/scope_timebase.h"
#include "../src/ui_palette.h"
#include "../src/ui_skin.h"

static uint16_t whole[LCD_WIDTH * LCD_HEIGHT];

static uint16_t at(int x, int y) { return frame_buffer[y * LCD_WIDTH + x]; }

// Every line of the graticule stands on a whole division and every tick on the
// nearest pixel to a fifth of one, for each height the measurement strip leaves.
static void test_graticule(void) {
    enum { TOP = 24 };
    host_display_begin_render();
    for (uint8_t theme = 0; theme < SCOPE_GRID_COUNT; ++theme) {
        uint16_t line = scope_grid_line_color(theme), axis = scope_grid_axis_color(theme);
        assert(line != axis);
        for (uint16_t h = 176; h >= 120; h -= SCOPE_Y_DIVS) {
            int div_x = LCD_WIDTH / SCOPE_X_DIVS, div_y = h / SCOPE_Y_DIVS;
            int cx = LCD_WIDTH / 2, cy = TOP + h / 2;
            assert(div_x * SCOPE_X_DIVS == LCD_WIDTH && div_y * SCOPE_Y_DIVS == h);
            memset(frame_buffer, 0xff, sizeof(frame_buffer));
            scope_grid_draw(theme, TOP, h, h);
            for (int y = 0; y < (int)LCD_HEIGHT; ++y) {
                for (int x = 0; x < (int)LCD_WIDTH; ++x) {
                    int dx = abs(x - cx), dy = abs(y - cy);
                    if (y < TOP || y >= TOP + h) {
                        assert(at(x, y) == 0xffff);
                        continue;
                    }
                    int tick_x = dx * SCOPE_SUBDIVS % div_x, tick_y = dy * SCOPE_SUBDIVS % div_y;
                    // Within half a pixel of a fifth of a division.
                    int on_x = 2 * tick_x <= SCOPE_SUBDIVS || 2 * (div_x - tick_x) < SCOPE_SUBDIVS + 1;
                    int on_y = 2 * tick_y <= SCOPE_SUBDIVS || 2 * (div_y - tick_y) < SCOPE_SUBDIVS + 1;
                    if (!dx || !dy) assert(at(x, y) == axis);
                    else if (at(x, y) == axis) assert((dy <= 2 && on_x) || (dx <= 2 && on_y));
                    else if (at(x, y) == line) assert(dx % div_x == 0 || dy % div_y == 0);
                }
            }
            for (int d = 1; d < SCOPE_X_DIVS; ++d) {
                int lit = 0;
                for (int y = TOP; y < TOP + h; ++y) lit += at(d * div_x, y) == line || at(d * div_x, y) == axis;
                assert(lit >= h / 2 - 1);
                assert(at(d * div_x, cy - 2) == axis && at(d * div_x, cy + 2) == axis);
            }
            for (int d = 1; d < SCOPE_Y_DIVS; ++d) {
                int lit = 0;
                for (int x = 0; x < (int)LCD_WIDTH; ++x) lit += at(x, TOP + d * div_y) == line || at(x, TOP + d * div_y) == axis;
                assert(lit >= (int)LCD_WIDTH / 2 - 1);
                assert(at(cx - 2, TOP + d * div_y) == axis && at(cx + 2, TOP + d * div_y) == axis);
            }
            for (uint8_t n = 0; n <= SCOPE_SUBDIVS * 4; n += SCOPE_SUBDIVS) {
                assert(scope_subdiv_x(n) == n / SCOPE_SUBDIVS * div_x);
                assert(scope_subdiv_y(n, h) == n / SCOPE_SUBDIVS * div_y);
            }
        }
    }
    // The third background is black but for its lines.
    scope_grid_draw(SCOPE_GRID_BLACK, TOP, 176, 0);
    for (int y = TOP; y < TOP + 176; ++y)
        for (int x = 0; x < (int)LCD_WIDTH; ++x) assert(!at(x, y));
    // An unknown number falls back to the default.
    assert(scope_grid_line_color(SCOPE_GRID_COUNT) == scope_grid_line_color(SCOPE_GRID_BLUE));
}

static void draw_picture(void *ctx) {
    const scope_column_t *columns = ctx;
    scope_column_t extent = scope_trace_extent(columns, LCD_WIDTH, 25, 198);
    scope_grid_draw(SCOPE_GRID_BLUE, 24, 176, 176);
    scope_trace_fill(columns, LCD_WIDTH, 0, extent, C_CH1);
    scope_trace_draw(columns, LCD_WIDTH, 0, 25, 198, C_CH1);
}

static unsigned next(unsigned *seed) { return (*seed = *seed * 1664525u + 1013904223u) >> 16; }

// A part of the picture redrawn on its own equals the same part of the whole.
static void test_partial_picture(void) {
    static scope_column_t columns[LCD_WIDTH];
    unsigned seed = 7;
    for (unsigned i = 0; i < LCD_WIDTH; ++i) {
        uint8_t a = (uint8_t)(next(&seed) % 240u), b = (uint8_t)(i % 40u ? a : next(&seed) % 240u);
        columns[i] = (scope_column_t){a < b ? a : b, a < b ? b : a};
    }
    lcd_render(draw_picture, columns);
    memcpy(whole, frame_buffer, sizeof(whole));
    for (unsigned i = 0; i < 200; ++i) {
        uint16_t x0 = (uint16_t)(next(&seed) % LCD_WIDTH), y0 = (uint16_t)(24u + next(&seed) % 176u);
        uint16_t x1 = (uint16_t)(x0 + next(&seed) % (LCD_WIDTH - x0)), y1 = (uint16_t)(y0 + next(&seed) % (200u - y0));
        memset(frame_buffer, 0, sizeof(frame_buffer));
        host_display_begin_render();
        lcd_region(x0, y0, x1, y1, draw_picture, columns);
        for (int y = 0; y < (int)LCD_HEIGHT; ++y)
            for (int x = 0; x < (int)LCD_WIDTH; ++x)
                assert(at(x, y) == (x >= x0 && x <= x1 && y >= y0 && y <= y1 ? whole[y * LCD_WIDTH + x] : 0));
    }
}

// The solid line covers exactly its columns; the soft edge stays within
// SCOPE_TRACE_HALO pixels of it and nothing leaves the plot.
static void test_trace(void) {
    enum { X0 = 9, TOP = 29, BOTTOM = 196, N = 302 };
    static uint8_t samples[N], near[LCD_HEIGHT][LCD_WIDTH];
    static scope_column_t columns[N];
    memset(samples, 90, sizeof(samples));
    samples[2] = 40; // a narrow pulse
    samples[5] = samples[6] = 0;
    samples[8] = samples[9] = 255;
    samples[300] = 100;
    for (unsigned i = 0; i < N; ++i) {
        uint8_t a = samples[i], b = samples[i + (i + 1u < N)];
        columns[i] = (scope_column_t){a < b ? a : b, a < b ? b : a};
    }
    memset(near, 0, sizeof(near));
    for (int i = 0; i < N; ++i)
        for (int y = columns[i].top - SCOPE_TRACE_HALO; y <= columns[i].bottom + SCOPE_TRACE_HALO; ++y)
            for (int x = X0 + i - 1; x <= X0 + i + 1; ++x)
                if (y >= TOP && y <= BOTTOM && x >= X0 && x < X0 + N) near[y][x] = 1;
    memset(frame_buffer, 0, sizeof(frame_buffer));
    host_display_begin_render();
    scope_trace_draw(columns, N, X0, TOP, BOTTOM, C_CH1);
    for (int y = 0; y < (int)LCD_HEIGHT; ++y) {
        for (int x = 0; x < (int)LCD_WIDTH; ++x) {
            int i = x - X0, solid = i >= 0 && i < N && y >= TOP && y <= BOTTOM && y >= columns[i].top && y <= columns[i].bottom;
            if (solid) assert(at(x, y) == C_CH1);
            else assert(at(x, y) != C_CH1);
            if (!near[y][x]) assert(!at(x, y));
        }
    }
    scope_column_t extent = scope_trace_extent(columns, N, TOP, BOTTOM);
    assert(extent.top == TOP && extent.bottom == BOTTOM);
    extent = scope_trace_extent(columns + 20, 100, TOP, BOTTOM);
    assert(extent.top == 90 && extent.bottom == 90);
}

static void check_bands(uint32_t value, uint8_t decimals, uint8_t exponent, const char *expected) {
    static const char colors[] = "KBROYGUVAWDS"; // black brown red orange yellow green blUe violet grAy white golD Silver
    uint8_t bands[4];
    uint8_t n = skin_resistor_bands(value, decimals, exponent, bands);
    assert(n == strlen(expected));
    for (uint8_t i = 0; i < n; ++i) {
        if (colors[bands[i]] != expected[i]) {
            fprintf(stderr, "%u.%u e%u: band %u is %c, not %c\n", value, decimals, exponent, i, colors[bands[i]], expected[i]);
            abort();
        }
    }
}

// Two digits, multiplier, gold tolerance.
static void test_resistor_bands(void) {
    check_bands(4700, 3, 3, "YVRD");   // 4.700 kohm
    check_bands(2200, 1, 0, "RRBD");   // 220.0 ohm
    check_bands(1000, 1, 0, "BKBD");   // 100.0 ohm
    check_bands(1000, 3, 3, "BKRD");   // 1.000 kohm
    check_bands(9960, 1, 0, "BKRD");   // 996.0 ohm rounds up to 1.0 kohm
    check_bands(6804, 1, 3, "UAYD");   // 680.4 kohm
    check_bands(1000, 3, 6, "BKGD");   // 1.000 Mohm
    check_bands(4700, 2, 6, "YVUD");   // 47.00 Mohm
    check_bands(100, 1, 0, "BKKD");    // 10.0 ohm
    check_bands(47, 1, 0, "YVDD");     // 4.7 ohm: gold multiplier
    check_bands(4, 1, 0, "YKSD");      // 0.4 ohm: silver multiplier
    check_bands(0, 1, 0, "K");         // zero-ohm link
}

int main(void) {
    test_graticule();
    test_partial_picture();
    test_trace();
    test_resistor_bands();
    puts("Scope plot: graticule, partial pictures, traces and resistor colour code passed");
    return 0;
}
