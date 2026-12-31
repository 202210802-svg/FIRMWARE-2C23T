#include "ui_skin.h"

#include "display.h"
#include "gfx.h"
#include "ui_palette.h"

void skin_body(void) {
    gfx_card(0, 0, LCD_WIDTH, LCD_HEIGHT, 0, S_BODY_HI, S_BODY_LO);
}

void skin_panel(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t r) {
    gfx_card((int16_t)(x - 1), (int16_t)(y - 1), (uint16_t)(w + 2u), (uint16_t)(h + 2u), (uint16_t)(r + 1u), S_GROOVE, S_BODY_LO);
    gfx_card(x, y, w, h, r, S_RIM, S_SHELF_HI);
    gfx_card((int16_t)(x + 1), (int16_t)(y + 1), (uint16_t)(w - 2u), (uint16_t)(h - 2u), (uint16_t)(r - 1u), S_GLASS_HI, S_GLASS_LO);
}

void skin_key(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t accent, uint8_t state) {
    enum { R = 5 };
    uint8_t glow = state == SKIN_KEY_GLOW;
    uint16_t rim_hi = glow ? gfx_blend(accent, S_KEY_RIM_HI, 10) : S_KEY_RIM_HI;
    uint16_t rim_lo = glow ? gfx_blend(accent, S_KEY_RIM_LO, 9) : S_KEY_RIM_LO;

    gfx_card((int16_t)(x - 1), (int16_t)(y - 1), (uint16_t)(w + 2u), (uint16_t)(h + 2u), R + 1, S_GROOVE, S_GROOVE);
    gfx_card(x, y, w, h, R, rim_hi, rim_lo);
    gfx_card((int16_t)(x + 1), (int16_t)(y + 1), (uint16_t)(w - 2u), (uint16_t)(h - 2u), R - 1, S_KEY_HI, S_KEY_LO);
    if (glow) {
        gfx_fade((int16_t)(x + 1), (int16_t)(y + 1), (uint16_t)(w - 2u), (uint16_t)(h - 2u), accent, 12, 30);
    }
    if (state != SKIN_KEY_DARK) {
        uint16_t lamp = (uint16_t)(w * 7u / 16u);
        int16_t lx = (int16_t)(x + (int16_t)(w - lamp) / 2);
        gfx_fade((int16_t)(lx - 4), (int16_t)(y + 1), (uint16_t)(lamp + 8u), 11, accent, 96, 0);
        gfx_card(lx, y, lamp, 3, 1, gfx_blend(D_TEXT, accent, 7), accent);
    }
}

void skin_rule(int16_t x, int16_t y, uint16_t w) {
    gfx_fade(x, y, w, 1, S_RIM, 176, 176);
    gfx_fade(x, (int16_t)(y - 1), w, 1, S_GROOVE, 128, 128);
}

void skin_bar(int16_t x, int16_t y, uint8_t count, uint8_t from, uint8_t to, uint16_t accent) {
    uint16_t w = (uint16_t)(count * SKIN_BAR_PITCH + 6u);
    gfx_card(x, y, w, SKIN_BAR_H, 3, S_RIM, S_KEY_LO);
    gfx_card((int16_t)(x + 1), (int16_t)(y + 1), (uint16_t)(w - 2u), SKIN_BAR_H - 2, 2, S_GROOVE, S_GLASS_LO);
    if (lcd_collecting()) {
        return;
    }
    if (to > from) {
        gfx_fade((int16_t)(x + 3 + from * SKIN_BAR_PITCH), (int16_t)(y + 1), (uint16_t)((to - from) * SKIN_BAR_PITCH),
                 SKIN_BAR_H - 2, accent, 40, 40);
    }
    for (uint8_t i = 0; i < count; ++i) {
        uint16_t color = S_KEY_LO;
        if (i >= from && i < to) {
            // From a deeper shade at zero to the full colour at the reading.
            uint8_t along = (uint8_t)((i - from) * 8u / (uint8_t)(to - from));
            color = gfx_blend(accent, S_GROOVE, (uint8_t)(9u + along));
            if (i + 4u > to) color = gfx_blend(D_TEXT, accent, 5);
        }
        lcd_rect((uint16_t)(x + 3 + i * SKIN_BAR_PITCH), (uint16_t)(y + 3), 2, SKIN_BAR_H - 6, color);
    }
}

