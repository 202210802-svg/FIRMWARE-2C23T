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
    C_MUTED = RGB565(148, 163, 184),
    C_WARN = RGB565(244, 63, 94),
    C_CH1 = RGB565(247, 188, 64),
    C_CH2 = RGB565(64, 192, 224),
    C_DMM = RGB565(52, 211, 153),
    C_SCOPE = RGB565(56, 189, 248),
    C_GEN = RGB565(192, 132, 252),
    // Modern UI palette (multimeter, menu, settings, scope).
    D_BG = RGB565(11, 14, 19),
    D_CARD = RGB565(21, 26, 34),
    D_TRACK = RGB565(38, 45, 58),
    D_TEXT = RGB565(243, 245, 249),
    D_SUB = RGB565(199, 207, 219),
    D_MUTED = RGB565(138, 148, 166),
    // Unavailable labels and values, leading zeros: 4.0:1 on D_CARD, readable
    // yet clearly below D_MUTED (6.0:1). D_TRACK (1.26:1) is for surfaces only.
    D_DISABLED = RGB565(110, 122, 140),
    D_ACCENT = RGB565(90, 200, 250),
    D_ACCENT_TINT = RGB565(31, 58, 73),
    D_AMBER = RGB565(255, 181, 71),
    D_RED = RGB565(255, 92, 108),
    D_RED_TEXT = RGB565(255, 122, 134),
    D_RED_CARD = RGB565(58, 18, 25),
    D_RED_SUB = RGB565(255, 201, 207),
    D_GREEN = RGB565(52, 211, 153),
    D_GREEN_CARD = RGB565(16, 36, 28),
    D_GREEN_TINT = RGB565(27, 68, 52),
    D_GREEN_SUB = RGB565(185, 233, 211),
    D_GEN = RGB565(167, 139, 250),
    D_SCOPE = RGB565(52, 211, 153),
    D_PLOT = RGB565(14, 18, 25),
    D_PLOT_DOT = RGB565(52, 62, 78),
    D_PLOT_AXIS = RGB565(86, 100, 118),
    // Settings accent and the red tint of warnings.
    D_SETTINGS = RGB565(255, 181, 71),
    D_SETTINGS_TINT = RGB565(66, 48, 20),
    D_RED_TINT = RGB565(74, 24, 32),
    // The instrument look (ui_skin.c): a graphite body, dark glass panels set
    // into it and raised keys with a light along the top edge.
    S_BODY_HI = RGB565(48, 53, 60),
    S_BODY_LO = RGB565(28, 31, 36),
    S_GROOVE = RGB565(6, 8, 10),
    S_RIM = RGB565(58, 68, 80),
    S_GLASS_HI = RGB565(20, 28, 38),
    S_GLASS_LO = RGB565(9, 13, 18),
    S_SHELF_HI = RGB565(26, 33, 41),
    S_SHELF_LO = RGB565(18, 23, 30),
    S_KEY_RIM_HI = RGB565(92, 99, 109),
    S_KEY_RIM_LO = RGB565(42, 46, 52),
    S_KEY_HI = RGB565(60, 65, 73),
    S_KEY_LO = RGB565(34, 38, 44),
    S_TITLE = RGB565(160, 170, 182),
    S_LABEL = RGB565(148, 158, 171),
    S_TRIGGER = RGB565(248, 148, 44),
    S_OHM = RGB565(36, 232, 152),
    S_BLUE = RGB565(76, 196, 255),
    S_DIODE = RGB565(196, 150, 255),
    S_AMP = RGB565(255, 160, 72),
};

#endif
