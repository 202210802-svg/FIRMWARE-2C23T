#include "doom_launch.h"

#include "app_config.h"
#include "board.h"
#include "hw.h"
#include "usb_msc.h"
#include "w25q.h"

enum {
    MAX_RUNS = 24,
    CHUNK = 256,
    HEADER = sizeof(doom_app_header_t),
};

_Static_assert(sizeof(doom_app_header_t) == 32, "DOOM.APP header");

uint8_t doom_app_header_valid(const doom_app_header_t *h, uint32_t file_size) {
    if (h->magic0 != DOOM_APP_MAGIC0 || h->magic1 != DOOM_APP_MAGIC1 || h->format != DOOM_APP_FORMAT ||
        h->load != DOOM_APP_LOAD || h->size < 1024u || (h->size & 3u) ||
        h->size > DOOM_APP_LIMIT - DOOM_APP_LOAD || file_size != h->size + HEADER) {
        return 0;
    }
    return h->stack > 0x20000000u && h->stack <= DOOM_APP_LOAD && !(h->stack & 7u) &&
           (h->entry & 1u) && h->entry > h->load && h->entry < h->load + h->size;
}

static uint32_t crc_step(uint32_t crc, uint8_t byte) {
    crc ^= byte;
    for (uint8_t bit = 0; bit < 8u; ++bit) crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    return crc;
}

static doom_launch_t map_app(usb_file_run_t *runs, uint8_t *count, doom_app_header_t *header) {
    uint32_t size, data_size;
    usb_file_run_t data_run;
    uint8_t data_count;
    usb_file_map_t found = usb_msc_map_file((const uint8_t *)DOOM_APP_NAME, runs, MAX_RUNS, count, &size);
    if (found == USB_FILE_BUSY) return DOOM_LAUNCH_BUSY;
    if (found == USB_FILE_MISSING) return DOOM_LAUNCH_NO_APP;
    if (found != USB_FILE_OK || size < HEADER || runs[0].len < HEADER) return DOOM_LAUNCH_BAD_APP;
    // DOOM checks its data itself; here it is enough that the file is there.
    found = usb_msc_map_file((const uint8_t *)"DOOM    DAT", &data_run, 1, &data_count, &data_size);
    if (found == USB_FILE_BUSY) return DOOM_LAUNCH_BUSY;
    if (found == USB_FILE_MISSING || (found == USB_FILE_OK && !data_size)) return DOOM_LAUNCH_NO_DATA;

    if (!usb_msc_storage_begin()) return DOOM_LAUNCH_BUSY;
    uint8_t ok = w25q_read(runs[0].addr, (uint8_t *)header, HEADER) && doom_app_header_valid(header, size);
    uint32_t crc = UINT32_MAX, skip = HEADER;
    for (uint8_t r = 0; ok && r < *count; ++r) {
        uint8_t buf[CHUNK];
        for (uint32_t pos = skip; ok && pos < runs[r].len; pos += CHUNK) {
            uint32_t n = runs[r].len - pos;
            if (n > CHUNK) n = CHUNK;
            ok = w25q_read(runs[r].addr + pos, buf, (uint16_t)n);
            for (uint32_t i = 0; i < n; ++i) crc = crc_step(crc, buf[i]);
        }
        skip = 0;
    }
    usb_msc_storage_end();
    return ok && ~crc == header->crc ? DOOM_LAUNCH_OK : DOOM_LAUNCH_BAD_APP;
}

doom_launch_t doom_launch_check(void) {
    usb_file_run_t runs[MAX_RUNS];
    doom_app_header_t header;
    uint8_t count;
    return map_app(runs, &count, &header);
}

#if defined(__arm__)
static inline __attribute__((always_inline)) uint8_t raw_spi(uint8_t value) {
    while (!(SPI_STS(SPI2_BASE) & 2u)) {
    }
    SPI_DT(SPI2_BASE) = value;
    while (!(SPI_STS(SPI2_BASE) & 1u)) {
    }
    return (uint8_t)SPI_DT(SPI2_BASE);
}

// From here on nothing may use this firmware's variables: the copy overwrites
// them. Everything is in registers and on the stack, above DOOM_APP_LIMIT.
__attribute__((noinline, noreturn))
static void load_and_jump(const usb_file_run_t *runs, uint32_t count, const doom_app_header_t *header) {
    uint32_t stack = header->stack, entry = header->entry;
    uint8_t *start = (uint8_t *)(uintptr_t)header->load, *dst = start;
    uint32_t skip = HEADER, crc = UINT32_MAX;

    for (uint32_t r = 0; r < count; ++r) {
        uint32_t addr = runs[r].addr + skip, n = runs[r].len - skip;
        skip = 0;
        GPIO_BRR(GPIOB_BASE) = 1u << 12;
        (void)raw_spi(0x03u);
        (void)raw_spi((uint8_t)(addr >> 16));
        (void)raw_spi((uint8_t)(addr >> 8));
        (void)raw_spi((uint8_t)addr);
        while (n--) {
            uint8_t value = raw_spi(0xFFu);
            *dst++ = value;
            crc = crc_step(crc, value);
        }
        while (SPI_STS(SPI2_BASE) & 0x80u) {
        }
        GPIO_BSRR(GPIOB_BASE) = 1u << 12;
    }
    // A byte lost on the way: back into the oscilloscope instead of into DOOM.
    if (~crc != header->crc) {
        stack = REG32(APP_BASE_ADDR);
        entry = REG32(APP_BASE_ADDR + 4u);
    } else {
        REG32(SCB_VTOR) = header->load;
    }
    __asm__ volatile(
        "movs r2, #0\n"
        "msr control, r2\n" // main stack, no pending FPU state
        "isb\n"
        "msr msp, %0\n"
        "dsb\n"
        "isb\n"
        "bx %1\n"
        :
        : "r"(stack), "r"(entry)
        : "r2", "memory");
    __builtin_unreachable();
}

static void quiet_hardware(void) {
    __asm__ volatile("cpsid i" ::: "memory");
    REG32(SYST_CSR) = 0;
    for (uint32_t i = 0; i < 8u; ++i) {
        REG32(0xE000E180u + i * 4u) = UINT32_MAX; // disable
        REG32(0xE000E280u + i * 4u) = UINT32_MAX; // clear pending
    }
    // A DMA channel left running would write into the program.
    for (uint32_t ch = 0; ch < 7u; ++ch) {
        REG32(DMA1_BASE + 8u + ch * 20u) = 0;
        if (RCC_AHBENR & 2u) REG32(DMA2_BASE + 8u + ch * 20u) = 0;
    }
    EXTI_IMR = 0;
    __asm__ volatile("dsb\nisb" ::: "memory");
}
#endif

doom_launch_t doom_launch(void) {
    usb_file_run_t runs[MAX_RUNS];
    doom_app_header_t header;
    uint8_t count;
    doom_launch_t result = map_app(runs, &count, &header);
    if (result != DOOM_LAUNCH_OK) return result;
#if defined(__arm__)
    uint32_t sp;
    __asm__ volatile("mov %0, sp" : "=r"(sp));
    if (sp < DOOM_APP_LIMIT + 512u) return DOOM_LAUNCH_BAD_APP;
    board_buzzer_set(0);
    usb_msc_set_enabled(0); // the PC sees the drive go away
    quiet_hardware();
    load_and_jump(runs, count, &header);
#endif
    return DOOM_LAUNCH_OK;
}
