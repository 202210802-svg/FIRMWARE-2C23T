#include "gfx.h"

#include "display.h"

// The three fields of RGB565 spread over a word, with room for a sum of
// products by up to 32 above each: one multiplication mixes all of them.
enum { FIELDS = 0x07E0F81F, HALVES = 0x01004008 }; // HALVES rounds sixteenths

static uint32_t spread(uint32_t c) {
    return (c | c << 16) & FIELDS;
}

static uint16_t gather(uint32_t v) {
    v &= FIELDS;
    return (uint16_t)(v | v >> 16);
}

uint16_t gfx_blend(uint16_t fg, uint16_t bg, uint8_t alpha16) {
    if (alpha16 >= 16u) {
        return fg;
    }
    return gather((spread(fg) * alpha16 + spread(bg) * (16u - alpha16) + HALVES) >> 4);
}

// Minimal UTF-8: ASCII plus the two-byte sequences the fonts carry
// (Ohm, micro, degree, Delta), the middle dot and the three-byte em dash.
static uint16_t utf8_next(const char **text) {
    const uint8_t *s = (const uint8_t *)*text;
    uint16_t cp = s[0];
    if (cp < 0x80u) {
        *text += 1;
    } else if ((cp & 0xE0u) == 0xC0u && s[1]) {
        cp = (uint16_t)(((cp & 0x1Fu) << 6) | (s[1] & 0x3Fu));
        *text += 2;
    } else if ((cp & 0xF0u) == 0xE0u && s[1] && s[2]) {
        cp = (uint16_t)(((cp & 0x0Fu) << 12) | ((s[1] & 0x3Fu) << 6) | (s[2] & 0x3Fu));
        *text += 3;
    } else {
        cp = '?';
        *text += 1;
    }
    return cp;
}

static const lcd_glyph_t *find_glyph(const lcd_font_t *font, uint16_t cp) {
    // Glyphs are sorted by code point; in most fonts ASCII has no gaps.
    uint16_t guess = (uint16_t)(cp - font->glyphs[0].codepoint);
    if (guess < font->count && font->glyphs[guess].codepoint == cp) {
        return &font->glyphs[guess];
    }
    uint16_t lo = 0;
    uint16_t hi = font->count;
    while (lo < hi) {
        uint16_t mid = (uint16_t)((lo + hi) / 2u);
        uint16_t c = font->glyphs[mid].codepoint;
        if (c == cp) {
            return &font->glyphs[mid];
        }
        if (c < cp) {
            lo = (uint16_t)(mid + 1u);
        } else {
            hi = mid;
        }
    }
    if (cp >= 'a' && cp <= 'z') {
        return find_glyph(font, (uint16_t)(cp - 32u));
    }
    return cp == '?' ? 0 : find_glyph(font, '?');
}

// The fonts carry no middle dot (U+00B7). Draw a full stop raised to the
// middle of the "x" when one occurs in text.
enum { CP_MIDDLE_DOT = 0x00B7u };

static uint16_t drawn_codepoint(uint16_t cp) {
    return cp == CP_MIDDLE_DOT ? (uint16_t)'.' : cp;
}

static int16_t middle_dot_lift(const lcd_font_t *font, const lcd_glyph_t *dot) {
    const lcd_glyph_t *x = find_glyph(font, 'x');
    if (!x || x->codepoint != 'x') {
        return 0;
    }
    // From the centre of the x to the centre of the full stop, in pixels.
    return (int16_t)((2 * dot->y_off + dot->h - 2 * x->y_off - x->h) / 2);
}

uint16_t gfx_text_width(const lcd_font_t *font, const char *text) {
    uint16_t w = 0;
    while (*text) {
        const lcd_glyph_t *g = find_glyph(font, drawn_codepoint(utf8_next(&text)));
        if (g) {
            w = (uint16_t)(w + g->advance);
        }
    }
    return w;
}

// Horizontal clip for text and rounded rectangles: only columns x0..x1 are
// drawn. Used to cut a shape or a label exactly where a fill ends (the
// battery level and its percentage).
static int16_t text_clip_x0 = -32768;
static int16_t text_clip_x1 = 32767;

