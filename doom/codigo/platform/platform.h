// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// Platform interface of the FNIRSI 2C23T port (AT32F403A, Cortex-M4, 240 MHz, 224 KB SRAM),
// changed in December 2026 from that of the DMC-100. The program runs from SRAM.
//
// Rules:
// - Functions are for thread context unless noted. The only interrupt is SysTick, NOR
//   and LCD are polled.
// - The application provides app_main(). Startup calls it after .data/.bss init and
//   plat_power_off() runs if it ever returns.
// - Display, NOR and LCD pump interfaces are in lcd.h and nor.h.

#pragma once

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

void app_main(void);

// ---- Init and time ----

// Power latch, SysTick, DWT, buttons, buzzer, NOR (nor_init) and LCD (lcd_init with the
// build's default profile).
void plat_init(void);
// Milliseconds since plat_init, counted by the 1 kHz SysTick interrupt. I_GetTime() is
// ms / 1000 * 35 + ms % 1000 * 35 / 1000 (plat_ms() * 35 overflows after 34 hours).
uint32_t plat_ms(void);
void plat_delay_ms(uint32_t ms);
// Sleeps until the next interrupt (at most 1 ms, the SysTick period).
void plat_idle(void);
// DWT cycle counter (144 per microsecond). Reads 0 where the counter does not exist.
uint32_t plat_cycles(void);

// ---- Buttons ----
// Index of each key, by its name on the case.
enum {
    BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT, BTN_OK, BTN_AUTO, BTN_CH1, BTN_CH2, BTN_SAVE,
    BTN_MOVE, BTN_MENU, BTN_F2, BTN_F3, BTN_F4, BTN_POWER, BTN_COUNT
};
#define BTN_BIT(b) (1u << (b))

// Debounced state, bit BTN_BIT(b) set while button b is held. Sampled at 1 kHz, a change
// needs 3 equal samples.
uint32_t plat_buttons(void);
// Next debounced edge from an 8-entry ring, or -1 when empty. Bits 0-3 are the button
// index, EV_PRESS is set for a press and clear for a release. When the ring is full new
// edges are dropped, so callers that care can resync from plat_buttons().
#define EV_PRESS 0x80
#define EV_BTN 0x0F
int plat_event(void);

// ---- PC speaker ----
// One channel of DMX PC-speaker tone bytes (DP lump bodies without their 4-byte header),
// stepped at 140 Hz by the SysTick interrupt. Tone 0 is silence.

#define SND_MAX 192
enum { SND_OFF, SND_LOW, SND_HIGH };  // volume: off, 12.5 % duty, 50 % duty
void snd_volume(int vol);
// Copies up to SND_MAX tone bytes and starts them, replacing any sound that is playing.
void snd_play(const uint8_t *tones, uint32_t n);
void snd_stop(void);
bool snd_busy(void);
// Plain tone in Hz for alerts and tests (0 = off). Stops the stepper.
void snd_tone(uint32_t hz);
// Number of 140 Hz steps taken since boot (diagnostics).
uint32_t snd_steps(void);

// ---- Power ----

// Starts the oscilloscope firmware again.
__attribute__((noreturn)) void plat_exit(void);
// Backlight off, then drops the power latch (PB2). Still on after that (USB power): the next
// press of POWER starts the oscilloscope.
__attribute__((noreturn)) void plat_power_off(void);

// ---- Settings ----
// Nothing is stored on this board: its flash holds the oscilloscope's settings and
// calibration. settings_load always fails and settings_save does nothing.

#define SETTINGS_MAX 1012u
int settings_load(void *dst, uint32_t size, uint16_t version);
int settings_save(const void *src, uint32_t size, uint16_t version);

// ---- Faults and stack ----
// The stack is the bottom 2 KB of SRAM (0x20000000-0x200007FF, 1.5 KB in the DOOM firmware),
// painted at reset.
// CPU faults show a screen with PC, LR, CFSR, HFSR, BFAR, the stack high-water mark and the
// lines added by the fault hook. OK then starts the oscilloscope.

// I_Error: resets MSP and shows msg (up to 63 characters) on the fault screen.
__attribute__((noreturn)) void plat_panic(const char *msg);
// The fault on the screen, for the fault hook: exception number (0 for plat_panic), PC
// (0xFFFFFFFF when the exception frame was not in SRAM, 0 for plat_panic), LR, the fault
// status registers and the plat_panic message ("" for CPU faults).
struct plat_fault {
    uint32_t exc, pc, lr, cfsr, hfsr, bfar, mmfar;
    const char *msg;
};
void plat_fault_get(struct plat_fault *f);
// fn runs at the end of the fault screen and may call plat_fault_line() for each extra line,
// for example pool high-water marks. It runs on a fresh stack with interrupts masked.
void plat_fault_hook(void (*fn)(void));
void plat_fault_line(const char *label, uint32_t value);
// Deepest stack use since reset in bytes, from the painted stack.
uint32_t plat_stack_used(void);

// ---- RAM regions (platform/link/app.ld) ----
// 0x20000000 stack 2,048 B | fixed core (.data, .bss) 5,216 B (the DOOM firmware: 1,536 and
// 5,728 B, platform/link/regions.ld) | FRAME_BASE: frame region,
// caches and level arena up to 0x20008000, split at run time by the map's plan.
// Overlays link at FRAME_BASE and may use FRAME_MIN bytes.
// The plan sizes are defined once, in platform/link/regions.ld, and reach C as link-time
// symbols whose address is the value (target links only): PLAT_FRAME_MIN, PLAT_FRAME_MAX.

extern uint8_t __frame_min[], __frame_max[];
#define PLAT_FRAME_MIN ((uint32_t)(uintptr_t)__frame_min)  // plan D frame region
#define PLAT_FRAME_MAX ((uint32_t)(uintptr_t)__frame_max)  // plan A frame region
extern uint8_t __frame_start[];  // FRAME_BASE, 16 B aligned
extern uint8_t __dyn_free[];     // first byte after statically placed PLAT_DYN data
extern uint8_t __ram_end[];      // 0x20008000

// Behind the program (0x20008000 up): zeroed at reset, for what the 32 KB have no room for.
#define PLAT_HI __attribute__((section(".hiram"), aligned(4)))

// Places a static buffer at FRAME_BASE and up, for apps without a plan (test apps). These
// buffers are zeroed at reset like .bss.
#ifdef PLAT_HOST
#define PLAT_DYN __attribute__((aligned(4)))
#else
#define PLAT_DYN __attribute__((section(".dynram"), aligned(4)))
#endif

// ---- Formatting ----
// snprintf subset for status text: %s %c %d %i %u %x (%X, both upper case) with optional
// '-', '0' and width.
// Always NUL-terminates, returns the untruncated length.
int plat_fmt(char *out, int cap, const char *f, ...) __attribute__((format(printf, 3, 4)));
int plat_vfmt(char *out, int cap, const char *f, va_list ap) __attribute__((format(printf, 3, 0)));
