// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Vector table and reset of the program the oscilloscope firmware loads at 0x20008000. That
// firmware (src/doom_launch.c of OpenScope-2C23T) checks the program, stops its own interrupts
// and DMA, sets MSP to the top of the stack at the bottom of SRAM and jumps to Reset_Handler,
// which sets SP again and paints the whole stack for the high-water mark.

#include <stdint.h>

#include "at32.h"
#include "platform.h"

#define STACK_PAINT 0x5AC3A55Cu  // also written literally in Reset_Handler

extern uint32_t __stack_bottom[], __stack_top[];
extern uint32_t __data_start[], __data_end[], __data_load[], __bss_start[], __bss_end[];
extern uint32_t __dyn_start[], __hi_start[], __hi_end[];

void Reset_Handler(void);
void Fault_Handler(void);
void SysTick_Handler(void);

#define VEC_COUNT 96  // 16 core vectors and 80 interrupts
extern const uintptr_t vectors[VEC_COUNT];

__attribute__((naked, noreturn)) void Reset_Handler(void)
{
    __asm volatile("cpsid i\n"
                   "ldr r0, =__stack_top\n"
                   "mov sp, r0\n"
                   "ldr r1, =__stack_bottom\n"
                   "ldr r2, =0x5AC3A55C\n"
                   "1: str r2, [r1], #4\n"
                   "cmp r1, r0\n"
                   "blo 1b\n"
                   "b reset_c\n");
}

__attribute__((used, noreturn)) void reset_c(void)
{
    SYST_CSR = 0;
    for (unsigned i = 0; i < 8; i++) {
        REG32(0xE000E180u + 4u * i) = 0xFFFFFFFFu;  // NVIC ICER
        REG32(0xE000E280u + 4u * i) = 0xFFFFFFFFu;  // NVIC ICPR
    }
    SCB_VTOR = (uint32_t)(uintptr_t)vectors;
    __asm volatile("dsb\nisb");
    for (uint32_t *s = __data_load, *d = __data_start; d < __data_end;)
        *d++ = *s++;
    for (uint32_t *p = __bss_start; p < __bss_end; p++)
        *p = 0;
    for (uint32_t *p = __dyn_start; p < (uint32_t *)(void *)__dyn_free; p++)
        *p = 0;
    for (uint32_t *p = __hi_start; p < __hi_end; p++)
        *p = 0;
    __asm volatile("cpsie i");
    app_main();
    plat_exit();
}

uint32_t plat_stack_used(void)
{
    const uint32_t *p = __stack_bottom;
    while (p < __stack_top && *p == STACK_PAINT)
        p++;
    return (uint32_t)((uintptr_t)__stack_top - (uintptr_t)p);
}

__attribute__((section(".vectors"), used, aligned(512))) const uintptr_t vectors[VEC_COUNT] = {
    [0] = (uintptr_t)__stack_top,
    [1] = (uintptr_t)Reset_Handler,
    [2 ... 14] = (uintptr_t)Fault_Handler,
    [15] = (uintptr_t)SysTick_Handler,
    [16 ... VEC_COUNT - 1] = (uintptr_t)Fault_Handler,
};