uint8_t skin_resistor_bands(uint32_t value, uint8_t decimals, uint8_t exponent, uint8_t bands[4]) {
    int8_t power = (int8_t)(exponent - decimals);

    if (!value) {
        bands[0] = BAND_BLACK;
        return 1;
    }
    while (value >= 100u) {
        // One rounding only: keep three digits until the last step.
        value = value >= 1000u ? value / 10u : (value + 5u) / 10u;
        ++power;
    }
    while (value < 10u) {
        value *= 10u;
        --power;
    }
    bands[0] = (uint8_t)(value / 10u);
    bands[1] = (uint8_t)(value % 10u);
    if (power < -2) power = -2;
    if (power > 9) power = 9;
    bands[2] = power == -2 ? BAND_SILVER : power == -1 ? BAND_GOLD : (uint8_t)power;
    bands[3] = BAND_GOLD;
    return 4;
}

// ---------------------------------------------------------------------------
// Round bodies lying on their side, lit from above.
// ---------------------------------------------------------------------------

typedef struct { uint8_t r, g, b; } rgb_t;

enum { TONE_BODY = BAND_SILVER + 1, TONE_WIRE, TONE_BLACK, TONE_COPPER };
static const rgb_t tones[] = {
    {20, 20, 26}, {136, 60, 8}, {232, 14, 14}, {255, 116, 0}, {255, 216, 0}, {0, 172, 64},
    {0, 88, 255}, {156, 32, 232}, {136, 146, 158}, {255, 255, 255}, {236, 168, 8}, {198, 206, 218},
    {240, 188, 116}, {186, 198, 212}, {30, 38, 56}, {255, 128, 24},
};

// Light across a cylinder, top to bottom, 128 = the colour itself.
static const uint8_t shading[17] = {70, 100, 124, 146, 158, 154, 146, 138, 130, 121, 111, 100, 88, 76, 64, 52, 42};

// Colour of `tone` where the surface is at t/64 of the radius (-64..64).
static uint16_t lit_tone(rgb_t c, int16_t t) {
    uint16_t pos = (uint16_t)((t + 64) * 2); // 0..256 over 16 intervals
    uint8_t i = (uint8_t)(pos >> 4 > 15u ? 15u : pos >> 4);
    uint16_t frac = (uint16_t)(pos - i * 16u);
    uint16_t s = (uint16_t)((shading[i] * (16u - frac) + shading[i + 1u] * frac) >> 4);
    uint16_t r = (uint16_t)(c.r * s >> 7), g = (uint16_t)(c.g * s >> 7), b = (uint16_t)(c.b * s >> 7);
    if (t > -48 && t < -24) { // the highlight
        r = (uint16_t)(r + 26u);
        g = (uint16_t)(g + 26u);
        b = (uint16_t)(b + 26u);
    }
    if (r > 255u) r = 255;
    if (g > 255u) g = 255;
    if (b > 255u) b = 255;
    return RGB565(r, g, b);
}

// One column of a round body: radius in quarter pixels.
static void body_column(int16_t x, int16_t cy, uint8_t r4, uint8_t tone) {
    int16_t reach = (int16_t)(r4 / 4u + 1u);
    for (int16_t dy = (int16_t)-reach; dy <= reach; ++dy) {
        int16_t edge = (int16_t)(r4 + 2 - (dy < 0 ? -dy : dy) * 4); // quarters of the pixel inside
        int16_t t = (int16_t)(dy * 256 / (r4 ? r4 : 1));
        if (edge <= 0) continue;
        if (t < -64) t = -64;
        if (t > 64) t = 64;
        gfx_mix_pixel(x, (int16_t)(cy + dy), lit_tone(tones[tone], t), edge >= 4 ? 256u : (uint16_t)(edge * 64));
    }
}

