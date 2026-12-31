// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// The BOOT overlay (dmc_fw.h): the data on the NOR, before the engine starts. Every section
// and map CRC of DOOM.DAT is checked at each start, first with the NOR at the faster clock; if
// that fails, again at the clock the oscilloscope uses. Any problem is a screen in plain
// words, then the oscilloscope starts again. Nothing is written here.

#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_loop.h"
#include "hu_stuff.h"
#include "s_sound.h"
#include "st_stuff.h"
#include "v_video.h"

#include "dmc_fw.h"
#include "cache.h"
#include "fetch.h"
#include "i_input.h"
#include "img.h"
#include "lcd.h"
#include "nor.h"
#include "ovl.h"
#include "s_pcspk.h"
#include "ui.h"

static const char *const img_why[][2] = {
    // IMG_E_FS
    {"The USB drive's file system cannot", "be read."},
    // IMG_E_NODATA
    {"DOOM.DAT is missing on the USB drive.", ""},
    // IMG_E_FRAG
    {"DOOM.DAT is in too many pieces:", "delete it, then copy it again."},
    // IMG_E_HEADER
    {"DOOM.DAT and DOOM.APP do not belong", "together: copy both files again."},
    // IMG_E_CRC
    {"DOOM.DAT is damaged (checksum):", "delete it, then copy it again."},
    // IMG_E_DOOMX
    {"DOOM.DAT is not complete.", ""},
};

__attribute__((noreturn)) static void data_error(int e)
{
    dmc_screen("DOOM: the game data has a problem");
    for (int i = 0; i < 2; i++)
        ui_row(2 + i, C_WHITE, "%s", img_why[-e - 1][i]);
    ui_row(5, C_GREY, "(error %d, flash %x)", e, (unsigned)nor_jedec());
    ui_footer("Any key: back to the oscilloscope");
    dmc_wait_release();
    dmc_wait_press();
    plat_exit();
}

static void verify_progress(uint32_t done, uint32_t total)
{
    int w = (int)((done >> 10) * (LCD_W - 40) / ((total >> 10) + 1));
    lcd_fill(20, 120, 20 + w, 135, C_GREEN);
}

static void boot_data(void)
{
    memset(&dmc_set, 0, sizeof(dmc_set));
    dmc_set.sound = SND_LOW;
    dmc_set.always_run = 1;
    dmc_screen("DOOM for the FNIRSI 2C23T");
    ui_row(2, C_WHITE, "Checking the game data...");
    ui_row(5, C_ORANGE, "The oscilloscope is off while you play:");
    ui_row(6, C_ORANGE, "disconnect the probes.");
    // the notice of GPL 2 section 2(c)
    ui_row(19, C_GREY, "GPL 2.0+, NO WARRANTY.");
    ui_row(20, C_GREY, "github.com/ArturBieniek4/DMC100-Doom");
    int e = IMG_E_FS;
    img_verify_hook = verify_progress;
    for (int fast = 1; fast >= 0; fast--) {
        nor_speed(fast);
        e = img_init();
        if (e == IMG_OK)
            e = img_verify();
        if (e == IMG_OK)
            break;
    }
    img_verify_hook = NULL;
    if (e != IMG_OK)
        data_error(e);
}

// ---- the engine

static void boot_engine(void)
{
    // the record cache before the first level: behind the smallest frame region, where no
    // overlay reaches
    rc_place(DMC_FRAME_BASE + PLAT_FRAME_MIN);
    flat_place(NULL);
    flat_set_slots(0);
    V_Init();
    S_PcsInit(img_read, img.sect[DMC_SECT_SOUNDS].off, img.sect[DMC_SECT_SOUNDS].size);
    S_Init(sfxVolume * 8);
    D_CheckNetGame();
    HU_Init();
    ST_Init();
    II_Configure(dmc_set.always_run);
}

OVL_TABLE(BOOT, OVL_ENTRY(BOOT_E_DATA, boot_data_fn, boot_data),
          OVL_ENTRY(BOOT_E_ENGINE, boot_fn, boot_engine));
