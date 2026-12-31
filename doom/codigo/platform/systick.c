// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// 1 kHz SysTick interrupt: millisecond time, button sampling, the PC-speaker stepper, and
// POWER held for 1.5 s, which switches the board off whatever the game is doing.

#include "at32.h"
#include "platform.h"

static volatile uint32_t ms_now;
static uint16_t off_ms = 0xFFFFu;  // a POWER press from before the start does not count

uint32_t plat_ms(void) { return ms_now; }

void SysTick_Handler(void)
{
    ms_now++;
    buttons_sample();
    snd_tick();
    if (!power_raw())
        off_ms = 0;
    else if (off_ms < 1500u && ++off_ms == 1500u)
        plat_power_off();
    irq_end();
}

void systick_init(void)
{
    SYST_CSR = 0;
    SYST_RVR = plat_hz / 1000u - 1u;
    SYST_CVR = 0;
    SCB_SHPR3 = (SCB_SHPR3 & 0x00FFFFFFu) | (IRQ_PRIO << 24);
    SYST_CSR = 7u;  // processor clock, interrupt, enable
}
