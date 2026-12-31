#pragma once

#include <stdint.h>

#include "dmm.h"

void ui_init(void);
void ui_handle_keys(uint32_t events);
void ui_tick(uint32_t elapsed_ms);
#if LEGACY_RING_TRIGGER && SCOPE_HW_CAPTURE
uint8_t ui_scope_idle(void);
#endif
void ui_scope_frequency_text(char out[12], uint8_t idx);
void ui_set_load_sample(uint32_t active_ticks, uint32_t idle_ticks);
void ui_dmm_measurement_updated(uint8_t changed);
void ui_note_runtime_settings(void);
uint8_t ui_consume_beep_preview(void);
uint8_t ui_auto_sleep_due(void);
uint8_t ui_diode_beep_enabled(void);
uint8_t ui_live_beep_enabled(void);
void ui_set_live_wire_detected(uint8_t detected);
void ui_set_dmm_mode(uint8_t mode);
void ui_dmm_send_usb_telemetry(void);
void ui_set_main_mode(uint8_t mode);
void ui_scope_set_running(uint8_t run);
void ui_scope_trigger_auto(void);
void ui_scope_step_timebase(int8_t dir);
void ui_scope_step_vdiv(uint8_t ch, int8_t dir);
void ui_request_screenshot(void);
// Even options clear a setting and odd ones set it.
typedef enum {
    UI_SCOPE_CHANNEL_OFF, UI_SCOPE_CHANNEL_ON,
    UI_SCOPE_CHANNEL_AC, UI_SCOPE_CHANNEL_DC,
    UI_SCOPE_CHANNEL_X1, UI_SCOPE_CHANNEL_X10,
} ui_scope_channel_t;
// The four modes keep the numbers they have in the settings.
typedef enum {
    UI_SCOPE_TRIGGER_AUTO, UI_SCOPE_TRIGGER_NORMAL, UI_SCOPE_TRIGGER_SINGLE, UI_SCOPE_TRIGGER_FREE,
    UI_SCOPE_TRIGGER_CH1, UI_SCOPE_TRIGGER_CH2,
    UI_SCOPE_TRIGGER_RISE, UI_SCOPE_TRIGGER_FALL,
} ui_scope_trigger_t;
typedef struct {
    uint8_t on, range, dc, x10;
    uint32_t code_10nv; // One ADC code at the probe tip, in units of 10 nV. Code 128 is 0 V.
} ui_scope_channel_state_t;
typedef struct {
    uint8_t timebase, running, trigger_mode, trigger_source, trigger_edge;
    int8_t h_pos; // -120 is the left edge of the screen, 120 the right one
    uint16_t frame, record_count, record_trigger;
    int32_t trigger_mv;
    uint32_t sample_ps; // 0 while rolling
    ui_scope_channel_state_t channel[2];
} ui_scope_state_t;
void ui_scope_set_timebase(uint8_t timebase);
void ui_scope_set_vdiv(uint8_t ch, uint8_t range);
void ui_scope_set_channel(uint8_t ch, ui_scope_channel_t option);
void ui_scope_set_trigger(ui_scope_trigger_t option);
void ui_scope_set_trigger_level(int32_t mv);
void ui_scope_set_h_pos(int32_t pos);
ui_scope_state_t ui_scope_state(void);
uint16_t ui_scope_record(uint8_t ch, uint16_t offset, uint8_t *out, uint16_t max);
void ui_inject_keys(uint32_t events);
void ui_gen_set_output(uint8_t run);
void ui_gen_set_frequency(uint32_t hz);
void ui_gen_set_wave(uint8_t wave);
void ui_gen_set_amplitude(uint8_t tenths_v);
void ui_gen_set_duty(uint8_t duty_percent);
uint8_t ui_gen_is_running(void);
uint32_t ui_gen_frequency(void);
uint8_t ui_gen_wave(void);
uint8_t ui_gen_amplitude(void);
uint8_t ui_gen_duty(void);
const char *ui_firmware_version(void);
