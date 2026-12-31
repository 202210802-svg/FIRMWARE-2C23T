#include "scope_plot.h"

#include "display.h"
#include "gfx.h"
#include "scope_timebase.h"
#include "ui_palette.h"

enum {
    CENTER_X = LCD_WIDTH / 2,
    LEVELS = 64,     // steps of the light from the middle to the corners
    WEIGHT_X = 171,  // share of the squared distance, of 256: the light falls
    WEIGHT_Y = 85,   // off faster towards the sides than up and down
};

typedef struct { uint8_t r, g, b; } rgb_t;
typedef struct { rgb_t middle, corner; uint16_t line, axis; } theme_t;

static const theme_t themes[SCOPE_GRID_COUNT] = {
    [SCOPE_GRID_BLUE] = {{19, 38, 70}, {5, 14, 22}, RGB565(56, 78, 108), RGB565(104, 130, 164)},
    [SCOPE_GRID_AMBER] = {{48, 34, 23}, {15, 11, 8}, RGB565(84, 68, 50), RGB565(136, 106, 72)},
    [SCOPE_GRID_BLACK] = {{0, 0, 0}, {0, 0, 0}, RGB565(54, 62, 72), RGB565(104, 112, 124)},
};

static const theme_t *theme_for(uint8_t theme) {
    return &themes[theme < SCOPE_GRID_COUNT ? theme : SCOPE_GRID_BLUE];
}

uint16_t scope_grid_line_color(uint8_t theme) {
    return theme_for(theme)->line;
}

uint16_t scope_grid_axis_color(uint8_t theme) {
    return theme_for(theme)->axis;
}

uint16_t scope_subdiv_x(uint8_t n) {
    enum { STEPS = SCOPE_X_DIVS * SCOPE_SUBDIVS };
    return (uint16_t)((n * (uint32_t)LCD_WIDTH + STEPS / 2) / STEPS);
}

uint16_t scope_subdiv_y(uint8_t n, uint16_t h) {
    enum { STEPS = SCOPE_Y_DIVS * SCOPE_SUBDIVS };
    return (uint16_t)((n * (uint32_t)h + STEPS / 2) / STEPS);
}

static uint32_t root(uint32_t v) {
    uint32_t r = 0;
    for (uint32_t bit = 1u << 7; bit; bit >>= 1) {
        if ((r + bit) * (r + bit) <= v) r += bit;
    }
    return r;
}

static uint32_t shade(uint8_t a, uint8_t b, uint32_t t) {
    return (uint32_t)(a * (256u - t) + b * t); // 8.8
}

// Colours for every level and each of the four columns of the ordered dither,
// for the rows that share y & 3.
static void light_rows(const theme_t *theme, uint8_t phase, uint16_t out[LEVELS][4]) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (uint32_t i = 0; i < LEVELS; ++i) {
        // The light falls off evenly with the distance; levels are its square.
        uint32_t t = root(i * (65535u / (LEVELS - 1)));
        uint32_t r = shade(theme->middle.r, theme->corner.r, t);
        uint32_t g = shade(theme->middle.g, theme->corner.g, t);
        uint32_t b = shade(theme->middle.b, theme->corner.b, t);
        for (uint8_t x = 0; x < 4u; ++x) {
            uint32_t d = bayer[phase][x] * 2u + 1u; // of 32
            out[i][x] = (uint16_t)(((r + d * 64u) >> 11) << 11 | ((g + d * 32u) >> 10) << 5 | (b + d * 64u) >> 11);
        }
    }
}

