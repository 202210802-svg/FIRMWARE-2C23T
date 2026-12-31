#ifndef UI_SKIN_MODULE_H
#define UI_SKIN_MODULE_H

#include <stdint.h>

// The instrument look shared by every screen, and the component drawings of the
// multimeter. Everything is computed, no bitmaps; pure drawing, no state.

// The graphite body behind panels and keys.
void skin_body(void);
// A dark glass panel with a thin rim.
void skin_panel(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t r);
// A raised key: dark, with a lamp in the accent colour along its top edge, or
// with the lamp and a glowing rim. Text on it can take S_KEY_LO as background.
enum { SKIN_KEY_DARK, SKIN_KEY_LAMP, SKIN_KEY_GLOW };
void skin_key(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t accent, uint8_t state);
// A horizontal separator cut into a panel.
void skin_rule(int16_t x, int16_t y, uint16_t w);
// Segmented bar: segments from..to (exclusive) of `count` are lit.
void skin_bar(int16_t x, int16_t y, uint8_t count, uint8_t from, uint8_t to, uint16_t accent);
enum { SKIN_BAR_PITCH = 3, SKIN_BAR_H = 15 };

// Colour code of a resistance: two digits, multiplier and gold tolerance.
// `value` has `decimals` decimal places and is in ohms times 10^exponent.
// Zero ohms is a single black band. Returns the number of bands.
typedef enum {
    BAND_BLACK, BAND_BROWN, BAND_RED, BAND_ORANGE, BAND_YELLOW, BAND_GREEN,
    BAND_BLUE, BAND_VIOLET, BAND_GRAY, BAND_WHITE, BAND_GOLD, BAND_SILVER,
} skin_band_t;
uint8_t skin_resistor_bands(uint32_t value, uint8_t decimals, uint8_t exponent, uint8_t bands[4]);

// Components, drawn between x0 and x1 around the middle row cy.
void skin_resistor(int16_t x0, int16_t x1, int16_t cy, const uint8_t *bands, uint8_t count);
void skin_diode(int16_t x0, int16_t x1, int16_t cy);
void skin_battery(int16_t x0, int16_t x1, int16_t cy);
void skin_capacitor(int16_t cx, int16_t cy, const char *label);
// Glowing sine and charging curve behind a reading.
void skin_sine(int16_t x0, int16_t x1, int16_t cy, uint8_t amp, uint16_t color);
void skin_charge_curve(int16_t x0, int16_t x1, int16_t y0, int16_t y1, uint16_t color);
// The direct-current sign: a line over three dashes.
void skin_direct(int16_t x0, int16_t x1, int16_t cy, uint16_t color);
// Printed-circuit tracks spreading from a component at (cx, cy); at most
// `reach` to either side and `rise` above it.
void skin_tracks(int16_t cx, int16_t cy, uint8_t reach, uint8_t rise, uint16_t color);
// Faint floor grid between y0 and y1.
void skin_floor(int16_t x, uint16_t w, int16_t y0, int16_t y1, uint16_t color);

// One column of a curve: solid from lo to hi with soft ends.
void skin_curve_column(int16_t x, int16_t lo, int16_t hi, uint16_t color);

#endif
