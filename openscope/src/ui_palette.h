#ifndef UI_PALETTE_MODULE_H
#define UI_PALETTE_MODULE_H

#include "display.h"

// Colours of the user interface (RGB565). Constants rather than variables, so
// drawing code outside ui.c can share them without unused-variable warnings.
enum {
    // Legacy palette.
    C_BG = RGB565(2, 4, 8),
    C_TOP = RGB565(8, 14, 22),
    C_GRID = RGB565(26, 36, 48),
    C_TEXT = RGB565(250, 252, 255),
    C_MUTED = RGB565(146, 166, 198),
    C_WARN = RGB565(255, 40, 80),
    C_CH1 = RGB565(255, 200, 0),
    C_CH2 = RGB565(0, 216, 255),
    C_DMM = RGB565(0, 232, 140),
    C_SCOPE = RGB565(0, 190, 255),
    C_GEN = RGB565(188, 96, 255),
    // Modern UI palette (multimeter, menu, settings, scope).
    D_BG = RGB565(11, 14, 19),
    D_CARD = RGB565(21, 26, 34),
    D_TRACK = RGB565(38, 45, 58),
    D_TEXT = RGB565(243, 245, 249),
    D_SUB = RGB565(199, 207, 219),
    D_MUTED = RGB565(146, 166, 198),
    // Unavailable labels and values, leading zeros: 4.0:1 on D_CARD, readable
    // yet clearly below D_MUTED (6.0:1). D_TRACK (1.26:1) is for surfaces only.
    D_DISABLED = RGB565(110, 122, 140),
    D_ACCENT = RGB565(40, 200, 255),
    D_ACCENT_TINT = RGB565(0, 62, 92),
    D_AMBER = RGB565(255, 176, 0),
    D_RED = RGB565(255, 56, 76),
    D_RED_TEXT = RGB565(255, 104, 116),
    D_RED_CARD = RGB565(76, 8, 18),
    D_RED_SUB = RGB565(255, 201, 207),
    D_GREEN = RGB565(0, 240, 132),
    D_GREEN_CARD = RGB565(0, 48, 28),
    D_GREEN_TINT = RGB565(0, 88, 54),
    D_GREEN_SUB = RGB565(160, 255, 208),
    D_GEN = RGB565(180, 104, 255),
    D_SCOPE = RGB565(0, 240, 132),
    D_PLOT = RGB565(14, 18, 25),
    D_PLOT_DOT = RGB565(52, 62, 78),
    D_PLOT_AXIS = RGB565(86, 100, 118),
    // Settings accent and the red tint of warnings.
    D_SETTINGS = RGB565(255, 176, 0),
    D_SETTINGS_TINT = RGB565(92, 60, 0),
    D_RED_TINT = RGB565(104, 12, 28),
    // The instrument look (ui_skin.c): a blue-grey body, dark glass panels set
    // into it and raised keys with a light along the top edge.
    S_BODY_HI = RGB565(44, 56, 74),
    S_BODY_LO = RGB565(20, 27, 38),
    S_GROOVE = RGB565(6, 8, 10),
    S_RIM = RGB565(52, 74, 98),
    S_GLASS_HI = RGB565(10, 30, 54),
    S_GLASS_LO = RGB565(4, 12, 24),
    S_SHELF_HI = RGB565(18, 36, 58),
    S_SHELF_LO = RGB565(8, 21, 38),
    S_KEY_RIM_HI = RGB565(90, 108, 134),
    S_KEY_RIM_LO = RGB565(36, 46, 62),
    S_KEY_HI = RGB565(50, 64, 88),
    S_KEY_LO = RGB565(25, 34, 50),
    S_TITLE = RGB565(172, 194, 222),
    S_LABEL = RGB565(156, 176, 206),
    S_TRIGGER = RGB565(255, 140, 0),
    S_OHM = RGB565(0, 248, 140),
    S_BLUE = RGB565(24, 176, 255),
    S_DIODE = RGB565(190, 112, 255),
    S_AMP = RGB565(255, 144, 16),
};

#endif