void gfx_clip(int16_t x0, int16_t x1) {
    text_clip_x0 = x0;
    text_clip_x1 = x1;
}

void gfx_clip_reset(void) {
    text_clip_x0 = -32768;
    text_clip_x1 = 32767;
}

static void clip_rect(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t color) {
    int16_t x1 = (int16_t)(x + (int16_t)w - 1);
    if (!w || !h) {
        return;
    }
    if (x < text_clip_x0) {
        x = text_clip_x0;
    }
    if (x1 > text_clip_x1) {
        x1 = text_clip_x1;
    }
    if (x <= x1) {
        lcd_rect((uint16_t)x, (uint16_t)y, (uint16_t)(x1 - x + 1), h, color);
    }
}

static void clip_pixel(int16_t x, int16_t y, uint16_t color) {
    if (x >= text_clip_x0 && x <= text_clip_x1) {
        lcd_pixel(x, y, color);
    }
}

// The next run of equal coverage in a glyph's data.
static inline const uint8_t *glyph_run(const uint8_t *p, uint32_t *alpha, uint32_t *run) {
    uint8_t code = *p++;
    if (code & 0x80u) {
        *alpha = (code >> 2) & 0x0Fu;
        *run = (code & 0x03u) + 1u;
    } else {
        *alpha = (code & 0x40u) ? 15u : 0u;
        *run = (code & 0x3Fu) + 1u;
    }
    return p;
}

static void draw_glyph(int16_t x, int16_t y, const lcd_font_t *font, const lcd_glyph_t *g, uint16_t fg) {
    const uint8_t *p = font->data + g->offset;
    const int16_t gx = (int16_t)(x + g->x_off), gy = (int16_t)(y + g->y_off);
    int16_t x0 = gx, y0 = gy, x1 = (int16_t)(gx + g->w - 1), y1 = (int16_t)(gy + g->h - 1);

    if (x0 < text_clip_x0) x0 = text_clip_x0;
    if (x1 > text_clip_x1) x1 = text_clip_x1;
    uint16_t *line = lcd_window(&x0, &y0, &x1, &y1);
    if (!line) {
        return;
    }
    // The visible part, in columns and rows of the glyph.
    const int32_t left = x0 - gx, right = x1 - gx + 1, first = y0 - gy, last = y1 - gy, w = g->w;
    const uint32_t ink = spread(fg);
    for (int32_t row = 0, col = 0; row <= last;) {
        uint32_t alpha, run;
        p = glyph_run(p, &alpha, &run);
        while (run) {
            int32_t n = w - col < (int32_t)run ? w - col : (int32_t)run;
            if (alpha && row >= first && row <= last) {
                int32_t from = col < left ? left : col, to = col + n > right ? right : col + n;
                uint16_t *q = line + (from - left);
                if (alpha == 15u) {
                    for (; from < to; ++from) *q++ = fg;
                } else if (from < to) {
                    uint32_t a = alpha + (alpha >> 3), over = ink * a + HALVES;
                    for (; from < to; ++from, ++q) *q = gather((over + spread(*q) * (16u - a)) >> 4);
                }
            }
            run -= (uint32_t)n;
            col += n;
            if (col == w) {
                col = 0;
                if (row >= first) line += LCD_WIDTH;
                ++row;
            }
        }
    }
}

// Nothing of a line of text shows in the part being drawn.
static uint8_t text_hidden(int16_t x, int16_t y, const lcd_font_t *font, uint16_t w) {
    int16_t x0 = (int16_t)(x - 4), y0 = (int16_t)(y - 4);
    int16_t x1 = (int16_t)(x + (int16_t)w + 4), y1 = (int16_t)(y + font->line_height + 4);
    return !lcd_window(&x0, &y0, &x1, &y1);
}

