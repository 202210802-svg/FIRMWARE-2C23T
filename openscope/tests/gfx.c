#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/gfx.c"

static uint16_t pixels[LCD_WIDTH * LCD_HEIGHT] __attribute__((aligned(4)));
static uint16_t expected[LCD_WIDTH * LCD_HEIGHT];
static uint16_t *output = pixels;
static int16_t reference_x0;
static int16_t reference_x1 = LCD_WIDTH - 1;
static uint8_t collecting;
static int16_t part_x0, part_y0, part_x1 = LCD_WIDTH - 1, part_y1 = LCD_HEIGHT - 1; // being drawn
static unsigned marks;

uint8_t lcd_collecting(void) { return collecting; }
void lcd_mark_dirty(uint16_t x, uint16_t y, uint16_t w, uint16_t h) {
    (void)x; (void)y;
    assert(collecting && w && h);
    ++marks;
}
void lcd_pixel(int16_t x, int16_t y, uint16_t color) {
    assert(!collecting);
    if (x >= 0 && y >= 0 && x < (int16_t)LCD_WIDTH && y < (int16_t)LCD_HEIGHT) {
        output[(uint32_t)y * LCD_WIDTH + x] = color;
    }
}
void lcd_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color) {
    assert(!collecting);
    for (uint32_t row = y; row < (uint32_t)y + h && row < LCD_HEIGHT; ++row) {
        for (uint32_t col = x; col < (uint32_t)x + w && col < LCD_WIDTH; ++col) {
            output[row * LCD_WIDTH + col] = color;
        }
    }
}

uint16_t *lcd_span(int16_t y, int16_t *x0, int16_t *x1) {
    int16_t y0 = y;
    return lcd_window(x0, &y0, x1, &y);
}

uint16_t *lcd_window(int16_t *x0, int16_t *y0, int16_t *x1, int16_t *y1) {
    if (collecting) return 0;
    if (*x0 < part_x0) *x0 = part_x0;
    if (*x1 > part_x1) *x1 = part_x1;
    if (*y0 < part_y0) *y0 = part_y0;
    if (*y1 > part_y1) *y1 = part_y1;
    return *x0 <= *x1 && *y0 <= *y1 ? &output[(uint32_t)*y0 * LCD_WIDTH + (uint16_t)*x0] : 0;
}

void lcd_fill_pattern(uint16_t *p, int16_t x0, int16_t x1, const lcd_four_t *four) {
    for (; x0 <= x1; ++x0) *p++ = four->c[x0 & 3];
}

static void clear(void) {
    for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; ++i) pixels[i] = expected[i] = 0x0841;
    output = pixels;
}

static void reference_pixel(int16_t x, int16_t y, uint16_t color) {
    if (x >= reference_x0 && x <= reference_x1) {
        output = expected;
        lcd_pixel(x, y, color);
        output = pixels;
    }
}

static uint8_t reference_coverage(uint16_t r, uint16_t i, uint16_t j) {
    int32_t c = (int32_t)r * 8;
    uint8_t hits = 0;
    for (uint8_t sy = 0; sy < 4; ++sy) {
        for (uint8_t sx = 0; sx < 4; ++sx) {
            int32_t dx = (int32_t)i * 8 + sx * 2 + 1 - c;
            int32_t dy = (int32_t)j * 8 + sy * 2 + 1 - c;
            hits += dx * dx + dy * dy <= c * c;
        }
    }
    return hits;
}

static void reference_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                                uint16_t r, uint16_t color, uint16_t bg) {
    if (!w || !h) return;
    if (2u * r > w) r = w / 2u;
    if (2u * r > h) r = h / 2u;
    for (uint16_t row = 0; row < h; ++row) {
        for (uint16_t col = 0; col < w; ++col) {
            uint8_t cov = 16;
            uint16_t cx = col < r ? col : (uint16_t)(w - col - 1u);
            uint16_t cy = row < r ? row : (uint16_t)(h - row - 1u);
            if (cx < r && cy < r) cov = reference_coverage(r, cx, cy);
            if (cov) reference_pixel((int16_t)(x + col), (int16_t)(y + row), gfx_blend(color, bg, cov));
        }
    }
}

static void test_round_rects(void) {
    for (uint16_t r = 0; r <= 120u; ++r) {
        for (uint8_t clipped = 0; clipped < 2; ++clipped) {
            clear();
            reference_x0 = clipped ? 19 : 0;
            reference_x1 = clipped ? 151 : LCD_WIDTH - 1;
            gfx_clip(reference_x0, reference_x1);
            gfx_round_rect(5, 3, 260, 234, r, 0xAF35, 0x0841);
            reference_round_rect(5, 3, 260, 234, r, 0xAF35, 0x0841);
            assert(!memcmp(pixels, expected, sizeof(pixels)));
        }
    }
    for (uint16_t w = 0; w <= 20; ++w) {
        clear();
        gfx_clip_reset();
        reference_x0 = 0;
        reference_x1 = LCD_WIDTH - 1;
        gfx_round_rect(310, 234, w, 9, 40, 0xAF35, 0x0841);
        reference_round_rect(310, 234, w, 9, 40, 0xAF35, 0x0841);
        assert(!memcmp(pixels, expected, sizeof(pixels)));
    }
}

