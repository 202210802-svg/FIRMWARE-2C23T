// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright(C) 2005-2014 Simon Howard
// Copyright (C) 2026 Artur Bieniek
//
// Keys of the 2C23T, see i_input.h.

#include "i_input.h"

#include "pad.h"
#include "platform.h"

#include "d_event.h"
#include "doomdef.h"
#include "doomkeys.h"
#include "doomstat.h"
#include "m_controls.h"
#include "m_menu.h"

// d_loop.c: a ticcmd is built after this I_StartTic
boolean D_WillBuildTic(void);

enum { NEXTW = 1, PREVW = 2 };  // no key codes of the engine

// Keys per context. In the game they are held, but for the menu key and the weapons.
static const uint8_t ctx_key[3][BTN_COUNT] = {
    [II_GAME] = {[BTN_UP] = KEY_UPARROW, [BTN_DOWN] = KEY_DOWNARROW, [BTN_LEFT] = KEY_LEFTARROW,
                 [BTN_RIGHT] = KEY_RIGHTARROW, [BTN_OK] = KEY_FIRE, [BTN_AUTO] = KEY_USE,
                 [BTN_F4] = KEY_USE, [BTN_CH1] = KEY_STRAFE_L, [BTN_CH2] = KEY_STRAFE_R,
                 [BTN_SAVE] = PREVW, [BTN_F2] = KEY_USE, [BTN_MOVE] = NEXTW, [BTN_F3] = KEY_USE,
                 [BTN_MENU] = KEY_ESCAPE},
    [II_MENU] = {[BTN_UP] = KEY_UPARROW, [BTN_DOWN] = KEY_DOWNARROW, [BTN_LEFT] = KEY_LEFTARROW,
                 [BTN_RIGHT] = KEY_RIGHTARROW, [BTN_OK] = KEY_ENTER, [BTN_MENU] = KEY_ESCAPE},
    [II_PROMPT] = {[BTN_OK] = 'y', [BTN_MENU] = 'n'},
};
// Chocolate Doom's weapon_order_table without the super shotgun
static const uint8_t weapon_order[8] = {wp_fist,     wp_chainsaw, wp_pistol, wp_shotgun,
                                        wp_chaingun, wp_missile,  wp_plasma, wp_bfg};

static uint16_t held;   // buttons treated as down
static uint16_t fresh;  // pressed during this tic
static uint16_t late;   // released in the tic of their press, handled at the next tic
// Key held down by each button, then keys tapped in this tic (up at the next), 0 none
static uint8_t own[BTN_COUNT + 8];

volatile pad_t dmc_pad;  // no game pad here, always 0

static void post(evtype_t type, int key)
{
    event_t ev = {.type = type, .data1 = key};
    D_PostEvent(&ev);
}

// Key up unless a held button or a tap still holds it
static void release_key(int k)
{
    for (unsigned i = 0; i < sizeof(own); i++)
        if (own[i] == k)
            return;
    post(ev_keyup, k);
}

static void tap(int k)
{
    post(ev_keydown, k);
    for (unsigned i = BTN_COUNT; i < sizeof(own); i++)
        if (!own[i]) {
            own[i] = (uint8_t)k;
            return;
        }
    post(ev_keyup, k);
}

// Number key of the next selectable weapon in direction dir, as G_NextWeapon
static int next_weapon(int dir)
{
    const player_t *p = &players[consoleplayer];
    int w = p->pendingweapon == wp_nochange ? p->readyweapon : p->pendingweapon;
    int i = 0;
    while (i < 7 && weapon_order[i] != w)
        i++;
    int start = i;
    do {
        i = (i + dir) & 7;
        w = weapon_order[i];
    } while (i != start &&
             !(p->weaponowned[w] &&
               !(w == wp_fist && p->weaponowned[wp_chainsaw] && !p->powers[pw_strength])));
    return '1' + (w == wp_chainsaw ? wp_fist : w);
}

static void edge(int b, int down, int ctx)
{
    unsigned bit = 1u << b;
    if (!down) {
        if (!(held & bit))
            return;
        if (fresh & bit) {  // keep it down for one tic
            late |= (uint16_t)bit;
            return;
        }
        held &= (uint16_t)~bit;
        int k = own[b];
        own[b] = 0;
        if (k)
            release_key(k);
        return;
    }
    if (held & bit) {  // repeated edge, or pressed again before a late release
        late &= (uint16_t)~bit;
        return;
    }
    held |= (uint16_t)bit;
    fresh |= (uint16_t)bit;
    int k = ctx_key[ctx][b];
    if (!k)
        return;
    if (k == NEXTW || k == PREVW) {
        if (gamestate == GS_LEVEL && !demoplayback)
            tap(next_weapon(k == NEXTW ? 1 : -1));
        return;
    }
    // Use acts on the press alone. As a tap it works on every press, even when another use
    // key is stuck down.
    if (ctx != II_GAME || k == KEY_ESCAPE || k == KEY_USE) {
        tap(k);
        return;
    }
    post(ev_keydown, k);
    own[b] = (uint8_t)k;
}

int II_PadAxis(int v, int max)
{
    int a = (v < 0 ? -v : v) - PAD_DEAD;
    if (a <= 0)
        return 0;
    if (a > PAD_SPAN)
        a = PAD_SPAN;
    a = (int)((unsigned)(max * a * (a + PAD_SPAN)) / (2u * PAD_SPAN * PAD_SPAN));
    return v < 0 ? -a : a;
}

// Edges of the buttons in mask to the state in now
static void sync(unsigned mask, uint32_t now, int ctx)
{
    for (int b = 0; b < BTN_COUNT; b++)
        if (mask >> b & 1)
            edge(b, now >> b & 1, ctx);
}

void II_Configure(int always_run) { key_speed = always_run ? 256 : KEY_RSHIFT; }

void II_Tic(int ctx)
{
    for (unsigned i = BTN_COUNT; i < sizeof(own); i++) {
        int k = own[i];
        own[i] = 0;
        if (k)
            release_key(k);
    }
    fresh = 0;
    unsigned l = late;
    late = 0;
    sync(l, 0, ctx);
    for (int ev; (ev = plat_event()) >= 0;)
        edge(ev & EV_BTN, ev & EV_PRESS, ctx);
    // Edges dropped by a full ring: follow the debounced state
    uint32_t now = plat_buttons();
    sync((held & ~late) ^ now, now, ctx);
}

void I_InputTic(void)
{
    if (D_WillBuildTic())
        II_Tic(messageToPrint ? (messageNeedsInput ? II_PROMPT : II_MENU)
                              : menuactive ? II_MENU : II_GAME);
}
