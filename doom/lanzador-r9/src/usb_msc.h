#pragma once

#include <stdint.h>

typedef enum {
    BOOT_EXPORT_OK,
    BOOT_EXPORT_BUSY,
    BOOT_EXPORT_PROTECTED,
    BOOT_EXPORT_INVALID,
    BOOT_EXPORT_STORAGE_ERROR,
    BOOT_EXPORT_NO_SPACE,
    BOOT_EXPORT_VERIFY_ERROR,
} boot_export_result_t;

typedef void (*boot_export_progress_fn_t)(uint8_t percent);

void usb_msc_init(void);
void usb_msc_set_enabled(uint8_t enabled);
void usb_msc_poll(void);
uint8_t usb_msc_storage_begin(void);
void usb_msc_storage_end(void);
// Why a capture could not be saved. The screen used to show a bare error
// for every one of these, which left "the drive is full" -- the one the
// user can actually act on -- indistinguishable from a write failure.
typedef enum {
    SCREENSHOT_SAVE_OK,
    SCREENSHOT_SAVE_BUSY,        // the host is in the middle of a transfer
    SCREENSHOT_SAVE_NO_VOLUME,   // the FAT would not mount
    SCREENSHOT_SAVE_NO_SLOT,     // the root directory has no free entry
    SCREENSHOT_SAVE_FULL,        // no free cluster left on the drive
    SCREENSHOT_SAVE_ERROR,       // the write itself failed
} screenshot_save_t;

uint8_t usb_msc_store_screenshot(void);
screenshot_save_t usb_msc_save_screenshot(void);
// Where a file of the root directory lies in the flash chip, as pieces in file
// order. Read only.
typedef struct {
    uint32_t addr;
    uint32_t len;
} usb_file_run_t;
typedef enum {
    USB_FILE_OK,
    USB_FILE_BUSY,
    USB_FILE_MISSING,
    USB_FILE_PIECES, // more pieces than runs, or a damaged chain
} usb_file_map_t;
usb_file_map_t usb_msc_map_file(const uint8_t name[11], usb_file_run_t *runs, uint8_t max,
                                uint8_t *count, uint32_t *size);
uint8_t usb_msc_storage_free_kb(uint32_t *free_kb, uint32_t *total_kb);
boot_export_result_t usb_msc_export_bootloader(const char *version,
                                               boot_export_progress_fn_t progress);
void USB_LP_CAN1_RX0_IRQHandler(void);

// USB CDC Virtual COM Port additions
void usb_cdc_send_bytes(const uint8_t *data, uint16_t len);
void usb_cdc_send_dmm(const char *mode, const char *val, const char *unit, uint8_t valid);
uint8_t usb_cdc_is_configured(void);
typedef enum {
    USB_CDC_STREAM_BLOCKED,
    USB_CDC_STREAM_PROBE, // A short line can establish whether the host reads CDC.
    USB_CDC_STREAM_READY,
} usb_cdc_stream_t;
usb_cdc_stream_t usb_cdc_stream_state(void);
