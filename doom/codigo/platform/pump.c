// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// LCD pump: indexed columns to RGB565 through pump_lut, written by the CPU in pump_submit().
// The file is built with -O2, everything but that loop is marked minsize.

#include "at32.h"
#include "lcd.h"
#include "platform.h"

uint16_t pump_lut[256];
volatile struct pump_stats pump_stats;

#define COLD __attribute__((minsize))

static uint8_t is_open, reps;
static uint16_t height;

COLD static void check_window(int x0, int x1, int y0, int y1)
{
    int h = y1 - y0 + 1;
    if (h <= 0 || h > 200 || h % 4 || x0 < 0 || x1 < x0 || x1 >= LCD_W || y0 < 0 || y1 >= LCD_H)
        plat_panic("pump: bad window");
}

COLD void pump_begin(int x0, int x1, int y0, int y1, int flags)
{
    check_window(x0, x1, y0, y1);
    height = (uint16_t)(y1 - y0 + 1);
    reps = (flags & PUMP_DOUBLE) ? 2 : 1;
    lcd_window(x0, y0, x1, y1);
    is_open = 1;
}

void pump_submit(const uint8_t *cols, int ncols)
{
    if (!is_open)
        return;
    const uint16_t *lut = pump_lut;
    for (; ncols > 0; ncols--, cols += height) {
        for (unsigned r = reps; r; r--) {
            const uint8_t *s = cols;
#pragma clang loop unroll(disable)
            for (unsigned i = height / 4u; i; i--, s += 4) {
                LCD_DATA = lut[s[0]];
                LCD_DATA = lut[s[1]];
                LCD_DATA = lut[s[2]];
                LCD_DATA = lut[s[3]];
            }
        }
    }
}

COLD void pump_sync(int max) { (void)max; }
COLD int pump_pending(void) { return 0; }
COLD void pump_end(void) { is_open = 0; }
COLD void pump_close(void) { is_open = 0; }