static void wire(int16_t x0, int16_t x1, int16_t cy) {
    for (; x0 <= x1; ++x0) body_column(x0, cy, 6, TONE_WIRE);
}

// Collecting, or the component lies outside the part being drawn.
static uint8_t mark_component(int16_t x0, int16_t x1, int16_t cy, uint8_t r) {
    if (!lcd_collecting()) {
        int16_t y0 = (int16_t)(cy - r - 4), y1 = (int16_t)(cy + r + 10); // with its shadow
        return !lcd_window(&x0, &y0, &x1, &y1);
    }
    lcd_mark_dirty((uint16_t)x0, (uint16_t)(cy - r - 1), (uint16_t)(x1 - x0 + 1), (uint16_t)(2u * r + 3u));
    return 1;
}

// Body length that leaves both leads visible.
static int16_t body_length(int16_t x0, int16_t x1, int16_t longest) {
    int16_t w = (int16_t)(x1 - x0 - 15);
    return w > longest ? longest : w;
}

void skin_resistor(int16_t x0, int16_t x1, int16_t cy, const uint8_t *bands, uint8_t count) {
    // Width of the caps from the outer end inwards, in 1/16 of the full radius.
    static const uint8_t cap[] = {8, 11, 13, 14, 15, 16, 16, 16, 16, 16, 16, 16, 16, 15, 15, 14};
    enum { CAP = sizeof(cap), WAIST = 14, LONGEST = 96 };
    int16_t len = body_length(x0, x1, LONGEST);
    int16_t left = (int16_t)((x0 + x1 - len) / 2);
    uint8_t r4 = (uint8_t)(len >= 80 ? 56 : 46); // 14 or 11.5 px
    uint8_t band_w = (uint8_t)(len >= 80 ? 7 : 5);

    if (len < 40 || mark_component(x0, x1, cy, 15)) {
        return;
    }
    gfx_glow((int16_t)(left + len / 2), (int16_t)(cy + 16), (uint16_t)(len / 2), 6, S_GROOVE, 170);
    wire(x0, (int16_t)(left + 1), cy);
    wire((int16_t)(left + len - 2), x1, cy);
    for (int16_t i = 0; i < len; ++i) {
        // The first and last bands sit on the caps, the others on the waist.
        static const uint8_t place[4] = {26, 80, 122, 206}; // of 256
        int16_t near = i < len - 1 - i ? i : (int16_t)(len - 1 - i);
        uint8_t shape = near < CAP ? cap[near] : WAIST;
        uint8_t tone = TONE_BODY;
        for (uint8_t b = 0; b < count; ++b) {
            int16_t at = (int16_t)(count == 1u ? (len - band_w) / 2 : len * place[b] / 256);
            if (i >= at && i < at + band_w) tone = bands[b];
        }
        body_column((int16_t)(left + i), cy, (uint8_t)(r4 * shape / 16u), tone);
    }
}

void skin_diode(int16_t x0, int16_t x1, int16_t cy) {
    enum { LONGEST = 62, R4 = 46 };
    int16_t len = body_length(x0, x1, LONGEST);
    int16_t left = (int16_t)((x0 + x1 - len) / 2);

    if (len < 40 || mark_component(x0, x1, cy, 13)) {
        return;
    }
    gfx_glow((int16_t)(left + len / 2), (int16_t)(cy + 14), (uint16_t)(len / 2), 5, S_GROOVE, 170);
    wire(x0, left, cy);
    wire((int16_t)(left + len - 1), x1, cy);
    for (int16_t i = 0; i < len; ++i) {
        uint8_t near = (uint8_t)(i < len - 1 - i ? i : len - 1 - i);
        body_column((int16_t)(left + i), cy, (uint8_t)(near < 2u ? R4 - 8 + near * 4 : R4),
                    i >= len - 15 && i < len - 6 ? BAND_SILVER : TONE_BLACK);
    }
}

