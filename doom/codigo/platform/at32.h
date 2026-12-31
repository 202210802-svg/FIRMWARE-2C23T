// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// AT32F403A registers and board pins of the FNIRSI 2C23T (HW4.0) used by the platform layer.
// Internal to platform/. Changed in December 2026 from the AT32F415 of the DMC-100.

#pragma once

#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(uintptr_t)(a))
#define REG16(a) (*(volatile uint16_t *)(uintptr_t)(a))
#define REG8(a)  (*(volatile uint8_t *)(uintptr_t)(a))

// Clock and reset
#define CRM_CFG    REG32(0x40021004u)
#define CRM_AHBEN  REG32(0x40021014u)
#define CRM_APB2EN REG32(0x40021018u)
#define CRM_APB1EN REG32(0x4002101Cu)
#define CRM_MISC1  REG32(0x40021030u)
#define CRM_MISC3  REG32(0x40021054u)

// GPIO (F1 style CFGLR/CFGHR)
#define GPIOA 0x40010800u
#define GPIOB 0x40010C00u
#define GPIOC 0x40011000u
#define GPIOD 0x40011400u
#define GPIOE 0x40011800u
#define GPIO_IDT(p) REG32((p) + 0x08u)
#define GPIO_SCR(p) REG32((p) + 0x10u)
#define GPIO_CLR(p) REG32((p) + 0x14u)
#define PIN_OUT_PP 0x3u
#define PIN_AF_PP  0xBu
#define PIN_IN     0x4u
#define PIN_IN_PU  0x8u

// SPI2: the NOR
#define SPI2 0x40003800u
#define SPI_CTRL1(s) REG32((s) + 0x00u)
#define SPI_CTRL2(s) REG32((s) + 0x04u)
#define SPI_STS(s)   REG32((s) + 0x08u)
#define SPI_DT(s)    REG32((s) + 0x0Cu)
#define SPI_MSTEN  (1u << 2)
#define SPI_MDIV(n) ((uint32_t)(n) << 3)  // APB1 / 2^(n + 1)
#define SPI_EN     (1u << 6)
#define SPI_SWCSIL (1u << 8)
#define SPI_SWCSEN (1u << 9)
#define SPI_RDBF   (1u << 0)
#define SPI_TDBE   (1u << 1)
#define SPI_BF     (1u << 7)

// The LCD on the external memory controller, as the oscilloscope firmware set it up
#define LCD_CMD  REG16(0x6001FFFEu)
#define LCD_DATA REG16(0x60020000u)

// TMR5: channel 1 backlight, channel 2 buzzer
#define TMR5 0x40000C00u
#define TMR_CTRL1(t) REG32((t) + 0x00u)
#define TMR_SWEVT(t) REG32((t) + 0x14u)
#define TMR_CCTRL(t) REG32((t) + 0x20u)
#define TMR_DIV(t)   REG32((t) + 0x28u)
#define TMR_PR(t)    REG32((t) + 0x2Cu)
#define TMR_C1DT(t)  REG32((t) + 0x34u)
#define TMR_C2DT(t)  REG32((t) + 0x38u)

// Core
#define SYST_CSR   REG32(0xE000E010u)
#define SYST_RVR   REG32(0xE000E014u)
#define SYST_CVR   REG32(0xE000E018u)
#define SCB_ICSR   REG32(0xE000ED04u)
#define SCB_VTOR   REG32(0xE000ED08u)
#define SCB_SHPR3  REG32(0xE000ED20u)
#define SCB_SHCSR  REG32(0xE000ED24u)
#define SCB_CFSR   REG32(0xE000ED28u)
#define SCB_HFSR   REG32(0xE000ED2Cu)
#define SCB_MMFAR  REG32(0xE000ED34u)
#define SCB_BFAR   REG32(0xE000ED38u)
#define SCB_DEMCR  REG32(0xE000EDFCu)
#define DWT_CTRL   REG32(0xE0001000u)
#define DWT_CYCCNT REG32(0xE0001004u)
#define IRQ_PRIO   0x80u

// Board pins
#define PIN_PWR_HOLD 2   // PB2, high keeps the board powered
#define PIN_NOR_CS   12  // PB12
#define PIN_BUZZER   1   // PA1
#define PIN_POWER    3   // PD3, low = pressed

// The oscilloscope firmware (OpenScope), which started this program and gets control back
#define SCOPE_BASE 0x08007000u

static inline void pin_cfg(uint32_t port, unsigned pin, uint32_t cfg)
{
    uint32_t a = port + (pin < 8 ? 0x00u : 0x04u);
    unsigned sh = (pin & 7u) * 4u;
    REG32(a) = (REG32(a) & ~(0xFu << sh)) | (cfg << sh);
}

static inline void pin_high(uint32_t port, unsigned pin) { GPIO_SCR(port) = 1u << pin; }
static inline void pin_low(uint32_t port, unsigned pin) { GPIO_CLR(port) = 1u << pin; }
static inline int power_raw(void) { return !(GPIO_IDT(GPIOD) & (1u << PIN_POWER)); }

static inline uint32_t irq_save(void)
{
    uint32_t m;
    __asm volatile("mrs %0, primask\ncpsid i" : "=r"(m)::"memory");
    return m;
}

static inline void irq_restore(uint32_t m) { __asm volatile("msr primask, %0" ::"r"(m) : "memory"); }

// The last statement of an interrupt handler, for ARM erratum 838869
static inline void irq_end(void) { __asm volatile("dsb" ::: "memory"); }

// Internal hooks between platform files
extern uint32_t plat_hz;  // core clock
void buttons_init(void);
void buttons_sample(void);
void snd_init(void);
void snd_tick(void);
void backlight(int on);
void systick_init(void);
void spin_cycles(uint32_t n);
void lcd_window(int x0, int y0, int x1, int y1);  // leaves the data phase open
void pump_close(void);                            // closes an open pump window (no-op if none)
extern uint8_t lcd_ready;                         // set at the end of lcd_init
