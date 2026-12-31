// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// The 15 keys of the 2C23T, active low with pull-ups but F4, which is active high. Sampled by the SysTick interrupt, a state change
// needs three equal samples in a row, edges go into an 8-entry ring.

#include "at32.h"
#include "platform.h"

static const struct {
    uint32_t port;
    uint8_t pin, high;
} pins[BTN_COUNT] = {
    [BTN_UP] = {GPIOE, 6, 0},    [BTN_DOWN] = {GPIOA, 3, 0},  [BTN_LEFT] = {GPIOC, 15, 0},
    [BTN_RIGHT] = {GPIOE, 5, 0}, [BTN_OK] = {GPIOC, 13, 0},   [BTN_AUTO] = {GPIOB, 9, 0},
    [BTN_CH1] = {GPIOB, 8, 0},   [BTN_CH2] = {GPIOE, 2, 0},   [BTN_SAVE] = {GPIOE, 3, 0},
    [BTN_MOVE] = {GPIOB, 6, 0},  [BTN_MENU] = {GPIOE, 4, 0},  [BTN_F2] = {GPIOB, 7, 0},
    [BTN_F3] = {GPIOC, 14, 0},   [BTN_F4] = {GPIOE, 1, 1},    [BTN_POWER] = {GPIOD, PIN_POWER, 0},
};

static uint16_t s1, s2;
static volatile uint16_t stable;
static uint8_t ring[8];
static volatile uint8_t head, tail;

static uint32_t raw(void)
{
    uint32_t b = 0;
    for (unsigned i = 0; i < BTN_COUNT; i++) {
        if ((GPIO_IDT(pins[i].port) >> pins[i].pin & 1u) == pins[i].high)
            b |= 1u << i;
    }
    return b;
}

void buttons_init(void)
{
    for (unsigned i = 0; i < BTN_COUNT; i++) {
        pin_cfg(pins[i].port, pins[i].pin, PIN_IN_PU);
        if (pins[i].high)
            pin_low(pins[i].port, pins[i].pin);  // pull-down
        else
            pin_high(pins[i].port, pins[i].pin);  // pull-up
    }
    spin_cycles(plat_hz / 10000u);
    // the key that started the game may still be down: it is no press here
    s1 = s2 = stable = (uint16_t)raw();
}

// SysTick context
void buttons_sample(void)
{
    uint16_t s0 = (uint16_t)raw();
    uint16_t on = s0 & s1 & s2, off = (uint16_t)~(s0 | s1 | s2);
    uint16_t next = (uint16_t)((stable | on) & ~off);
    uint16_t diff = next ^ stable;
    s2 = s1;
    s1 = s0;
    stable = next;
    for (unsigned i = 0; diff; i++, diff >>= 1) {
        if (!(diff & 1u))
            continue;
        uint8_t h = head;
        if ((uint8_t)(h - tail) >= sizeof(ring))
            continue;
        ring[h & 7u] = (uint8_t)(i | ((next >> i) & 1u ? EV_PRESS : 0));
        __asm volatile("" ::: "memory");
        head = (uint8_t)(h + 1u);
    }
}

uint32_t plat_buttons(void) { return stable; }

int plat_event(void)
{
    uint8_t t = tail;
    if (t == head)
        return -1;
    __asm volatile("" ::: "memory");
    int ev = ring[t & 7u];
    tail = (uint8_t)(t + 1u);
    return ev;
}