int16_t gfx_text(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg) {
    (void)bg; // the letters blend into what is under them
    if (lcd_collecting()) {
        uint16_t w = gfx_text_width(font, text);
        int16_t x0 = x > 2 ? (int16_t)(x - 2) : 0;
        lcd_mark_dirty((uint16_t)x0, (uint16_t)(y < 0 ? 0 : y), (uint16_t)(w + 4u + (x - x0)), font->line_height);
        return (int16_t)(x + w);
    }
    if (text_hidden(x, y, font, 0) && text_hidden(x, y, font, gfx_text_width(font, text))) {
        return (int16_t)(x + gfx_text_width(font, text));
    }
    while (*text) {
        uint16_t cp = utf8_next(&text);
        const lcd_glyph_t *g = find_glyph(font, drawn_codepoint(cp));
        if (!g) {
            continue;
        }
        if (g->w) {
            int16_t lift = cp == CP_MIDDLE_DOT ? middle_dot_lift(font, g) : 0;
            draw_glyph(x, (int16_t)(y - lift), font, g, fg);
        }
        x = (int16_t)(x + g->advance);
    }
    return x;
}

void gfx_text_right(int16_t right, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg) {
    gfx_text((int16_t)(right - (int16_t)gfx_text_width(font, text)), y, font, text, fg, bg);
}

void gfx_text_center(int16_t x, int16_t y, uint16_t w, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg) {
    uint16_t tw = gfx_text_width(font, text);
    gfx_text((int16_t)(x + (tw < w ? (int16_t)((w - tw) / 2u) : 0)), y, font, text, fg, bg);
}

// Coverage of one corner pixel, in sixteenths, by 4x4 supersampling.
// Units are eighths of a pixel: sample k of pixel i sits at (4i + k) * 2 + 1,
// the quarter circle's centre and radius are both 8r.
static uint8_t corner_coverage(uint16_t r, uint16_t i, uint16_t j) {
    int32_t c = (int32_t)r * 8;
    int32_t rr = c * c;
    int32_t dx = c - (int32_t)i * 8 - 7;
    int32_t dy = c - (int32_t)j * 8 - 7;
    if (dx * dx + dy * dy > rr) {
        return 0;
    }
    dx += 6;
    dy += 6;
    if (dx * dx + dy * dy <= rr) {
        return 16;
    }
    // Only boundary pixels need the full 4x4 coverage calculation.
    uint8_t hits = 0;
    for (uint8_t sy = 0; sy < 4u; ++sy) {
        int32_t dy = ((int32_t)j * 4 + sy) * 2 + 1 - c;
        for (uint8_t sx = 0; sx < 4u; ++sx) {
            int32_t dx = ((int32_t)i * 4 + sx) * 2 + 1 - c;
            if (dx * dx + dy * dy <= rr) {
                ++hits;
            }
        }
    }
    return hits;
}

void gfx_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t r, uint16_t color, uint16_t bg) {
    if (!w || !h) {
        return;
    }
    if (r * 2u > w) {
        r = (uint16_t)(w / 2u);
    }
    if (r * 2u > h) {
        r = (uint16_t)(h / 2u);
    }
    if (lcd_collecting()) {
        lcd_mark_dirty(x, y, w, h);
        return;
    }
    if (!r) {
        clip_rect((int16_t)x, (int16_t)y, w, h, color);
        return;
    }
    clip_rect((int16_t)(x + r), (int16_t)y, (uint16_t)(w - 2u * r), h, color);
    clip_rect((int16_t)x, (int16_t)(y + r), r, (uint16_t)(h - 2u * r), color);
    clip_rect((int16_t)(x + w - r), (int16_t)(y + r), r, (uint16_t)(h - 2u * r), color);
    for (uint16_t j = 0; j < r; ++j) {
        int16_t top = (int16_t)(y + j);
        int16_t bottom = (int16_t)(y + h - 1u - j);
        uint16_t i;
        for (i = 0; i < r; ++i) {
            uint8_t cov = corner_coverage(r, i, j);
            if (!cov) {
                continue;
            }
            if (cov == 16u) {
                break;
            }
            uint16_t c = gfx_blend(color, bg, cov);
            int16_t left = (int16_t)(x + i);
            int16_t right = (int16_t)(x + w - 1u - i);
            clip_pixel(left, top, c);
            clip_pixel(right, top, c);
            clip_pixel(left, bottom, c);
            clip_pixel(right, bottom, c);
        }
        if (i < r) {
            uint16_t n = (uint16_t)(r - i);
            clip_rect((int16_t)(x + i), top, n, 1, color);
            clip_rect((int16_t)(x + w - r), top, n, 1, color);
            clip_rect((int16_t)(x + i), bottom, n, 1, color);
            clip_rect((int16_t)(x + w - r), bottom, n, 1, color);
        }
    }
}

