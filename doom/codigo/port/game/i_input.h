// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Keys of the 2C23T. It turns the platform's debounced key edges into vanilla keydown/keyup
// events (D_PostEvent) with the default key codes of m_controls.c (doomkeys.h), so the engine
// sees a keyboard. Changed in December 2026 from the chord resolver of the DMC-100's six
// buttons.
//
//   key          game               menu and prompts
//   UP DOWN      forward, backward  up, down
//   LEFT RIGHT   turn               less, more
//   OK           fire               select, yes
//   AUTO, F2-F4  use (doors), once per press
//   CH1, CH2     strafe left, right
//   SAVE         previous weapon
//   MOVE         next weapon
//   MENU         menu               back, no
// POWER is the platform's (held: off). Always-run sets key_speed to 256, which the engine
// treats as a held run key (g_game.c, key_speed >= NUMKEYS).
//
// A press is resolved once, with the context of that moment, and the key it sent goes up when
// that button is released. Taps (use, weapons, menu keys) go down for one tic. Every key is down in
// at least one built ticcmd. Next and previous weapon follow Chocolate Doom's G_NextWeapon and
// press the weapon's number key, so G_BuildTiccmd sends the same BT_CHANGE.
//
// Engine integration: I_StartTic() calls I_InputTic(). BuildNewTic (d_loop.c) calls
// I_StartTic and D_ProcessEvents on every NetUpdate, but builds no ticcmd while it is 5
// tics ahead, so I_InputTic only works when D_WillBuildTic() says a ticcmd follows and
// otherwise leaves the edges in the platform ring. d_loop.c must export
// boolean D_WillBuildTic(void), true when maketic - gametic < 5 (the condition of
// BuildNewTic). Code that waits for keys outside
// BuildNewTic calls II_Tic directly. 

#pragma once

#include <stdint.h>

// Context of a tic. I_InputTic derives it from the menu state.
enum { II_GAME, II_MENU, II_PROMPT };

void II_Configure(int always_run);
// One tic: drains plat_event(), resyncs with plat_buttons() after a full ring and posts
// the events. Call it once per ticcmd that will be built.
void II_Tic(int ctx);
// II_Tic with the context of the engine's menu (menuactive, messageToPrint,
// messageNeedsInput) when D_WillBuildTic(), else nothing.
void I_InputTic(void);
