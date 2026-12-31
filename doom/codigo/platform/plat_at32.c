// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Board support for the FNIRSI 2C23T (HW4.0). The oscilloscope firmware has set up the clock,
// the pins, the LCD bus and the backlight; this program only takes over what it needs, and
// hands the board back by starting that firmware again from its reset vector.

#include "at32.h"
#include "lcd.h"
#include "nor.h"
#include "platform.h"

uint32_t plat_hz = 240000000u;
static uint8_t dwt_ok;

uint32_t plat_cycles(void) { return dwt_ok ? DWT_CYCCNT : 0; }

// Busy wait in CPU cycles, usable with interrupts masked. Uses DWT when it counts, otherwise
// a loop of about 4 cycles per turn.
void spin_cycles(uint32_t n)
{
    if (dwt_ok) {
        uint32_t t0 = DWT_CYCCNT;
        while (DWT_CYCCNT - t0 < n) {
        }
        return;
    }
    for (volatile uint32_t i = n / 4u; i; i--) {
    }
}

void plat_idle(void) { __asm volatile("wfi"); }

void plat_delay_ms(uint32_t ms)
{
    uint32_t t0 = plat_ms();
    while (plat_ms() - t0 < ms)
        plat_idle();
}

static void dwt_init(void)
{
    SCB_DEMCR |= 1u << 24;  // TRCENA
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1u;
    uint32_t a = DWT_CYCCNT;
    for (volatile int i = 0; i < 64; i++) {
    }
    dwt_ok = DWT_CYCCNT != a;
}

// Core clock from the clock registers: 8 MHz crystal (src/clock_tree.h of OpenScope-2C23T)
static uint32_t core_hz(void)
{
    uint32_t cfg = CRM_CFG, src = (cfg >> 2) & 3u, hz = 8000000u;
    if (src == 2u) {
        uint32_t code = ((cfg >> 18) & 15u) | (((cfg >> 29) & 3u) << 4);
        uint32_t div = 2u;
        if (cfg & (1u << 16))
            div = cfg & (1u << 17) ? 2u + ((CRM_MISC3 >> 12) & 3u) : 1u;
        hz = hz * (code + (code >= 15u ? 1u : 2u)) / div;
    } else if (src == 0u && (CRM_MISC1 & (1u << 25)) && (CRM_MISC3 & (1u << 9))) {
        hz = 48000000u;
    }
    uint32_t ahb = (cfg >> 4) & 15u;
    if (ahb >= 8u)
        hz >>= ahb < 12u ? ahb - 7u : ahb - 6u;
    return hz;
}

static void quiet(void)
{
    __asm volatile("cpsid i");
    SYST_CSR = 0;
    SCB_ICSR = 1u << 25;  // no SysTick left pending
    snd_stop();
}

__attribute__((naked, noreturn)) static void enter(uint32_t sp, uint32_t pc)
{
    __asm volatile("movs r2, #0\n"
                   "msr control, r2\n"
                   "isb\n"
                   "msr msp, r0\n"
                   "dsb\n"
                   "isb\n"
                   "bx r1\n");
}

void plat_exit(void)
{
    quiet();
    backlight(0);
    nor_recover();
    pin_high(GPIOB, PIN_PWR_HOLD);
    SCB_VTOR = SCOPE_BASE;
    uint32_t sp = REG32(SCOPE_BASE), pc = REG32(SCOPE_BASE + 4u), exc;
    __asm volatile("mrs %0, ipsr" : "=r"(exc));
    if (!(exc & 0x1FFu))
        enter(sp, pc);
    // In an exception (POWER held, a fault): the oscilloscope must start in thread mode, so
    // leave through an exception return whose frame enters it
    if ((exc & 0x1FFu) == 3u)
        SCB_SHCSR = 0;  // a HardFault inside SysTick: that one is over too
    static uint32_t frame[8] __attribute__((aligned(8)));
    frame[0] = sp;
    frame[1] = pc;
    frame[6] = (uint32_t)(uintptr_t)enter & ~1u;
    frame[7] = 1u << 24;
    __asm volatile("msr msp, %0\n"
                   "dsb\n"
                   "isb\n"
                   "bx %1\n" ::"r"(frame), "r"(0xFFFFFFF9u) : "memory");
    __builtin_unreachable();
}

// The latch drops while POWER may still be held, and a held POWER key keeps the board powered.
// With USB power the board stays on after the release: the next press starts the oscilloscope.
void plat_power_off(void)
{
    quiet();
    backlight(0);
    pin_low(GPIOB, PIN_PWR_HOLD);
    for (int want = 0; want < 2; want++) {
        for (uint32_t n = 0; n < 50u;) {
            spin_cycles(plat_hz / 1000u);
            n = power_raw() == want ? n + 1u : 0u;
        }
    }
    plat_exit();
}

void plat_init(void)
{
    plat_hz = core_hz();
    pin_high(GPIOB, PIN_PWR_HOLD);
    CRM_APB2EN |= (1u << 2) | (1u << 3) | (1u << 4) | (1u << 5) | (1u << 6);  // GPIOA..E
    CRM_APB1EN |= (1u << 3) | (1u << 14);                                     // TMR5, SPI2
    dwt_init();
    snd_init();
    buttons_init();
    systick_init();
    nor_init();
    lcd_init(0);
}