void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t width, uint16_t color, uint16_t bg) {
    (void)bg;
    int16_t pad = (int16_t)(width / 2u + 1u);
    int16_t bx0 = (int16_t)((x0 < x1 ? x0 : x1) - pad);
    int16_t by0 = (int16_t)((y0 < y1 ? y0 : y1) - pad);
    int16_t bx1 = (int16_t)((x0 > x1 ? x0 : x1) + pad);
    int16_t by1 = (int16_t)((y0 > y1 ? y0 : y1) + pad);

    if (bx0 < 0) bx0 = 0;
    if (by0 < 0) by0 = 0;
    if (lcd_collecting()) {
        lcd_mark_dirty((uint16_t)bx0, (uint16_t)by0, (uint16_t)(bx1 - bx0 + 1), (uint16_t)(by1 - by0 + 1));
        return;
    }

    // Everything in eighths of a pixel; endpoints sit on pixel centres.
    int32_t ax = x0 * 8 + 4;
    int32_t ay = y0 * 8 + 4;
    int32_t vx = (x1 - x0) * 8;
    int32_t vy = (y1 - y0) * 8;
    int64_t len2 = (int64_t)vx * vx + (int64_t)vy * vy;
    int64_t hw = (int64_t)width * 4; // half width in eighths
    int64_t hw2 = hw * hw;

    for (int16_t py = by0; py <= by1; ++py) {
        for (int16_t px = bx0; px <= bx1; ++px) {
            uint8_t hits = 0;
            for (uint8_t sy = 0; sy < 4u; ++sy) {
                for (uint8_t sx = 0; sx < 4u; ++sx) {
                    int32_t qx = px * 8 + sx * 2 + 1 - ax;
                    int32_t qy = py * 8 + sy * 2 + 1 - ay;
                    int64_t dot = (int64_t)qx * vx + (int64_t)qy * vy;
                    uint8_t inside;
                    if (len2 == 0 || dot <= 0) {
                        inside = (int64_t)qx * qx + (int64_t)qy * qy <= hw2;
                    } else if (dot >= len2) {
                        int64_t ex = qx - vx;
                        int64_t ey = qy - vy;
                        inside = ex * ex + ey * ey <= hw2;
                    } else {
                        // distance^2 = cross^2 / len2; compare without dividing
                        int64_t cross = (int64_t)qx * vy - (int64_t)qy * vx;
                        inside = cross * cross <= hw2 * len2;
                    }
                    hits = (uint8_t)(hits + inside);
                }
            }
            if (hits) {
                int16_t from = px, to = px;
                uint16_t *p = lcd_span(py, &from, &to);
                if (p) *p = gfx_blend(color, *p, hits);
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Composited effects
// ---------------------------------------------------------------------------

static uint32_t dither(int16_t x, int16_t y) {
    static const uint8_t bayer[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    return bayer[((unsigned)y & 3u) * 4u + ((unsigned)x & 3u)] * 16u + 8u;
}

// A colour laid over others with one alpha: a = 0 keeps what is there and
// a = 256 gives the colour, both exactly. Red and blue share a word, in 8.8;
// t, 0..255, dithers the rounding.
typedef struct { uint32_t rb, g, inv; } veil_t;

static inline uint32_t red_blue(uint32_t c) {
    return (c & 0x1Fu) | (c >> 11) << 16;
}

static inline veil_t veil(uint32_t color, uint32_t a, uint32_t t) {
    return (veil_t){red_blue(color) * a + t * 0x10001u, ((color >> 5) & 0x3Fu) * a + t, 256u - a};
}

static inline uint16_t under_veil(uint32_t under, const veil_t *v) {
    uint32_t rb = red_blue(under) * v->inv + v->rb, g = ((under >> 5) & 0x3Fu) * v->inv + v->g;
    return (uint16_t)((rb >> 24) << 11 | (g >> 8) << 5 | ((rb >> 8) & 0x1Fu));
}

static uint16_t mix(uint16_t under, uint16_t color, uint32_t a, uint32_t t) {
    veil_t v = veil(color, a, t);
    return under_veil(under, &v);
}

// Collecting, or nothing of the box shows in the part being drawn.
static uint8_t mark_box(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!lcd_collecting()) {
        int16_t x0 = (int16_t)x, y0 = (int16_t)y, x1 = (int16_t)(x + w - 1), y1 = (int16_t)(y + h - 1);
        return !lcd_window(&x0, &y0, &x1, &y1);
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (w > 0 && h > 0) {
        lcd_mark_dirty((uint16_t)x, (uint16_t)y, (uint16_t)w, (uint16_t)h);
    }
    return 1;
}

void gfx_card(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t r, uint16_t top, uint16_t bottom) {
    if (!w || !h || mark_box(x, y, w, h)) {
        return;
    }
    if (r * 2u > w) r = (uint16_t)(w / 2u);
    if (r * 2u > h) r = (uint16_t)(h / 2u);
    const int16_t right = (int16_t)(x + (int16_t)w - 1);
    int16_t x0 = x, x1 = right, y0 = y, y1 = (int16_t)(y + (int16_t)h - 1);
    uint16_t *line = lcd_window(&x0, &y0, &x1, &y1);
    for (int16_t py = y0; line && py <= y1; ++py, line += LCD_WIDTH) {
        uint16_t row = (uint16_t)(py - y), j = row < h - 1u - row ? row : (uint16_t)(h - 1u - row);
        lcd_four_t shade;
        for (uint8_t i = 0; i < 4u; ++i) {
            shade.c[i] = top == bottom ? top : mix(top, bottom, h > 1u ? row * 256u / (h - 1u) : 0u, dither(i, py));
        }
        if (j >= r) {
            lcd_fill_pattern(line, x0, x1, &shade);
            continue;
        }
        // Rounded ends pixel by pixel, the long middle in one go.
        int16_t from = x0, to = x1;
        for (uint16_t i = 0; i < r; ++i) {
            int16_t near = (int16_t)(x + (int16_t)i), far = (int16_t)(right - (int16_t)i);
            uint8_t cover = corner_coverage(r, i, j);
            if (near >= x0 && near <= x1) line[near - x0] = gfx_blend(shade.c[near & 3], line[near - x0], cover);
            if (far >= x0 && far <= x1 && far != near) line[far - x0] = gfx_blend(shade.c[far & 3], line[far - x0], cover);
        }
        if (from < x + (int16_t)r) from = (int16_t)(x + (int16_t)r);
        if (to > right - (int16_t)r) to = (int16_t)(right - (int16_t)r);
        if (from <= to) lcd_fill_pattern(line + (from - x0), from, to, &shade);
    }
}

void gfx_fade(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t color, uint16_t a0, uint16_t a1) {
    if (!w || !h || mark_box(x, y, w, h)) {
        return;
    }
    int16_t x0 = x, x1 = (int16_t)(x + (int16_t)w - 1), y0 = y, y1 = (int16_t)(y + (int16_t)h - 1);
    uint16_t *line = lcd_window(&x0, &y0, &x1, &y1);
    for (int16_t py = y0; line && py <= y1; ++py, line += LCD_WIDTH) {
        uint32_t a = (uint32_t)(a0 + ((int32_t)a1 - a0) * (py - y) / (h > 1u ? h - 1 : 1));
        uint16_t *end = line + (x1 - x0);
        veil_t v[4];
        for (uint8_t i = 0; i < 4u; ++i) v[i] = veil(color, a, dither((int16_t)(x0 + i), py));
        for (uint8_t i = 0; i < 4u; ++i) {
            for (uint16_t *p = line + i; p <= end; p += 4) *p = under_veil(*p, &v[i]);
        }
    }
}

void gfx_glow(int16_t cx, int16_t cy, uint16_t rx, uint16_t ry, uint16_t color, uint16_t alpha) {
    if (!rx || !ry || mark_box(cx - rx, cy - ry, 2 * rx + 1, 2 * ry + 1)) {
        return;
    }
    const uint32_t kx = 65536u / ((uint32_t)rx * rx), ky = 65536u / ((uint32_t)ry * ry);
    int16_t x0 = (int16_t)(cx - (int16_t)rx), x1 = (int16_t)(cx + (int16_t)rx);
    int16_t y0 = (int16_t)(cy - (int16_t)ry), y1 = (int16_t)(cy + (int16_t)ry);
    uint16_t *line = lcd_window(&x0, &y0, &x1, &y1);
    for (int16_t py = y0; line && py <= y1; ++py, line += LCD_WIDTH) {
        const uint32_t qy = (uint32_t)((py - cy) * (py - cy)) * ky;
        const uint32_t light[4] = {dither(0, py), dither(1, py), dither(2, py), dither(3, py)};
        uint16_t *p = line;
        for (int32_t x = x0; x <= x1; ++x, ++p) {
            uint32_t q = qy + (uint32_t)((x - cx) * (x - cx)) * kx;
            if (q >= 65536u) continue;
            q = (65536u - q) >> 8;
            const veil_t v = veil(color, alpha * q * q >> 16, light[x & 3]);
            *p = under_veil(*p, &v);
        }
    }
}

void gfx_mix_pixel(int16_t x, int16_t y, uint16_t color, uint16_t alpha) {
    int16_t x1 = x;
    uint16_t *p = lcd_span(y, &x, &x1);
    if (p) *p = mix(*p, color, alpha, 128u);
}

void gfx_mix_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color, uint16_t alpha) {
    int16_t dx = (int16_t)(x1 - x0), dy = (int16_t)(y1 - y0);
    int16_t ax = dx < 0 ? (int16_t)-dx : dx, ay = dy < 0 ? (int16_t)-dy : dy;
    int16_t n = ax > ay ? ax : ay;
    if (mark_box(x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, ax + 1, ay + 1)) {
        return;
    }
    for (int16_t i = 0; i <= n; ++i) {
        gfx_mix_pixel((int16_t)(x0 + (n ? (dx * i * 2 + n) / (2 * n) : 0)),
                      (int16_t)(y0 + (n ? (dy * i * 2 + n) / (2 * n) : 0)), color, alpha);
    }
}

// The rows of a glyph as bits, column 0 lowest: where it is solid and where
// it is drawn at all. Shifted by MARGIN to leave room to grow.
enum { MARGIN = 3, GLYPH_ROWS = 48 + 2 * MARGIN };

static void glyph_bits(const lcd_font_t *font, const lcd_glyph_t *g, uint64_t solid[GLYPH_ROWS], uint64_t any[GLYPH_ROWS]) {
    const uint8_t *p = font->data + g->offset;
    for (uint32_t row = 0; row < GLYPH_ROWS; ++row) solid[row] = any[row] = 0;
    for (uint32_t row = 0, col = 0; row < g->h && row + 2u * MARGIN < GLYPH_ROWS;) {
        uint32_t alpha, run;
        p = glyph_run(p, &alpha, &run);
        while (run) {
            uint32_t n = g->w - col < run ? g->w - col : run;
            uint64_t bits = (((uint64_t)1 << n) - 1u) << (col + MARGIN);
            if (alpha > 2u) any[row + MARGIN] |= bits;
            if (alpha > 8u) solid[row + MARGIN] |= bits;
            run -= n;
            col += n;
            if (col == g->w) {
                col = 0;
                if (++row >= g->h) break;
            }
        }
    }
}

// Grown by one pixel up, down and to both sides.
static uint64_t grown(const uint64_t bits[GLYPH_ROWS], uint32_t row) {
    uint64_t v = bits[row] | bits[row] << 1 | bits[row] >> 1;
    if (row) v |= bits[row - 1u];
    if (row + 1u < GLYPH_ROWS) v |= bits[row + 1u];
    return v;
}

typedef void (*edge_t)(uint16_t *p, uint32_t ink, uint8_t strong);

// Calls `edge` for every pixel around the letters: strong ones and soft ones.
static void text_edge(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint32_t ink, uint8_t reach, edge_t edge) {
    uint64_t solid[GLYPH_ROWS], any[GLYPH_ROWS];
    while (*text) {
        const lcd_glyph_t *g = find_glyph(font, drawn_codepoint(utf8_next(&text)));
        if (!g) continue;
        int16_t gx = (int16_t)(x + g->x_off - MARGIN), gy = (int16_t)(y + g->y_off - MARGIN);
        int16_t x0 = gx, y0 = gy, x1 = (int16_t)(gx + g->w + 2 * MARGIN - 1), y1 = (int16_t)(gy + g->h + 2 * MARGIN - 1);
        x = (int16_t)(x + g->advance);
        uint16_t *line = g->w ? lcd_window(&x0, &y0, &x1, &y1) : 0;
        if (!line) continue;
        glyph_bits(font, g, solid, any);
        for (uint8_t i = 1; i < reach; ++i) { // the soft edge reaches further out
            uint64_t above = 0;
            for (uint32_t row = 0; row < GLYPH_ROWS; ++row) {
                uint64_t v = grown(any, row);
                if (row) any[row - 1u] = above;
                above = v;
            }
            any[GLYPH_ROWS - 1u] = above;
        }
        for (int16_t py = y0; py <= y1; ++py, line += LCD_WIDTH) {
            uint32_t row = (uint32_t)(py - gy);
            uint64_t strong = grown(solid, row) >> (x0 - gx), soft = grown(any, row) >> (x0 - gx);
            uint16_t *p = line;
            for (soft |= strong; soft && p <= line + (x1 - x0); ++p, soft >>= 1, strong >>= 1) {
                if (soft & 1u) edge(p, ink, strong & 1u);
            }
        }
    }
}

static void edge_dark(uint16_t *p, uint32_t ink, uint8_t strong) {
    (void)ink;
    *p = strong ? (*p >> 3) & 0x18E3u : (*p >> 1) & 0x7BEFu; // an eighth or half of the light
}

static void edge_glow(uint16_t *p, uint32_t ink, uint8_t strong) {
    uint32_t a = strong ? 6u : 2u;
    *p = gather((ink * a + spread(*p) * (16u - a) + HALVES) >> 4);
}

int16_t gfx_text_glow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg) {
    if (!lcd_collecting()) text_edge(x, y, font, text, spread(fg), MARGIN - 1, edge_glow);
    return gfx_text(x, y, font, text, fg, fg);
}

int16_t gfx_text_shadow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg) {
    if (!lcd_collecting()) text_edge(x, y, font, text, 0, 1, edge_dark);
    return gfx_text(x, y, font, text, fg, 0);
}

int16_t gfx_text_caps(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg) {
    char one[4] = {0};
    while (*text) {
        const char *start = text;
        uint8_t n = 0;
        utf8_next(&text);
        while (start < text) one[n++] = *start++;
        one[n] = 0;
        if (one[0] >= 'a' && one[0] <= 'z') one[0] = (char)(one[0] - 32);
        x = (int16_t)(gfx_text(x, y, font, one, fg, fg) + 1);
    }
    return x;
}

void gfx_text_mask(const lcd_font_t *font, const char *text, uint8_t *mask, uint16_t w, uint16_t h) {
    int16_t x = 0;
    for (uint32_t i = 0; i < (uint32_t)w * h; ++i) mask[i] = 0;
    while (*text) {
        const lcd_glyph_t *g = find_glyph(font, utf8_next(&text));
        if (!g) continue;
        const uint8_t *p = font->data + g->offset;
        uint32_t total = (uint32_t)g->w * g->h;
        for (uint32_t i = 0; i < total;) {
            uint32_t alpha, run;
            p = glyph_run(p, &alpha, &run);
            for (; run; --run, ++i) {
                int32_t mx = x + g->x_off + (int32_t)(i % g->w), my = g->y_off + (int32_t)(i / g->w);
                if (alpha && mx >= 0 && my >= 0 && mx < w && my < h) mask[my * w + mx] = (uint8_t)alpha;
            }
        }
        x = (int16_t)(x + g->advance);
    }
}