void skin_battery(int16_t x0, int16_t x1, int16_t cy) {
    enum { LONGEST = 84, R4 = 56, NUB = 5 };
    int16_t len = body_length(x0, x1, LONGEST);
    int16_t left = (int16_t)(x1 - len);

    if (len < 40 || mark_component(x0, x1, cy, 15)) {
        return;
    }
    gfx_glow((int16_t)(left + len / 2), (int16_t)(cy + 17), (uint16_t)(len / 2), 5, S_GROOVE, 170);
    for (int16_t i = 0; i < len; ++i) {
        uint8_t near = (uint8_t)(i < NUB ? 2 : i < len - 1 - i ? i - NUB : len - 1 - i);
        uint8_t r4 = (uint8_t)(i < NUB ? 20 : near < 2u ? R4 - 8 + near * 4 : R4);
        uint8_t tone = i < NUB || i == len - 1 ? BAND_SILVER : i < len / 3 ? TONE_COPPER : TONE_BLACK;
        body_column((int16_t)(left + i), cy, r4, tone);
    }
    // The poles.
    gfx_fade((int16_t)(left + len / 3 - 14), (int16_t)(cy - 1), 9, 2, D_TEXT, 230, 230);
    gfx_fade((int16_t)(left + len / 3 - 11), (int16_t)(cy - 4), 3, 8, D_TEXT, 230, 230);
    gfx_fade((int16_t)(left + len - 15), (int16_t)(cy - 4), 2, 9, D_TEXT, 200, 200);
}

