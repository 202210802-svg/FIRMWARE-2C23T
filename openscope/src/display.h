#pragma once

#include <stdint.h>

#define LCD_WIDTH  320u
#define LCD_HEIGHT 240u
#define RGB565(r, g, b) (uint16_t)((((r) & 0xF8u) << 8) | (((g) & 0xFCu) << 3) | (((b) & 0xF8u) >> 3))

typedef void (*lcd_render_fn_t)(void *ctx);

void lcd_init(void);
void lcd_display_on(void);
void lcd_render(lcd_render_fn_t render, void *ctx);
#if !HW_TARGET_HW40
void lcd_service_pending_rows(void);
#endif
void lcd_defer_panel(uint8_t defer);
void lcd_flush_pending(void);
// Inside a render pass: recompose and transfer only this inclusive rectangle.
void lcd_region(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, lcd_render_fn_t draw, void *ctx);
void lcd_fill(uint16_t color);
void lcd_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void lcd_frame(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void lcd_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color);
void lcd_text(uint16_t x, uint16_t y, const char *text, uint16_t fg, uint16_t bg, uint8_t scale);
void lcd_text_transparent(uint16_t x, uint16_t y, const char *text, uint16_t fg, uint8_t scale);
void lcd_text_center(uint16_t x, uint16_t y, uint16_t w, const char *text, uint16_t fg, uint16_t bg, uint8_t scale);
uint16_t lcd_text_width(const char *text, uint8_t scale);
const uint16_t *lcd_framebuffer(void);

// Low-level hooks for gfx.c: during the collect pass a primitive only marks
// its bounding box dirty; during the render pass it writes pixels.
uint8_t lcd_collecting(void);
void lcd_mark_dirty(uint16_t x, uint16_t y, uint16_t w, uint16_t h);
void lcd_pixel(int16_t x, int16_t y, uint16_t color);
// Row y of the picture being composed, cut to the part that is being drawn:
// narrows x0..x1 and returns the pixel at x0. Null when nothing is left, and
// outside a render pass.
uint16_t *lcd_span(int16_t y, int16_t *x0, int16_t *x1);
// The same for a rectangle: its next rows follow LCD_WIDTH pixels apart.
uint16_t *lcd_window(int16_t *x0, int16_t *y0, int16_t *x1, int16_t *y1);

// Four pixels side by side, moved as two words: only for columns that are
// multiples of four, which are word aligned in the framebuffer.
typedef struct { uint16_t c[4]; } __attribute__((aligned(4))) lcd_four_t;
// Columns x0..x1 from p on, each with the colour of its place in the pattern
// (column & 3).
void lcd_fill_pattern(uint16_t *p, int16_t x0, int16_t x1, const lcd_four_t *four);
