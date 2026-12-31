#pragma once

#include <stdint.h>

#include "ui_fonts.h"

// Anti-aliased drawing on top of display.c. Like lcd_text(), every call takes
// the colour it is drawn over (bg) so edges can be blended without reading
// the framebuffer back. Soft edges of text and lines blend into the picture
// itself while one is being composed, so they sit cleanly on gradients; bg is
// only what they fall back to when drawing straight to the panel.

uint16_t gfx_blend(uint16_t fg, uint16_t bg, uint8_t alpha16);

uint16_t gfx_text_width(const lcd_font_t *font, const char *text);
// y is the top of the line box; returns the x just after the text.
int16_t gfx_text(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg);
void gfx_text_right(int16_t right, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg);
// Restrict text and rounded rectangles to columns x0..x1 (inclusive) until
// reset.
void gfx_clip(int16_t x0, int16_t x1);
void gfx_clip_reset(void);
void gfx_text_center(int16_t x, int16_t y, uint16_t w, const lcd_font_t *font, const char *text, uint16_t fg, uint16_t bg);

void gfx_round_rect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t r, uint16_t color, uint16_t bg);
// A line with round caps, `width` pixels wide, anti-aliased.
void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t width, uint16_t color, uint16_t bg);

// ---------------------------------------------------------------------------
// Composited effects: they mix into the picture being drawn, with an ordered
// dither that hides RGB565 steps. Alpha runs from 0 to 256.
// ---------------------------------------------------------------------------

// A rounded rectangle shaded from `top` to `bottom`.
void gfx_card(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t r, uint16_t top, uint16_t bottom);
// A veil of one colour whose alpha runs from a0 (top row) to a1 (bottom row).
void gfx_fade(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t color, uint16_t a0, uint16_t a1);
// A soft elliptical light, strongest in the middle.
void gfx_glow(int16_t cx, int16_t cy, uint16_t rx, uint16_t ry, uint16_t color, uint16_t alpha);
// One pixel, mixed.
void gfx_mix_pixel(int16_t x, int16_t y, uint16_t color, uint16_t alpha);
// A thin line of single mixed pixels.
void gfx_mix_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color, uint16_t alpha);
// Text with light spilling around the strokes.
int16_t gfx_text_glow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg);
// Text over a picture: a thin dark edge instead of a background keeps it legible.
int16_t gfx_text_shadow(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg);
// Capitals with one extra pixel between letters, whatever the case of `text`.
int16_t gfx_text_caps(int16_t x, int16_t y, const lcd_font_t *font, const char *text, uint16_t fg);
// The coverage (0..15) of a line of text as a w x h bitmap.
void gfx_text_mask(const lcd_font_t *font, const char *text, uint8_t *mask, uint16_t w, uint16_t h);
