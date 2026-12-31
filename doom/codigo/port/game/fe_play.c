// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Play mode: the title loop and the game in real time, with input and sound.

#include "doomdef.h"
#include "doomstat.h"
#include "d_loop.h"
#include "d_main.h"
#include "g_game.h"
#include "i_video.h"
#include "m_menu.h"
#include "s_sound.h"

#include "dmc_fw.h"
#include "fe.h"
#include "ovl.h"
#include "r_strip.h"

void D_Display(void);
// D_DoomLoop in real time, with input and sound, from the title loop on. The first frame
// sends the whole screen.
static void fe_begin(void)
{
    res_cur_state = RS_PLAY;
    res_cur_demo = 0;
    dmc_render = 1;
    singletics = false;
    fe.exit_k = 0;
    M_Init();
    snd_volume(dmc_set.sound);
    showMessages = !dmc_set.msg_off;
    D_ResetTics();
    R_PaletteChanged();
    D_StartTitle();
}

void play(void)
{
    fe_begin();
    for (;;) {
        I_StartFrame();
        TryRunTics();
        S_UpdateSounds(players[consoleplayer].mo);
        D_Display();
    }
}
