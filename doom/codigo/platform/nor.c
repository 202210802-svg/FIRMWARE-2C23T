// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Artur Bieniek
//
// W25Q NOR on SPI2 (mode 0), CS on PB12, polled. See nor.h.

#include <stddef.h>

#include "at32.h"
#include "nor.h"
#include "platform.h"

void *memcpy(void *d, const void *s, size_t n);
// port/data/extents.c: n bytes at a are inside SAVE.DAT
int ext_writable(uint32_t a, uint32_t n);

#define WAIT_N 100000u
#define LINE 128u
#define WAYS 4u
#define SETS 120u
#define NONE 0xFFFFFFFFu

volatile struct nor_stats nor_stats;
static uint32_t jedec;

PLAT_HI static uint8_t lines[SETS * WAYS][LINE];
PLAT_HI static uint32_t tags[SETS][WAYS];  // line number, NONE when empty
PLAT_HI static uint32_t used[SETS][WAYS];  // when it was read last
static uint32_t now;

static inline void cs_lo(void) { GPIO_CLR(GPIOB) = 1u << PIN_NOR_CS; }

// Raises CS after the last bit and keeps it high for at least 50 ns
static void cs_hi(void)
{
    for (uint32_t n = WAIT_N; n && (SPI_STS(SPI2) & SPI_BF); n--) {
    }
    GPIO_SCR(GPIOB) = 1u << PIN_NOR_CS;
    spin_cycles(16);
}

static uint8_t xfer(uint8_t b)
{
    uint32_t n = WAIT_N;
    while (!(SPI_STS(SPI2) & SPI_TDBE) && n)
        n--;
    SPI_DT(SPI2) = b;
    while (!(SPI_STS(SPI2) & SPI_RDBF) && n)
        n--;
    if (!n)
        nor_stats.errors++;
    return (uint8_t)SPI_DT(SPI2);
}

static void cmd_addr(uint8_t cmd, uint32_t a)
{
    xfer(cmd);
    xfer((uint8_t)(a >> 16));
    xfer((uint8_t)(a >> 8));
    xfer((uint8_t)a);
}

// READ (0x03) as the oscilloscope does, good to 50 MHz. The next byte goes out while the one
// before it is on the bus, so the clock never stops; interrupts wait for the n <= LINE bytes,
// or a byte would be lost.
static void read_raw(uint32_t a, uint8_t *d, uint32_t n)
{
    uint32_t w = WAIT_N * 4u, m = irq_save();
    cs_lo();
    cmd_addr(0x03, a);
    SPI_DT(SPI2) = 0xFF;
    while (n--) {
        if (n) {
            while (!(SPI_STS(SPI2) & SPI_TDBE) && w)
                w--;
            SPI_DT(SPI2) = 0xFF;
        }
        while (!(SPI_STS(SPI2) & SPI_RDBF) && w)
            w--;
        *d++ = (uint8_t)SPI_DT(SPI2);
    }
    cs_hi();
    irq_restore(m);
    if (!w)
        nor_stats.errors++;
}

static void cache_drop(void)
{
    for (unsigned s = 0; s < SETS; s++)
        for (unsigned w = 0; w < WAYS; w++)
            tags[s][w] = NONE;
}

uint32_t nor_jedec(void) { return jedec; }

static const uint8_t *line_get(uint32_t no)
{
    unsigned s = no % SETS, old = 0;
    for (unsigned w = 0; w < WAYS; w++) {
        if (tags[s][w] == no) {
            used[s][w] = ++now;
            return lines[s * WAYS + w];
        }
        if (used[s][w] < used[s][old])
            old = w;
    }
    uint8_t *l = lines[s * WAYS + old];
    tags[s][old] = no;
    used[s][old] = ++now;
    read_raw(no * LINE, l, LINE);
    nor_stats.async_chunks++;
    return l;
}

void nor_read(uint32_t a, void *dst, uint32_t n)
{
    uint32_t c0 = DWT_CYCCNT;
    uint8_t *d = dst;
    nor_stats.sync++;
    nor_stats.bytes += n;
    while (n) {
        uint32_t in = a % LINE, k = LINE - in;
        if (k > n)
            k = n;
        memcpy(d, line_get(a / LINE) + in, k);
        a += k;
        d += k;
        n -= k;
    }
    nor_stats.wait += DWT_CYCCNT - c0;
}

