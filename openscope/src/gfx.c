#include "gfx.h"

#include "display.h"

uint16_t gfx_blend(uint16_t fg, uint16_t bg, uint8_t alpha16) {
    if (alpha16 >= 16u) {
        return fg;
    }
    if (!alpha16) {
        return bg;
    }
    uint32_t inv = 16u - alpha16;
    uint32_t r = (((fg >> 11) & 0x1Fu) * alpha16 + ((bg >> 11) & 0x1Fu) * inv + 8u) >> 4;
    uint32_t g = (((fg >> 5) & 0x3Fu) * alpha16 + ((bg >> 5) & 0x3Fu) * inv + 8u) >> 4;
    uint32_t b = ((fg & 0x1Fu) * alpha16 + (bg & 0x1Fu) * inv + 8u) >> 4;
    return (uint16_t)((r << 11) | (g << 5) | b);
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
    // Glyphs are sorted by code point.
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

// Strength of the ink, 0..16. Below 16 text only tints what is under it.
static uint8_t text_ink = 16;

static void glyph_span(int16_t x, int16_t y, uint16_t n, uint16_t fg, uint16_t bg, uint8_t alpha16) {
    int16_t x1 = (int16_t)(x + (int16_t)n - 1);
    if (y < 0 || y >= (int16_t)LCD_HEIGHT) {
        return;
    }
    if (x < text_clip_x0) {
        x = text_clip_x0;
    }
    if (x1 > text_clip_x1) {
        x1 = text_clip_x1;
    }
    if (x < 0) x = 0;
    if (x1 >= (int16_t)LCD_WIDTH) x1 = LCD_WIDTH - 1;
    if (x > x1) {
        return;
    }
    if (alpha16 < 16u) {
        uint16_t *p = lcd_span(y, &x, &x1);
        if (p) {
            for (; x <= x1; ++x, ++p) *p = gfx_blend(fg, *p, alpha16);
            return;
        }
        fg = gfx_blend(fg, bg, alpha16);
    }
    if (x == x1) {
        lcd_pixel(x, y, fg);
    } else {
        lcd_rect((uint16_t)x, (uint16_t)y, (uint16_t)(x1 - x + 1), 1, fg);
    }
}

// The next run of equal coverage in a glyph's data.
static const uint8_t *glyph_run(const uint8_t *p, uint8_t *alpha, uint8_t *run) {
    uint8_t code = *p++;
    if (code & 0x80u) {
        *alpha = (uint8_t)((code >> 2) & 0x0Fu);
        *run = (uint8_t)((code & 0x03u) + 1u);
    } else {
        *alpha = (code & 0x40u) ? 15u : 0u;
        *run = (uint8_t)((code & 0x3Fu) + 1u);
    }
    return p;
}

static void draw_glyph(int16_t x, int16_t y, const lcd_font_t *font, const lcd_glyph_t *g, uint16_t fg, uint16_t bg) {
    const uint8_t *p = font->data + g->offset;
    uint32_t total = (uint32_t)g->w * g->h;
    uint32_t i = 0;
    int16_t gx = (int16_t)(x + g->x_off);
    int16_t gy = (int16_t)(y + g->y_off);

    while (i < total) {
        uint8_t alpha;
        uint8_t run;
        p = glyph_run(p, &alpha, &run);
        if (!alpha) {
            i += run;
            continue;
        }
        alpha = alpha == 15u ? 16u : (uint8_t)(alpha + (alpha >> 3));
        alpha = (uint8_t)((alpha * text_ink + 8u) >> 4);
        while (run) {
            uint16_t col = (uint16_t)(i % g->w);
            uint16_t row = (uint16_t)(i / g->w);
            uint16_t n = (uint16_t)(g->w - col);
            if (n > run) n = run;
            // All pixels in an RLE run share a colour, including soft edges.
            glyph_span((int16_t)(gx + col), (int16_t)(gy + row), n, fg, bg, alpha);
            i += n;
            run = (uint8_t)(run - n);
        }
    }
}

int16_t gfx_text(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg) {
    if (lcd_collecting()) {
        uint16_t w = gfx_text_width(font, text);
        int16_t x0 = x > 2 ? (int16_t)(x - 2) : 0;
        lcd_mark_dirty((uint16_t)x0, (uint16_t)(y < 0 ? 0 : y), (uint16_t)(w + 4u + (x - x0)), font->line_height);
        return (int16_t)(x + w);
    }
    while (*text) {
        uint16_t cp = utf8_next(&text);
        const lcd_glyph_t *g = find_glyph(font, drawn_codepoint(cp));
        if (!g) {
            continue;
        }
        if (g->w) {
            int16_t lift = cp == CP_MIDDLE_DOT ? middle_dot_lift(font, g) : 0;
            draw_glyph(x, (int16_t)(y - lift), font, g, fg, bg);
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
                glyph_span(px, py, 1, color, bg, hits);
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

// a = 0 keeps `under` and a = 256 gives `color`, both exactly; t is 0..255.
static uint16_t mix(uint16_t under, uint16_t color, uint32_t a, uint32_t t) {
    uint32_t inv = 256u - a;
    uint32_t r = ((under >> 11) * inv + (color >> 11) * a + t) >> 8;
    uint32_t g = (((under >> 5) & 0x3Fu) * inv + ((color >> 5) & 0x3Fu) * a + t) >> 8;
    uint32_t b = ((under & 0x1Fu) * inv + (color & 0x1Fu) * a + t) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

static uint8_t mark_box(int32_t x, int32_t y, int32_t w, int32_t h) {
    if (!lcd_collecting()) {
        return 0;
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
    for (uint16_t row = 0; row < h; ++row) {
        int16_t x0 = x, x1 = (int16_t)(x + (int16_t)w - 1), right = x1;
        int16_t py = (int16_t)(y + (int16_t)row);
        uint16_t *p = lcd_span(py, &x0, &x1);
        uint16_t shade[4];
        uint16_t j = row < h - 1u - row ? row : (uint16_t)(h - 1u - row);
        if (!p) {
            continue;
        }
        for (uint8_t i = 0; i < 4u; ++i) {
            shade[i] = mix(top, bottom, h > 1u ? row * 256u / (h - 1u) : 0u, dither(i, py));
        }
        // Rounded ends pixel by pixel, the long middle in one go.
        int16_t from = j < r ? (int16_t)(x + (int16_t)r) : x0, to = j < r ? (int16_t)(right - (int16_t)r) : x1;
        while (x0 <= x1) {
            if (x0 >= from && x0 <= to) {
                int16_t end = to < x1 ? to : x1;
                for (; x0 <= end; ++x0) *p++ = shade[x0 & 3];
            } else {
                uint16_t i = (uint16_t)(x0 - x < right - x0 ? x0 - x : right - x0);
                *p = gfx_blend(shade[x0 & 3], *p, corner_coverage(r, i, j));
                ++p;
                ++x0;
            }
        }
    }
}

void gfx_fade(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t color, uint16_t a0, uint16_t a1) {
    if (!w || !h || mark_box(x, y, w, h)) {
        return;
    }
    for (uint16_t row = 0; row < h; ++row) {
        int16_t x0 = x, x1 = (int16_t)(x + (int16_t)w - 1), py = (int16_t)(y + (int16_t)row);
        uint32_t a = (uint32_t)(a0 + ((int32_t)a1 - a0) * row / (h > 1u ? h - 1 : 1));
        uint16_t *p = lcd_span(py, &x0, &x1);
        for (; p && x0 <= x1; ++x0, ++p) *p = mix(*p, color, a, dither(x0, py));
    }
}

void gfx_glow(int16_t cx, int16_t cy, uint16_t rx, uint16_t ry, uint16_t color, uint16_t alpha) {
    if (!rx || !ry || mark_box(cx - rx, cy - ry, 2 * rx + 1, 2 * ry + 1)) {
        return;
    }
    uint32_t kx = 65536u / ((uint32_t)rx * rx), ky = 65536u / ((uint32_t)ry * ry);
    for (int16_t dy = (int16_t)-(int16_t)ry; dy <= (int16_t)ry; ++dy) {
        int16_t py = (int16_t)(cy + dy), x0 = (int16_t)(cx - (int16_t)rx), x1 = (int16_t)(cx + (int16_t)rx);
        uint32_t qy = (uint32_t)(dy * dy) * ky;
        uint16_t *p = lcd_span(py, &x0, &x1);
        for (; p && x0 <= x1; ++x0, ++p) {
            uint32_t q = qy + (uint32_t)((x0 - cx) * (x0 - cx)) * kx;
            if (q >= 65536u) continue;
            q = (65536u - q) >> 8;
            *p = mix(*p, color, alpha * q * q >> 16, dither(x0, py));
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

int16_t gfx_text_glow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg) {
    static const int8_t spill[][3] = {{-3, 0, 1}, {3, 0, 1}, {0, -3, 1}, {0, 3, 1}, {-1, -1, 2}, {1, 1, 2}, {-1, 1, 2}, {1, -1, 2}};
    if (!lcd_collecting()) {
        for (uint8_t i = 0; i < sizeof(spill) / sizeof(spill[0]); ++i) {
            text_ink = (uint8_t)spill[i][2];
            gfx_text((int16_t)(x + spill[i][0]), (int16_t)(y + spill[i][1]), font, text, fg, fg);
        }
        text_ink = 16;
    }
    return gfx_text(x, y, font, text, fg, fg);
}

int16_t gfx_text_shadow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg) {
    if (!lcd_collecting()) {
        text_ink = 14;
        for (int8_t d = -1; d <= 1; d = (int8_t)(d + 2)) {
            gfx_text((int16_t)(x + d), y, font, text, 0, 0);
            gfx_text(x, (int16_t)(y + d), font, text, 0, 0);
        }
        text_ink = 16;
    }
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
            uint8_t alpha, run;
            p = glyph_run(p, &alpha, &run);
            for (; run; --run, ++i) {
                int32_t mx = x + g->x_off + (int32_t)(i % g->w), my = g->y_off + (int32_t)(i / g->w);
                if (alpha && mx >= 0 && my >= 0 && mx < w && my < h) mask[my * w + mx] = alpha;
            }
        }
        x = (int16_t)(x + g->advance);
    }
}