void scope_grid_draw(uint8_t theme, uint16_t y, uint16_t h, uint16_t lines_h) {
    const theme_t *t = theme_for(theme);
    int16_t cy = (int16_t)(y + lines_h / 2u), light_cy = (int16_t)(y + h / 2u);
    int16_t div_h = (int16_t)(lines_h / SCOPE_Y_DIVS);
    uint16_t light[LEVELS][4];

    if (lcd_collecting()) {
        lcd_mark_dirty(0, y, LCD_WIDTH, h);
        return;
    }
    for (uint8_t phase = 0; phase < 4u; ++phase) {
        light_rows(t, phase, light);
        for (uint16_t row = (uint16_t)((phase - y) & 3u); row < h; row = (uint16_t)(row + 4u)) {
            int16_t py = (int16_t)(y + row), x0 = 0, x1 = LCD_WIDTH - 1;
            uint16_t *p = lcd_span(py, &x0, &x1);
            int16_t dy = (int16_t)(py - cy), ay = dy < 0 ? (int16_t)-dy : dy;
            uint8_t on = (dy & 3) < 2; // dashes two on, two off, counted from the centre
            if (!p) continue;
            int32_t ly = py - light_cy;
            uint32_t far = (uint32_t)(ly * ly) * (WEIGHT_Y * 4u * LEVELS) / ((uint32_t)h * h);
            for (int16_t x = x0; x <= x1;) {
                int32_t dx = (x & ~3) + 2 - CENTER_X;
                uint32_t level = ((uint32_t)(dx * dx) * (WEIGHT_X * LEVELS * 4u / LCD_WIDTH) / LCD_WIDTH + far) >> 8;
                const uint16_t *four = light[level < LEVELS ? level : LEVELS - 1];
                do {
                    p[x - x0] = four[x & 3];
                    ++x;
                } while ((x & 3) && x <= x1);
            }
            if (row >= lines_h) continue;

            // Division lines. The centre axes are solid and carry the subdivisions.
            if (!dy) {
                for (int16_t x = x0; x <= x1; ++x) p[x - x0] = t->axis;
            } else if (ay % div_h == 0) {
                for (int16_t x = x0; x <= x1; ++x) {
                    if (((x - CENTER_X) & 3) < 2) p[x - x0] = t->line;
                }
            }
            for (uint8_t d = 1; on && dy && d < SCOPE_X_DIVS; ++d) {
                int16_t x = (int16_t)(LCD_WIDTH * d / SCOPE_X_DIVS);
                if (x >= x0 && x <= x1) p[x - x0] = t->line;
            }
            if (ay <= 2) {
                for (uint8_t n = 1; n < SCOPE_X_DIVS * SCOPE_SUBDIVS / 2; ++n) {
                    int16_t off = (int16_t)scope_subdiv_x(n);
                    if (CENTER_X - off >= x0 && CENTER_X - off <= x1) p[CENTER_X - off - x0] = t->axis;
                    if (CENTER_X + off >= x0 && CENTER_X + off <= x1) p[CENTER_X + off - x0] = t->axis;
                }
            }
            uint8_t n = (uint8_t)(((uint32_t)ay * (SCOPE_Y_DIVS * SCOPE_SUBDIVS) + lines_h / 2u) / lines_h);
            int16_t reach = n && scope_subdiv_y(n, lines_h) == (uint16_t)ay ? 2 : 0;
            for (int16_t x = (int16_t)(CENTER_X - reach); x <= CENTER_X + reach; ++x) {
                if (x >= x0 && x <= x1) p[x - x0] = t->axis;
            }
        }
    }
}

scope_column_t scope_trace_extent(const scope_column_t *columns, uint16_t count, uint8_t top, uint8_t bottom) {
    scope_column_t e = {bottom, top};
    for (uint16_t i = 0; i < count; ++i) {
        if (columns[i].top < e.top) e.top = columns[i].top;
        if (columns[i].bottom > e.bottom) e.bottom = columns[i].bottom;
    }
    if (e.top < top) e.top = top;
    if (e.bottom > bottom) e.bottom = bottom;
    return e;
}

// Two RGB565 fields per half word, so one multiplication mixes all three.
enum { FIELDS = 0x07E0F81F };

static uint32_t spread(uint32_t c) {
    return (c | c << 16) & FIELDS;
}