int nor_read_async(uint32_t a, void *dst, uint32_t n, int prio)
{
    (void)prio;
    nor_read(a, dst, n);
    return 1;
}

int nor_col_start(uint32_t a, void *dst, uint32_t n)
{
    if (n - 1u >= 256u)
        return -1;
    nor_read(a, dst, n);
    return 0;
}

void nor_col_wait(void) {}
void nor_wait(int ticket) { (void)ticket; }
void nor_wait_all(void) {}

bool nor_done(int ticket)
{
    (void)ticket;
    return true;
}

uint8_t nor_status(uint8_t cmd)
{
    cs_lo();
    xfer(cmd);
    uint8_t s = xfer(0xFF);
    cs_hi();
    return s;
}

static int wait_ready(uint32_t ms)
{
    uint32_t t0 = plat_ms();
    while (nor_status(0x05) & 1u) {
        if (plat_ms() - t0 > ms)
            return -1;
    }
    return 0;
}

static int write_enable(void)
{
    cs_lo();
    xfer(0x06);
    cs_hi();
    return (nor_status(0x05) & 2u) ? 0 : -1;  // WEL
}

int nor_erase(uint32_t a, unsigned cmd)
{
    if (cmd != NOR_ERASE_4K || (a & 0xFFFu) || !ext_writable(a, 0x1000u) || write_enable())
        return -1;
    cs_lo();
    cmd_addr(0x20, a);
    cs_hi();
    int err = wait_ready(3000);
    cache_drop();
    return err;
}

int nor_program(uint32_t a, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    int err = 0;
    if (!ext_writable(a, n))
        return -1;
    while (n && !err) {
        uint32_t k = 256u - (a & 255u);
        if (k > n)
            k = n;
        err = write_enable();
        if (err)
            break;
        cs_lo();
        cmd_addr(0x02, a);
        for (uint32_t i = 0; i < k; i++)
            xfer(s[i]);
        cs_hi();
        err = wait_ready(10);
        a += k;
        s += k;
        n -= k;
    }
    cache_drop();
    return err;
}

void nor_recover(void) { cs_hi(); }

void nor_speed(int fast)
{
    uint32_t c = SPI_SWCSEN | SPI_SWCSIL | SPI_MSTEN | SPI_MDIV(fast ? 1 : 2);
    cs_hi();
    SPI_CTRL1(SPI2) = 0;
    SPI_CTRL2(SPI2) = 0;
    SPI_CTRL1(SPI2) = c;
    SPI_CTRL1(SPI2) = c | SPI_EN;
    (void)SPI_DT(SPI2);
    (void)SPI_STS(SPI2);
    cache_drop();
}

int nor_init(void)
{
    pin_high(GPIOB, PIN_NOR_CS);
    pin_cfg(GPIOB, PIN_NOR_CS, PIN_OUT_PP);
    pin_cfg(GPIOB, 13, PIN_AF_PP);
    pin_cfg(GPIOB, 14, PIN_IN);
    pin_cfg(GPIOB, 15, PIN_AF_PP);
    nor_speed(0);
    cs_lo();
    xfer(0xAB);  // release from power-down
    cs_hi();
    spin_cycles(plat_hz / 20000u);
    cs_lo();
    xfer(0x9F);
    uint32_t id = (uint32_t)xfer(0xFF) << 16;
    id |= (uint32_t)xfer(0xFF) << 8;
    id |= xfer(0xFF);
    cs_hi();
    if ((id & 0xFFu) < 0x14u || (id & 0xFFu) > 0x18u) {
        // a chip that gives its size only the way the oscilloscope asks for it
        cs_lo();
        cmd_addr(0x90, 0);
        id = (uint32_t)xfer(0xFF) << 16;
        id |= xfer(0xFF) + 1u;
        cs_hi();
    }
    jedec = id;
    return (id == 0 || id == 0xFFFFFFu) ? -1 : 0;
}
