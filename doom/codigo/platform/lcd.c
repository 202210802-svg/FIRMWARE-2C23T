// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// ST7789V on the external memory controller (16-bit bus), which the oscilloscope firmware set
// up together with the panel. Only the scan direction changes here: MADCTL 0x80 is the
// oscilloscope's 0xA0 without the row and column exchange, so that pixels run down a screen
// column. The oscilloscope sets the panel up again when it starts.

#include "at32.h"
#include "lcd.h"
#include "platform.h"

uint8_t lcd_ready;

static void cmd(uint8_t c, const uint8_t *d, unsigned n)
{
    LCD_CMD = c;
    while (n--)
        LCD_DATA = *d++;
}

void lcd_window(int x0, int y0, int x1, int y1)
{
    // Screen x is the panel row (RASET), screen y the panel column (CASET)
    uint8_t ca[4] = {(uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1};
    uint8_t ra[4] = {(uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1};
    cmd(0x2A, ca, 4);
    cmd(0x2B, ra, 4);
    cmd(0x2C, 0, 0);
}

void lcd_begin(int x0, int y0, int x1, int y1)
{
    pump_close();
    lcd_window(x0, y0, x1, y1);
}

void lcd_push(uint16_t c) { LCD_DATA = c; }

void lcd_push_n(const uint16_t *px, uint32_t n)
{
    while (n--)
        lcd_push(*px++);
}

void lcd_end(void) {}

void lcd_fill(int x0, int y0, int x1, int y1, uint16_t c)
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 >= LCD_W)
        x1 = LCD_W - 1;
    if (y1 >= LCD_H)
        y1 = LCD_H - 1;
    if (x1 < x0 || y1 < y0)
        return;
    lcd_begin(x0, y0, x1, y1);
    for (uint32_t n = (uint32_t)(x1 - x0 + 1) * (uint32_t)(y1 - y0 + 1); n; n--)
        lcd_push(c);
    lcd_end();
}

void lcd_init(int profile)
{
    static const uint8_t madctl = 0x80;
    (void)profile;
    pump_close();
    cmd(0x36, &madctl, 1);
    lcd_fill(0, 0, LCD_W - 1, LCD_H - 1, 0);
    lcd_ready = 1;
}

void lcd_recover(void)
{
    pump_close();
    lcd_init(0);
}