static void reference_glyph(int16_t x, int16_t y, const lcd_font_t *font,
                           const lcd_glyph_t *g, uint16_t fg, uint16_t bg) {
    const uint8_t *p = font->data + g->offset;
    uint32_t i = 0;
    uint32_t total = (uint32_t)g->w * g->h;
    while (i < total) {
        uint8_t code = *p++;
        uint8_t alpha = code & 0x80u ? (code >> 2) & 15u : (code & 0x40u ? 15u : 0u);
        uint8_t run = (code & 0x80u ? code & 3u : code & 63u) + 1u;
        assert(i + run <= total);
        uint16_t color = gfx_blend(fg, bg, alpha == 15u ? 16u : (uint8_t)(alpha + (alpha >> 3)));
        while (run--) {
            if (alpha) {
                reference_pixel((int16_t)(x + g->x_off + i % g->w),
                                (int16_t)(y + g->y_off + i / g->w), color);
            }
            ++i;
        }
    }
}

static void test_glyphs(void) {
    static const lcd_font_t *const fonts[] = {&font_huge, &font_large, &font_medium, &font_small, &font_icons};
    static const int16_t positions[][2] = {{8, 8}, {-4, -6}, {315, 230}};
    for (unsigned f = 0; f < sizeof(fonts) / sizeof(fonts[0]); ++f) {
        for (uint16_t g = 0; g < fonts[f]->count; ++g) {
            if (!fonts[f]->glyphs[g].w) continue;
            for (unsigned pos = 0; pos < sizeof(positions) / sizeof(positions[0]); ++pos) {
                clear();
                reference_x0 = pos == 0 ? 10 : 0;
                reference_x1 = pos == 0 ? 22 : LCD_WIDTH - 1;
                gfx_clip(reference_x0, reference_x1);
                draw_glyph(positions[pos][0], positions[pos][1], fonts[f], &fonts[f]->glyphs[g], 0xFFFF);
                reference_glyph(positions[pos][0], positions[pos][1], fonts[f], &fonts[f]->glyphs[g], 0xFFFF, 0x0841);
                assert(!memcmp(pixels, expected, sizeof(pixels)));
            }
        }
    }
    gfx_clip_reset();
}

static void test_collect(void) {
    clear();
    collecting = 1;
    marks = 0;
    gfx_text(3, 4, &font_medium, "123.4 V", 0xFFFF, 0x0841);
    gfx_round_rect(2, 3, 70, 20, 8, 0xFFFF, 0x0841);
    collecting = 0;
    assert(marks == 2);
    assert(!memcmp(pixels, expected, sizeof(pixels)));
}

// Lowest pixel row that is not background, or -1.
static int lowest_lit_row(void) {
    for (int row = LCD_HEIGHT - 1; row >= 0; --row) {
        for (unsigned col = 0; col < LCD_WIDTH; ++col) {
            if (pixels[(unsigned)row * LCD_WIDTH + col] != 0x0841) return row;
        }
    }
    return -1;
}

// The fonts have no middle dot: it is the full stop, as wide, but raised to
// the middle of the x instead of sitting on the baseline.
static void test_middle_dot(void) {
    int stop_row;
    int dot_row;
    assert(gfx_text_width(&font_medium, "a\xC2\xB7" "b") == gfx_text_width(&font_medium, "a.b"));
    clear();
    gfx_text(10, 10, &font_medium, ".", 0xFFFF, 0x0841);
    stop_row = lowest_lit_row();
    clear();
    gfx_text(10, 10, &font_medium, "\xC2\xB7", 0xFFFF, 0x0841);
    dot_row = lowest_lit_row();
    assert(dot_row > 10 && dot_row < stop_row);
}

static unsigned next(unsigned *seed) { return (*seed = *seed * 1664525u + 1013904223u) >> 16; }

static unsigned field(uint16_t c, unsigned i) { return i == 0 ? c >> 11 : i == 1 ? (c >> 5) & 63u : c & 31u; }

