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
    [SCOPE_GRID_BLUE] = {{0, 46, 112}, {0, 12, 38}, RGB565(32, 88, 156), RGB565(88, 152, 224)},
    [SCOPE_GRID_AMBER] = {{88, 46, 4}, {24, 11, 0}, RGB565(136, 84, 24), RGB565(208, 140, 48)},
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
static void light_rows(const theme_t *theme, const uint16_t falls[LEVELS], uint8_t phase, lcd_four_t out[LEVELS]) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (uint32_t i = 0; i < LEVELS; ++i) {
        uint32_t t = falls[i];
        uint32_t r = shade(theme->middle.r, theme->corner.r, t);
        uint32_t g = shade(theme->middle.g, theme->corner.g, t);
        uint32_t b = shade(theme->middle.b, theme->corner.b, t);
        for (uint8_t x = 0; x < 4u; ++x) {
            uint32_t d = bayer[phase][x] * 2u + 1u; // of 32
            out[i].c[x] = (uint16_t)(((r + d * 64u) >> 11) << 11 | ((g + d * 32u) >> 10) << 5 | (b + d * 64u) >> 11);
        }
    }
}

void scope_grid_draw(uint8_t theme, uint16_t y, uint16_t h, uint16_t lines_h) {
    const theme_t *t = theme_for(theme);
    int16_t cy = (int16_t)(y + lines_h / 2u), light_cy = (int16_t)(y + h / 2u);
    int16_t div_h = (int16_t)(lines_h / SCOPE_Y_DIVS);
    lcd_four_t light[LEVELS];
    uint16_t falls[LEVELS], across[LCD_WIDTH / 4];

    if (lcd_collecting()) {
        lcd_mark_dirty(0, y, LCD_WIDTH, h);
        return;
    }
    // The light falls off evenly with the distance; levels are its square.
    for (uint32_t i = 0; i < LEVELS; ++i) falls[i] = (uint16_t)root(i * (65535u / (LEVELS - 1)));
    for (uint32_t i = 0; i < LCD_WIDTH / 4; ++i) {
        int32_t dx = (int32_t)i * 4 + 2 - CENTER_X;
        across[i] = (uint16_t)((uint32_t)(dx * dx) * (WEIGHT_X * LEVELS * 4u / LCD_WIDTH) / LCD_WIDTH);
    }
    for (uint8_t phase = 0; phase < 4u; ++phase) {
        light_rows(t, falls, phase, light);
        for (uint16_t row = (uint16_t)((phase - y) & 3u); row < h; row = (uint16_t)(row + 4u)) {
            int16_t py = (int16_t)(y + row), x0 = 0, x1 = LCD_WIDTH - 1;
            uint16_t *p = lcd_span(py, &x0, &x1);
            int16_t dy = (int16_t)(py - cy), ay = dy < 0 ? (int16_t)-dy : dy;
            uint8_t on = (dy & 3) < 2; // dashes two on, two off, counted from the centre
            if (!p) continue;
            int32_t ly = py - light_cy;
            // The weights add up to one, so the corners stay below LEVELS.
            uint32_t far = (uint32_t)(ly * ly) * (WEIGHT_Y * 4u * LEVELS) / ((uint32_t)h * h);
            uint32_t x = (uint32_t)x0;
            const uint32_t end = (uint32_t)x1 + 1u;
            uint16_t *q = p;
            for (; (x & 3u) && x < end; ++x) *q++ = light[(across[x / 4u] + far) >> 8].c[x & 3u];
            for (; x + 4u <= end; x += 4u, q += 4) *(lcd_four_t *)q = light[(across[x / 4u] + far) >> 8];
            for (; x < end; ++x) *q++ = light[(across[x / 4u] + far) >> 8].c[x & 3u];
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

// The trace's colour laid over what is there: `over` is the colour times its
// share of 32, `rest` what is left of 32.
typedef struct { uint32_t over, rest; } wash_t;

static inline void wash(uint16_t *p, wash_t w) {
    uint32_t v = ((spread(*p) * w.rest + w.over) >> 5) & FIELDS;
    *p = (uint16_t)(v | v >> 16);
}

void scope_trace_draw(const scope_column_t *columns, uint16_t count, int16_t x0,
                      int16_t top, int16_t bottom, uint16_t color) {
    enum { NEAR = 16, FAR = 5, BESIDE = 12 }; // of 32: first and second pixel off the line, and at its sides
    const uint32_t ink = spread(color);
    const wash_t near = {ink * NEAR, 32 - NEAR}, distant = {ink * FAR, 32 - FAR}, beside = {ink * BESIDE, 32 - BESIDE};
    int16_t left = x0, right = (int16_t)(x0 + (int16_t)count - 1);

    if (lcd_collecting()) {
        scope_column_t e = scope_trace_extent(columns, count, (uint8_t)top, (uint8_t)bottom);
        if (e.top <= e.bottom) lcd_mark_dirty((uint16_t)x0, e.top, count, (uint16_t)(e.bottom - e.top + 1));
        return;
    }
    uint16_t *plot = count ? lcd_window(&left, &top, &right, &bottom) : 0;
    if (!plot) return;
    for (int32_t pass = 0; pass < 2; ++pass) { // the soft edge first, the solid line over it
        uint16_t *head = plot;
        for (int32_t i = left - x0; i <= right - x0; ++i, ++head) {
            const scope_column_t c = columns[i];
            if (pass) {
                int32_t lo = c.top < top ? top : c.top, hi = c.bottom > bottom ? bottom : c.bottom;
                uint16_t *p = head + (lo - top) * (int32_t)LCD_WIDTH;
                for (; lo <= hi; ++lo, p += LCD_WIDTH) *p = color;
                continue;
            }
            for (int32_t y = c.top - SCOPE_TRACE_HALO; y < c.top; ++y)
                if (y >= top && y <= bottom) wash(head + (y - top) * (int32_t)LCD_WIDTH, y == c.top - 1 ? near : distant);
            for (int32_t y = c.bottom + 1; y <= c.bottom + SCOPE_TRACE_HALO; ++y)
                if (y >= top && y <= bottom) wash(head + (y - top) * (int32_t)LCD_WIDTH, y == c.bottom + 1 ? near : distant);
            // What a neighbour covers beyond this column's own soft edge.
            for (int32_t side = -1; side <= 1; side += 2) {
                if (i + side < 0 || i + side >= count) continue;
                const scope_column_t n = columns[i + side];
                int32_t lo = n.top < top ? top : n.top, hi = n.bottom > bottom ? bottom : n.bottom;
                for (int32_t y = lo; y <= hi; ++y) {
                    if (y >= c.top - 1 && y <= c.bottom + 1) {
                        y = c.bottom + 1;
                        continue;
                    }
                    wash(head + (y - top) * (int32_t)LCD_WIDTH, beside);
                }
            }
        }
    }
}
