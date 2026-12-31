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
        if (columns[i].top > columns[i].bottom) continue;
        if (columns[i].top < e.top) e.top = columns[i].top;
        if (columns[i].bottom > e.bottom) e.bottom = columns[i].bottom;
    }
    if (e.top < top) e.top = top;
    if (e.bottom > bottom) e.bottom = bottom;
    return e;
}

void scope_trace_join(scope_column_t *columns, int16_t x0, uint8_t y0, int16_t x1, uint8_t y1) {
    int32_t w = x1 - x0;
    for (int32_t i = 1; i <= w; ++i) {
        uint8_t y = (uint8_t)((y0 * (w - i) + y1 * i + w / 2) / w);
        columns[x0 + i] = (scope_column_t){y, y};
    }
}

// Two RGB565 fields per half word, so one multiplication mixes all three.
enum { FIELDS = 0x07E0F81F };

static uint32_t spread(uint32_t c) {
    return (c | c << 16) & FIELDS;
}

// While a trace is drawn, rows are counted in sixteenths. ROW is one of them.
enum { ROW = 16, RUN = 8, SPILL = 6 };
_Static_assert((int)SCOPE_TRACE_REACH > (int)RUN, "a run bends columns this far away");
typedef struct { int32_t top, bottom; } core_t;
#define NOWHERE ((core_t){INT16_MIN, INT16_MAX}) // no step leads here

static uint32_t empty(scope_column_t c) { return c.top > c.bottom; }

static int32_t size(int32_t v) { return v < 0 ? -v : v; }

// Rows from column i to the next one, below zero upwards. Zero where they touch.
static int32_t step(const scope_column_t *c, int32_t count, int32_t i) {
    if (i < 0 || i + 1 >= count || empty(c[i]) || empty(c[i + 1])) return 0;
    if (c[i + 1].top > c[i].bottom) return c[i + 1].top - c[i].bottom;
    return c[i].top > c[i + 1].bottom ? c[i + 1].bottom - c[i].top : 0;
}

// A step of four rows or more on its own is an edge, drawn as one upright line,
// and so are both sides of a spike. Where the steps next to it go the same way it
// is part of a slope.
static uint32_t edge(const int32_t *s) {
    int32_t tall = size(*s);
    for (int32_t side = -1; side <= 1; side += 2) {
        uint32_t flat = (size(s[side]) + 1) * 4 <= tall; // a row more or less is only rounding
        uint32_t back = tall > RUN && (s[side] < 0) != (*s < 0);
        if (!flat && !back) return 0;
    }
    return 1;
}

// How far a step at the end of a level run bends the run towards it, k columns
// inside. n is twice the length of the bend.
static int32_t bend(int32_t by, int32_t k, int32_t n) {
    int32_t left = n - 2 * k - 1;
    return left > 0 && size(by) <= 2 ? by * (ROW / 2) * left / n : 0;
}

// The columns of a level run before and after one, up to RUN.
typedef struct { int32_t before, after; } run_t;

static uint32_t level(const scope_column_t *c, int32_t count, int32_t i, uint8_t y) {
    return i >= 0 && i < count && c[i].top == y && c[i].bottom == y;
}

// Where column i of the trace runs. s: the steps around it, *s to the next one.
// run: that of column i - 1, or none, and then that of i.
// Samples come in whole rows, so a gentle slope arrives as level runs a row
// apart. They are joined by a straight line, never a row away from its samples.
static core_t core(const scope_column_t *c, int32_t count, int32_t i, const int32_t *s, run_t *run) {
    scope_column_t e = c[i];
    core_t r = {e.top * ROW, e.bottom * ROW};
    if (e.top == e.bottom) { // before the edges, which end a run
        run->before = level(c, count, i - 1, e.top) ? run->before < RUN ? run->before + 1 : RUN : 0;
        if (run->after) run->after -= !level(c, count, i + RUN, e.top) || run->after < RUN;
        else while (run->after < RUN && level(c, count, i + run->after + 1, e.top)) ++run->after;
    } else run->before = run->after = 0;
    if (!s[-1] && !s[0] && run->before == RUN && run->after == RUN) return r;
    if (empty(e)) return NOWHERE;
    if (size(s[0]) > 3 || size(s[-1]) > 3) {
        if (edge(s) && !(edge(s + 1) && (s[0] < 0) != (s[1] < 0))) {
            // The edge stands in the column before it, but a spike of one column
            // carries both of its edges.
            if (s[0] > 0) e.bottom = c[i + 1].top;
            else e.top = c[i + 1].bottom;
        }
        if (edge(s - 1) && edge(s) && (s[-1] < 0) != (s[0] < 0)) {
            if (s[-1] > 0) e.top = c[i - 1].bottom;
            else e.bottom = c[i - 1].top;
        }
        if (e.top != c[i].top || e.bottom != c[i].bottom) return (core_t){e.top * ROW, e.bottom * ROW};
    }
    if (e.top != e.bottom) {
        // Samples on their way through, not a band: the line runs in the middle.
        if (e.bottom - e.top <= 2 * RUN && i && i + 1 < count &&
            ((c[i - 1].bottom <= e.top + 1 && c[i + 1].top + 1 >= e.bottom) ||
             (c[i + 1].bottom <= e.top + 1 && c[i - 1].top + 1 >= e.bottom)))
            r.top = r.bottom = (e.top + e.bottom) * (ROW / 2);
        return r;
    }
    int32_t l = run->before, m = run->after;
    int32_t in = l < RUN ? -step(c, count, i - l - 1) : 0, out = m < RUN ? step(c, count, i + m) : 0;
    int32_t n = l + m + 1;
    if (in * out <= 0) n *= 2; // on its way up or down: one straight line. Else a crest.
    if (n > 2 * RUN) n = 2 * RUN;
    n = bend(in, l, n) + bend(out, m, n);
    r.top += n;
    r.bottom += n;
    return r;
}