void scope_trace_fill(const scope_column_t *columns, uint16_t count, int16_t x0, scope_column_t extent, uint16_t color) {
    enum { STRONGEST = 88 }; // of 256, just below the highest point
    static const uint8_t bayer[4][4] = {{0, 4, 1, 5}, {6, 2, 7, 3}, {1, 5, 0, 4}, {7, 3, 6, 2}};
    uint32_t ink = spread(color);
    uint16_t height = extent.bottom > extent.top ? (uint16_t)(extent.bottom - extent.top) : 0u;

    for (uint16_t row = 1; row < height; ++row) {
        int16_t y = (int16_t)(extent.top + row), left = x0, right = (int16_t)(x0 + (int16_t)count - 1);
        uint16_t *p = lcd_span(y, &left, &right);
        uint32_t alpha = (uint32_t)STRONGEST * (height - row) / height;
        uint32_t a[4];
        if (!p) continue;
        for (uint8_t i = 0; i < 4u; ++i) a[i] = (alpha + bayer[y & 3][i]) >> 3; // of 32
        for (const scope_column_t *c = columns + (left - x0); left <= right; ++left, ++p, ++c) {
            if (c->bottom >= y) continue;
            uint32_t k = a[left & 3];
            uint32_t v = ((spread(*p) * (32u - k) + ink * k) >> 5) & FIELDS;
            *p = (uint16_t)(v | v >> 16);
        }
    }
}

// Rows of a column's side that the neighbour leaves free, softly.
static void side(int16_t x, scope_column_t c, scope_column_t next, int16_t top, int16_t bottom, uint16_t color) {
    int16_t lo = c.top < top ? top : c.top, hi = c.bottom > bottom ? bottom : c.bottom;
    for (int16_t y = lo; y <= hi; ++y) {
        if (y >= next.top - 1 && y <= next.bottom + 1) {
            y = (int16_t)(next.bottom + 1);
            continue;
        }
        gfx_mix_pixel(x, y, color, 96);
    }
}

void scope_trace_draw(const scope_column_t *columns, uint16_t count, int16_t x0,
                      int16_t top, int16_t bottom, uint16_t color) {
    static const uint8_t halo[SCOPE_TRACE_HALO] = {128, 40};

    if (lcd_collecting()) {
        scope_column_t e = scope_trace_extent(columns, count, (uint8_t)top, (uint8_t)bottom);
        if (e.top <= e.bottom) lcd_mark_dirty((uint16_t)x0, e.top, count, (uint16_t)(e.bottom - e.top + 1));
        return;
    }
    for (uint16_t i = 0; i < count; ++i) {
        int16_t x = (int16_t)(x0 + i);
        scope_column_t c = columns[i];
        for (uint8_t d = 0; d < SCOPE_TRACE_HALO; ++d) {
            int16_t up = (int16_t)(c.top - 1 - d), down = (int16_t)(c.bottom + 1 + d);
            if (up >= top && up <= bottom) gfx_mix_pixel(x, up, color, halo[d]);
            if (down >= top && down <= bottom) gfx_mix_pixel(x, down, color, halo[d]);
        }
        if (i) side((int16_t)(x - 1), c, columns[i - 1u], top, bottom, color);
        if (i + 1u < count) side((int16_t)(x + 1), c, columns[i + 1u], top, bottom, color);
    }
    // The solid line last; equal neighbours in one go.
    for (uint16_t i = 0; i < count;) {
        uint16_t end = (uint16_t)(i + 1u);
        int16_t lo = columns[i].top, hi = columns[i].bottom;
        while (end < count && columns[end].top == lo && columns[end].bottom == hi) ++end;
        if (lo < top) lo = top;
        if (hi > bottom) hi = bottom;
        if (lo <= hi) lcd_rect((uint16_t)(x0 + i), (uint16_t)lo, (uint16_t)(end - i), (uint16_t)(hi - lo + 1), color);
        i = end;
    }
}
