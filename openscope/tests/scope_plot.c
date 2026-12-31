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
    scope_grid_draw(SCOPE_GRID_BLUE, 24, 176, 176);
    scope_trace_draw(columns, LCD_WIDTH, 0, 25, 198, C_CH1);
}

static unsigned next(unsigned *seed) { return (*seed = *seed * 1664525u + 1013904223u) >> 16; }

// Every kind of column: level runs, slopes, edges, spikes, bands and holes.
static void random_columns(scope_column_t *columns, unsigned count, unsigned *seed) {
    int y = 110;
    for (unsigned i = 0; i < count;) {
        unsigned kind = next(seed) % 8u, n = 1u + next(seed) % 40u;
        int by = (int)(next(seed) % 7u) - 3, every = 1 + (int)(next(seed) % 9u);
        if (kind == 5) y = (int)(next(seed) % 256u);
        for (unsigned k = 0; k < n && i < count; ++k, ++i) {
            if (kind < 3 && k % (unsigned)every == 0) y += by;                // slopes
            if (kind == 3) y += (int)(next(seed) % 5u) - 2;                   // noise
            if (y < 0) y = 0;
            if (y > 255) y = 255;
            uint8_t a = (uint8_t)y, b = a;
            if (kind == 4 || (kind == 6 && k == 3)) b = (uint8_t)(next(seed) % 256u); // bands, one spike
            columns[i] = kind == 7 && k < 5 ? SCOPE_COLUMN_EMPTY : (scope_column_t){a < b ? a : b, a < b ? b : a};
        }
    }
}