// The trace's colour over what is there. off: of a line's ROW sixteenths, how
// many this pixel misses. A line looks thinner where two pixels share it, so
// each gets more than its share, given here of 32.
static inline void blend(uint16_t *p, uint32_t ink, uint32_t off) {
    static const uint8_t light[ROW + 1] = {32, 31, 30, 29, 27, 26, 25, 23, 22, 20, 19, 17, 15, 13, 10, 7, 0};
    uint32_t w = light[off], v = ((spread(*p) * (32 - w) + ink * w) >> 5) & FIELDS;
    *p = (uint16_t)(v | v >> 16);
}

// One pixel wide at every slope: a column shares the rows of a steep part with
// the neighbour that the line comes from or goes to.
void scope_trace_draw(const scope_column_t *columns, uint16_t count, int16_t x0,
                      int16_t top, int16_t bottom, uint16_t color) {
    const uint32_t ink = spread(color);
    int16_t left = x0, right = (int16_t)(x0 + (int16_t)count - 1);

    if (lcd_collecting()) {
        scope_column_t e = scope_trace_extent(columns, count, (uint8_t)top, (uint8_t)bottom);
        if (e.top <= e.bottom) lcd_mark_dirty((uint16_t)x0, e.top, count, (uint16_t)(e.bottom - e.top + 1));
        return;
    }
    uint16_t *head = count ? lcd_window(&left, &top, &right, &bottom) : 0;
    if (!head) return;
    const int32_t first = left - x0, last = right - x0;
    core_t was = NOWHERE, now = NOWHERE, then;
    run_t run = {0, 0};
    int32_t s[5]; // the steps around `then`
    // The run that column first - 2 is part of, where the picture starts inside it.
    while (first > 1 && run.before < RUN && level(columns, count, first - 3 - run.before, columns[first - 2].top)) ++run.before;
    for (int32_t k = 0; k < 4; ++k) s[k + 1] = step(columns, count, first - 3 + k);
    for (int32_t i = first - 2; i <= last; ++i, was = now, now = then) {
        // i is the column to draw, `then` the one after it.
        for (int32_t k = 0; k < 4; ++k) s[k] = s[k + 1];
        s[4] = step(columns, count, i + 3);
        then = i + 1 >= 0 && i + 1 < count ? core(columns, count, i + 1, s + 2, &run) : NOWHERE;
        if (i < first || now.bottom == NOWHERE.bottom) continue;
        // Rows over which the line fades out above and below what is solid.
        int32_t up = ROW, down = ROW, over;
        if ((over = now.top - was.bottom + SPILL) > up) up = over;
        if ((over = now.top - then.bottom + SPILL) > up) up = over;
        if ((over = was.top - now.bottom + SPILL) > down) down = over;
        if ((over = then.top - now.bottom + SPILL) > down) down = over;
        int32_t y = now.top < up ? 0 : (now.top - up) / ROW + 1, end = (now.bottom + down - 1) / ROW;
        if (y < top) y = top;
        if (end > bottom) end = bottom;
        uint16_t *p = head + (i - first) + (y - top) * (int32_t)LCD_WIDTH;
        uint32_t rate = up == ROW ? 4096 : 65536 / (uint32_t)up;
        for (; y <= end && y * ROW < now.top; ++y, p += LCD_WIDTH) blend(p, ink, (uint32_t)(now.top - y * ROW) * rate >> 12);
        for (; y <= end && y * ROW <= now.bottom; ++y, p += LCD_WIDTH) *p = color;
        rate = down == ROW ? 4096 : 65536 / (uint32_t)down;
        for (; y <= end; ++y, p += LCD_WIDTH) blend(p, ink, (uint32_t)(y * ROW - now.bottom) * rate >> 12);
    }
}
