// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Boot shell of DOOM.APP, the program the oscilloscope firmware of the 2C23T loads into SRAM.
//
// Boot: the platform, then the BOOT overlay finds and checks DOOM.DAT on the USB drive's file
// system (dmc_boot.c), then the engine starts in play mode (fe_play.c): the title loop, where a
// key opens the menu. Quit Game starts the oscilloscope again.

#include "doomdef.h"
#include "doomstat.h"
#include "d_loop.h"
#include "d_main.h"
#include "g_game.h"
#include "hu_stuff.h"
#include "i_video.h"
#include "p_setup.h"
#include "r_main.h"
#include "s_sound.h"
#include "st_stuff.h"
#include "v_video.h"

#include "dmc_fw.h"
#include "fetch.h"
#include "i_input.h"
#include "img.h"
#include "lcd.h"
#include "ovl.h"
#include "r_strip.h"
#include "s_pcspk.h"
#include "ui.h"

dmc_set_t dmc_set;

// ---- screens

void dmc_screen(const char *title)
{
    R_PumpIdle();
    ui_clear();
    ui_text_row(0, C_BLACK, C_YELLOW, title);
}

void dmc_wait_release(void)
{
    while (plat_buttons())
        plat_idle();
    while (plat_event() >= 0) {
    }
}

int dmc_wait_press(void)
{
    for (;;) {
        int ev = plat_event();
        if (ev >= 0 && (ev & EV_PRESS))
            return ev & EV_BTN;
        plat_idle();
    }
}

void app_main(void)
{
    plat_init();
    OVL_CALL(OVL_BOOT, BOOT_E_DATA, boot_data_fn);
    OVL_CALL(OVL_BOOT, BOOT_E_ENGINE, boot_fn);
    ovl_invalidate();
    R_Init();
    P_Init();
    R_ExecuteSetViewSize();
    play();
}