// A part of the picture redrawn on its own equals the same part of the whole.
static void test_partial_picture(void) {
    static scope_column_t columns[LCD_WIDTH];
    unsigned seed = 7;
    for (unsigned i = 0; i < 600; ++i) {
        if (i % 20u == 0) {
            random_columns(columns, LCD_WIDTH, &seed);
            host_display_begin_render();
            lcd_render(draw_picture, columns);
            memcpy(whole, frame_buffer, sizeof(whole));
        }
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

enum { X0 = 9, TOP = 29, BOTTOM = 196, N = 302 };

static void draw_trace(const scope_column_t *columns, uint16_t color) {
    memset(frame_buffer, 0, sizeof(frame_buffer));
    host_display_begin_render();
    scope_trace_draw(columns, N, X0, TOP, BOTTOM, color);
}

static scope_column_t point(int y) { return (scope_column_t){(uint8_t)y, (uint8_t)y}; }

// Nothing leaves the plot, the line stays by its columns and what joins them,
// it has no holes but those of the columns, and a column changes the picture no
// further than SCOPE_TRACE_REACH.
static void test_trace_bounds(void) {
    static scope_column_t columns[N];
    unsigned seed = 3;
    for (unsigned round = 0; round < 300; ++round) {
        random_columns(columns, N, &seed);
        draw_trace(columns, C_CH1);
        int before_lo = 0, before_hi = -1;
        for (int x = 0; x < (int)LCD_WIDTH; ++x) {
            int i = x - X0, lo = LCD_HEIGHT, hi = -1, near_lo = LCD_HEIGHT, near_hi = -1;
            uint8_t hole = i < 0 || i >= N || columns[i].top > columns[i].bottom;
            for (int k = i - 1; k <= i + 1 && !hole; ++k) {
                if (k < 0 || k >= N || columns[k].top > columns[k].bottom) continue;
                if (columns[k].top < near_lo) near_lo = columns[k].top;
                if (columns[k].bottom > near_hi) near_hi = columns[k].bottom;
            }
            for (int y = 0; y < (int)LCD_HEIGHT; ++y) {
                if (!at(x, y)) continue;
                assert(!hole && y >= TOP && y <= BOTTOM);
                assert(y >= near_lo - SCOPE_TRACE_HALO && y <= near_hi + SCOPE_TRACE_HALO);
                if (y < lo) lo = y;
                hi = y;
            }
            for (int y = lo; y <= hi; ++y) assert(at(x, y)); // in one piece
            if (!hole && columns[i].top >= TOP && columns[i].bottom <= BOTTOM) {
                assert(lo <= hi);
                if (before_lo <= before_hi) assert(lo <= before_hi + 1 && before_lo <= hi + 1);
            }
            before_lo = lo;
            before_hi = hi;
        }
        memcpy(whole, frame_buffer, sizeof(whole));
        int i = (int)(next(&seed) % N), y = (int)(next(&seed) % 256u);
        scope_column_t was = columns[i];
        columns[i] = y < 8 ? SCOPE_COLUMN_EMPTY : point(y);
        // The rows of what is near, before and after.
        int lo = LCD_HEIGHT, hi = -1;
        for (int k = i - 2; k <= i + 2; ++k) {
            if (k < 0 || k >= N) continue;
            for (int old = 0; old < 2; ++old) {
                scope_column_t c = k == i && old ? was : columns[k];
                if (c.top > c.bottom) continue;
                if (c.top < lo) lo = c.top;
                if (c.bottom > hi) hi = c.bottom;
            }
        }
        draw_trace(columns, C_CH1);
        for (int v = 0; v < (int)LCD_HEIGHT; ++v)
            for (int x = 0; x < (int)LCD_WIDTH; ++x)
                if (at(x, v) != whole[v * (int)LCD_WIDTH + x])
                    assert(abs(x - X0 - i) <= SCOPE_TRACE_REACH && v >= lo - SCOPE_TRACE_HALO && v <= hi + SCOPE_TRACE_HALO);
    }
}

// Lit pixels of a column, and how many of them carry the full colour.
static int lit(int i, int *full) {
    int n = 0;
    *full = 0;
    for (int y = 0; y < (int)LCD_HEIGHT; ++y) {
        n += at(X0 + i, y) != 0;
        *full += at(X0 + i, y) == C_CH1;
    }
    return n;
}

// A level line, an edge and a spike are one crisp pixel wide.
static void test_trace_width(void) {
    static scope_column_t columns[N];
    int full;
    for (int i = 0; i < N; ++i) columns[i] = point(i >= 60 && i < 120 ? 50 : i == 200 ? 60 : i == 240 ? 150 : 90);
    draw_trace(columns, C_CH1);
    for (int i = 0; i < N; ++i) {
        int want = i == 59 || i == 119 ? 41 : i == 200 ? 31 : i == 240 ? 61 : 1;
        assert(lit(i, &full) == want && full == want);
    }
    // The same line with every gap bridged by the columns themselves.
    for (int i = 0; i < N; ++i) columns[i] = i == 59 || i == 119 ? (scope_column_t){50, 90} : columns[i];
    draw_trace(columns, C_CH1);
    assert(lit(59, &full) == 41 && full == 41 && lit(60, &full) == 1 && lit(58, &full) == 1);
}

// Where the light of a column lies, in hundredths of a row.
static double middle(int i) {
    double sum = 0, all = 0;
    for (int y = TOP; y <= BOTTOM; ++y) {
        double share = __builtin_pow((at(X0 + i, y) >> 11) / 31.0, 1.8);
        sum += share * y;
        all += share;
    }
    assert(all > 0.7);
    return sum / all;
}

// Whole rows go in, a straight line comes out: no steps at any slope.
static void test_trace_smooth(void) {
    static scope_column_t columns[N];
    for (int slope = 7; slope <= 1000; slope = slope * 5 / 4 + 1) { // hundredths of a row per column
        int count = 14000 / slope < N ? 14000 / slope : N;
        for (int down = 0; down < 2; ++down) {
            for (int i = 0; i < N; ++i)
                columns[i] = i < count ? point((down ? 4000 + i * slope : 18000 - i * slope) / 100) : SCOPE_COLUMN_EMPTY;
            draw_trace(columns, 0xffff);
            double steepest = 0, before = middle(9);
            for (int i = 10; i < count - 9; ++i) {
                double y = middle(i), ideal = (down ? 4000 + i * slope : 18000 - i * slope) / 100.0 - 0.5;
                double by = y > before ? y - before : before - y;
                assert(y > ideal - 0.75 && y < ideal + 0.75);
                if (by > steepest) steepest = by;
                before = y;
            }
            if (slope >= 13 && slope <= 60) assert(steepest < 0.75); // a row at once shows as a stair
        }
    }
}

static void test_trace_extent(void) {
    static scope_column_t columns[N];
    for (int i = 0; i < N; ++i) columns[i] = point(90);
    columns[5] = point(0);
    columns[8] = point(255);
    columns[30] = SCOPE_COLUMN_EMPTY;
    scope_column_t extent = scope_trace_extent(columns, N, TOP, BOTTOM);
    assert(extent.top == TOP && extent.bottom == BOTTOM);
    extent = scope_trace_extent(columns + 20, 100, TOP, BOTTOM);
    assert(extent.top == 90 && extent.bottom == 90);
    scope_trace_join(columns, 100, 90, 104, 100);
    assert(columns[100].top == 90 && columns[101].top == 93 && columns[102].top == 95 && columns[104].top == 100);
    scope_trace_join(columns, 104, 100, 104, 7);
    assert(columns[104].top == 100);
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
    test_trace_bounds();
    test_trace_width();
    test_trace_smooth();
    test_trace_extent();
    test_resistor_bands();
    puts("Scope plot: graticule, partial pictures, traces and resistor colour code passed");
    return 0;
}