// Mixing several fields of a colour in one multiplication gives exactly what
// mixing them one by one does.
static void test_mixing(void) {
    unsigned seed = 3;
    for (unsigned n = 0; n < 200000u; ++n) {
        uint16_t a = (uint16_t)next(&seed), b = (uint16_t)next(&seed);
        unsigned part = next(&seed) % 17u, a8 = next(&seed) % 257u, t = next(&seed) % 256u;
        uint16_t blended = gfx_blend(a, b, (uint8_t)part), mixed = mix(b, a, a8, t);
        for (unsigned i = 0; i < 3u; ++i) {
            assert(field(blended, i) == (field(a, i) * part + field(b, i) * (16u - part) + 8u) >> 4);
            assert(field(mixed, i) == (field(b, i) * (256u - a8) + field(a, i) * a8 + t) >> 8);
        }
    }
}

static void draw_scene(void) {
    gfx_card(0, 0, LCD_WIDTH, LCD_HEIGHT, 0, 0x31A6, 0x18E3);
    gfx_card(21, 9, 131, 57, 9, 0x5B0D, 0x2106);
    gfx_fade(13, 30, 177, 90, 0x07FF, 200, 10);
    gfx_glow(200, 120, 70, 41, 0xFD20, 200);
    gfx_text_glow(17, 90, &font_huge, "-12.50", 0x07F0);
    gfx_text_shadow(150, 40, &font_stat, "0.090", 0xFFFF);
    gfx_text_shadow(151, 70, &font_small, "Vpp 12.5 \xC2\xB5s", 0xFE40);
    gfx_line(10, 200, 290, 150, 3, 0xF81F, 0);
    gfx_mix_line(5, 5, 300, 230, 0xFFFF, 90);
}

// Any part of a picture drawn on its own equals that part of the whole.
static void test_parts(void) {
    unsigned seed = 11;
    clear();
    draw_scene();
    memcpy(expected, pixels, sizeof(expected));
    for (unsigned n = 0; n < 300u; ++n) {
        part_x0 = (int16_t)(next(&seed) % LCD_WIDTH);
        part_y0 = (int16_t)(next(&seed) % LCD_HEIGHT);
        part_x1 = (int16_t)(part_x0 + (int)(next(&seed) % (LCD_WIDTH - (unsigned)part_x0)));
        part_y1 = (int16_t)(part_y0 + (int)(next(&seed) % (LCD_HEIGHT - (unsigned)part_y0)));
        for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; ++i) pixels[i] = 0x0841;
        draw_scene();
        for (int y = 0; y < (int)LCD_HEIGHT; ++y) {
            for (int x = 0; x < (int)LCD_WIDTH; ++x) {
                unsigned i = (unsigned)y * LCD_WIDTH + (unsigned)x;
                uint8_t inside = x >= part_x0 && x <= part_x1 && y >= part_y0 && y <= part_y1;
                assert(pixels[i] == (inside ? expected[i] : 0x0841));
            }
        }
    }
    part_x0 = part_y0 = 0;
    part_x1 = LCD_WIDTH - 1;
    part_y1 = LCD_HEIGHT - 1;
}

// The dark edge touches every side of a letter and nothing further away.
static void test_shadow(void) {
    for (unsigned i = 0; i < LCD_WIDTH * LCD_HEIGHT; ++i) expected[i] = pixels[i] = 0xFFFF;
    output = expected;
    gfx_text(100, 100, &font_large, "H", 0x07E0, 0);
    output = pixels;
    gfx_text_shadow(100, 100, &font_large, "H", 0x07E0);
    unsigned dark = 0;
    for (int y = 1; y < (int)LCD_HEIGHT - 1; ++y) {
        for (int x = 1; x < (int)LCD_WIDTH - 1; ++x) {
            unsigned i = (unsigned)y * LCD_WIDTH + (unsigned)x;
            uint8_t beside = expected[i - 1] != 0xFFFF || expected[i + 1] != 0xFFFF ||
                             expected[i - LCD_WIDTH] != 0xFFFF || expected[i + LCD_WIDTH] != 0xFFFF;
            uint8_t solid = expected[i - 1] == 0x07E0 || expected[i + 1] == 0x07E0 ||
                            expected[i - LCD_WIDTH] == 0x07E0 || expected[i + LCD_WIDTH] == 0x07E0;
            if (expected[i] == 0x07E0) assert(pixels[i] == 0x07E0);
            else if (!beside && expected[i] == 0xFFFF) assert(pixels[i] == 0xFFFF);
            else if (solid && expected[i] == 0xFFFF) {
                assert(field(pixels[i], 0) <= 4u && field(pixels[i], 1) <= 8u);
                ++dark;
            }
        }
    }
    assert(dark > 10u);
}

int main(void) {
    test_mixing();
    test_parts();
    test_shadow();
    test_round_rects();
    test_glyphs();
    test_collect();
    test_middle_dot();
    puts("GFX: rounded rectangles, every font glyph, clipping, parts of a picture and collect pass match reference pixels");
    return 0;
}