// An electrolytic capacitor leaning to the left, its value printed along it.
// Every pixel is turned back into the can's own axes: v across, u along.
void skin_capacitor(int16_t cx, int16_t cy, const char *label) {
    enum { COS = 232, SIN = 108, R = 20, HALF = 25, OVAL = 7, REACH_X = 34, REACH_Y = 39, TEXT_W = 44, TEXT_H = 13 };
    static const rgb_t blue = {0, 76, 240}, silver = {204, 212, 222}, top = {186, 194, 204};
    uint8_t text[TEXT_W * TEXT_H];
    int16_t text_w = (int16_t)gfx_text_width(&font_small, label);

    if (lcd_collecting()) {
        lcd_mark_dirty((uint16_t)(cx - REACH_X), (uint16_t)(cy - REACH_Y), 2 * REACH_X + 8, 2 * REACH_Y + 8);
        return;
    }
    int16_t x0 = (int16_t)(cx - REACH_X), x1 = (int16_t)(cx + REACH_X + 8);
    int16_t y0 = (int16_t)(cy - REACH_Y), y1 = (int16_t)(cy + REACH_Y + 20);
    if (!lcd_window(&x0, &y0, &x1, &y1)) return;
    gfx_text_mask(&font_small, text_w <= TEXT_W ? label : "", text, TEXT_W, TEXT_H);
    // The leads leave the lower end along the axis.
    for (int8_t side = -1; side <= 1; side = (int8_t)(side + 2)) {
        int16_t x = (int16_t)(cx + (HALF * SIN + side * 9 * COS) / 256);
        int16_t y = (int16_t)(cy + (HALF * COS - side * 9 * SIN) / 256);
        gfx_line(x, y, (int16_t)(x + 13), (int16_t)(y + 27), 2, RGB565(168, 178, 190), S_GLASS_LO);
    }
    for (int16_t py = -REACH_Y; py <= REACH_Y; ++py) {
        for (int16_t px = -REACH_X; px <= REACH_X; ++px) {
            uint8_t inside = 0;
            for (uint8_t s = 0; s < 4u; ++s) { // 2 x 2 samples at quarter pixels
                int32_t sx = px * 4 + (s & 1u ? 1 : -1), sy = py * 4 + (s & 2u ? 1 : -1);
                int32_t v = (sx * COS - sy * SIN) / 256, u = (sx * SIN + sy * COS) / 256;
                int32_t end = (u < 0 ? -u : u) - HALF * 4;
                int32_t oval = end > 0 ? end * end * (R * R) / (OVAL * OVAL) : 0;
                inside = (uint8_t)(inside + (v * v + oval <= R * R * 16));
            }
            if (!inside) continue;
            int32_t v = px * COS - py * SIN, u = px * SIN + py * COS; // 1/256 px
            int16_t t = (int16_t)(v / (R * 4));
            int32_t du = u + HALF * 256, face = du / 32 * (du / 32) * (R * R) / (OVAL * OVAL) + v / 32 * (v / 32);
            uint16_t color;
            if (t < -64) t = -64;
            if (t > 64) t = 64;
            if (face < (R - 2) * (R - 2) * 64) {
                // The scored aluminium top.
                int32_t d1 = v + du * R / OVAL, d2 = v - du * R / OVAL;
                uint8_t score = (d1 > -300 && d1 < 300) || (d2 > -300 && d2 < 300);
                color = lit_tone(top, score ? 40 : (int16_t)(t / 3 - 16));
            } else {
                uint8_t stripe = t > -50 && t < -16;
                int16_t at = (int16_t)(u / 256 + HALF);
                uint8_t minus = stripe && t > -40 && t < -26 && (uint8_t)(at + 40) % 17u < 8u;
                color = lit_tone(stripe && !minus ? silver : blue, t);
                if (at >= 2 * HALF - 6 && at < 2 * HALF - 3) color = gfx_blend(S_GROOVE, color, 5); // the crimp
                int16_t tx = (int16_t)(u / 256 + text_w / 2 + 2), ty = (int16_t)((R * 200 - v) / 256);
                if (tx >= 0 && tx < TEXT_W && ty >= 0 && ty < TEXT_H) {
                    color = gfx_blend(RGB565(214, 226, 244), color, text[ty * TEXT_W + tx]);
                }
            }
            gfx_mix_pixel((int16_t)(cx + px), (int16_t)(cy + py), color, (uint16_t)(inside * 64u));
        }
    }
}

// ---------------------------------------------------------------------------
// Light behind the readings
// ---------------------------------------------------------------------------

void skin_curve_column(int16_t x, int16_t lo, int16_t hi, uint16_t color) {
    lcd_rect((uint16_t)x, (uint16_t)lo, 1, (uint16_t)(hi - lo + 1), color);
    gfx_mix_pixel(x, (int16_t)(lo - 1), color, 112);
    gfx_mix_pixel(x, (int16_t)(hi + 1), color, 112);
    gfx_mix_pixel(x, (int16_t)(lo - 2), color, 40);
    gfx_mix_pixel(x, (int16_t)(hi + 2), color, 40);
}

// sin over a 64-step turn, scaled to 127; Bhaskara's approximation.
static int16_t sine64(int32_t phase) {
    int32_t p = phase & 31;
    int32_t q = p * (32 - p);
    int32_t s = 127 * 4 * q / (1280 - q);
    return (int16_t)(phase & 32 ? -s : s);
}

void skin_sine(int16_t x0, int16_t x1, int16_t cy, uint8_t amp, uint16_t color) {
    int16_t prev = cy;
    if (lcd_collecting()) {
        lcd_mark_dirty((uint16_t)x0, (uint16_t)(cy - amp - 2), (uint16_t)(x1 - x0 + 1), (uint16_t)(2u * amp + 5u));
        return;
    }
    for (int16_t x = x0; x <= x1; ++x) {
        int16_t y = (int16_t)(cy - sine64((x - x0) * 3 / 2) * amp / 127);
        skin_curve_column(x, y < prev ? y : prev, y < prev ? prev : y, color);
        prev = y;
    }
}

void skin_charge_curve(int16_t x0, int16_t x1, int16_t y0, int16_t y1, uint16_t color) {
    int32_t w = x1 - x0;
    int16_t prev = y0;
    if (lcd_collecting()) {
        lcd_mark_dirty((uint16_t)x0, (uint16_t)(y1 - 2), (uint16_t)(w + 1), (uint16_t)(y0 - y1 + 5));
        return;
    }
    for (int16_t x = x0; x <= x1; ++x) {
        int32_t t = (x - x0) * 512 / w - 256; // flat under the number, then rising
        if (t < 0) t = 0;
        int16_t y = (int16_t)(y0 - (y0 - y1) * (t * t / 256 * (768 - 2 * t) / 256) / 256);
        skin_curve_column(x, y < prev ? y : prev, y < prev ? prev : y, color);
        prev = y;
    }
}

void skin_tracks(int16_t cx, int16_t cy, uint8_t reach, uint8_t rise, uint16_t color) {
    // From, over a corner, to a pad; in pixels from the component's middle.
    static const int8_t tracks[][6] = {
        {-30, -14, -30, -22, -44, -36}, {-8, -14, -8, -26, 2, -36}, {14, -14, 14, -24, 26, -36}, {30, -14, 38, -22, 46, -22},
        {-26, 14, -26, 20, -38, 32}, {2, 14, 2, 24, 2, 32}, {24, 14, 24, 20, 36, 32}, {34, 14, 42, 22, 48, 22},
    };
    for (uint8_t i = 0; i < sizeof(tracks) / sizeof(tracks[0]); ++i) {
        const int8_t *p = tracks[i];
        if (p[4] > reach || p[4] < -reach) continue;
        int16_t bend = (int16_t)(cy + (p[3] < -rise ? -rise : p[3])), pad = (int16_t)(cy + (p[5] < -rise ? -rise : p[5]));
        gfx_mix_line((int16_t)(cx + p[0]), (int16_t)(cy + p[1]), (int16_t)(cx + p[2]), bend, color, 88);
        gfx_mix_line((int16_t)(cx + p[2]), bend, (int16_t)(cx + p[4]), pad, color, 88);
        gfx_glow((int16_t)(cx + p[4]), pad, 4, 4, color, 230);
    }
}

void skin_direct(int16_t x0, int16_t x1, int16_t cy, uint16_t color) {
    enum { DASHES = 3, GAP = 7, THICK = 4 };
    int16_t dash = (int16_t)((x1 - x0 - (DASHES - 1) * GAP) / DASHES);
    uint16_t w = (uint16_t)(DASHES * dash + (DASHES - 1) * GAP);
    gfx_glow((int16_t)(x0 + w / 2), cy, (uint16_t)(w / 2u + 8u), 20, color, 70);
    gfx_card(x0, (int16_t)(cy - 8), w, THICK, 2, gfx_blend(D_TEXT, color, 5), color);
    for (uint8_t i = 0; i < DASHES; ++i) {
        gfx_card((int16_t)(x0 + i * (dash + GAP)), (int16_t)(cy + 4), (uint16_t)dash, THICK, 2,
                 gfx_blend(D_TEXT, color, 5), color);
    }
}

void skin_floor(int16_t x, uint16_t w, int16_t y0, int16_t y1, uint16_t color) {
    int16_t mid = (int16_t)(x + (int16_t)w / 2);
    for (int16_t y = y0, step = 3; y < y1; y = (int16_t)(y + step), step = (int16_t)(step + 2)) {
        gfx_mix_line(x, y, (int16_t)(x + (int16_t)w - 1), y, color, 30);
    }
    for (int16_t i = -4; i <= 4; ++i) {
        gfx_mix_line((int16_t)(mid + i * 21), y0, (int16_t)(mid + i * 34), y1, color, 26);
    }
}
