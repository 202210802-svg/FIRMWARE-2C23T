ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08008000, LENGTH = 224K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x36078
}

SECTIONS
{
  .isr_vector ORIGIN(FLASH) :
  {
    KEEP(*(.isr_vector))
  } > FLASH

  .text :
  {
    *(.text.Reset_Handler)

    /* With 224 KiB of SRAM the AT32F403A reads only its first 128 KiB of flash
       without wait states; what lies beyond runs at 0.4 times the speed
       (Artery FAQ0069). So the code that runs for every picture, and the fonts
       it reads most, come first. What runs once at power-on, the generator page
       and the overlays (the [!...] below) can wait further up. */
    */display.o(.text.[!l]* .text.lcd_[!i]*)
    */gfx.o(.text* .rodata*)
    */scope_plot.o(.text* .rodata*)
    */scope_strip.o(.text* .rodata*)
    */ui_text.o(.text* .rodata*)
    */ui_status.o(.text* .rodata*)
    */ui_fonts.o(.rodata.font_small* .rodata.font_medium* .rodata.font_stat*)
    */fft.o(.text* .rodata*)
    */scope.o(.text* .rodata*)
    */scope_timebase.o(.text* .rodata*)
    */fpga.o(.text.[!f]* .text.fpga_[!i]*)
    */main.o(.text*)
    */ui.o(.text.ui_render* .text.ui_draw* .text.draw_s[!e]* .text.softkeys_* .text.skin_*)
    */ui.o(.text.scope_plot* .text.scope_trace* .text.scope_sample* .text.scope_scaled*)
    */ui.o(.text.scope_yt* .text.scope_damage* .text.scope_include* .text.roll_* .text.trace_*)
    */ui.o(.text.scope_strip* .text.scope_readout* .text.scope_refresh* .text.scope_format*)
    */ui.o(.text.scope_collect* .text.scope_compute* .text.scope_counts* .text.scope_edges*)
    */ui.o(.text.scope_measure* .text.scope_raw* .text.scope_channel* .text.scope_trigger*)
    */ui.o(.text.scope_prepare* .text.scope_publish* .text.scope_mv* .text.scope_vdiv*)
    */ui.o(.text.scope_pretty* .text.scope_large* .text.scope_gate* .text.scope_ring*)
    */ui.o(.text.compute_* .text.collect_* .text.format_[!g]* .text.ui_text*)
    /* The multimeter's drawing, where the image starts early enough for it. The
       Makefile leaves these lines out for the other boards. */
    */ui_skin.o(.text* .rodata*) /* HW4.0 */
    */ui.o(.text.draw_dmm*) /* HW4.0 */
    __fast_end = .;

    /* Writing the flash further up breaks what is fetched from there meanwhile
       (Artery ES0002, "Erasing NZW during code execution"). So the code that
       writes it and every interrupt handler, with what they call and read, stay
       in this part. tools/check_zero_wait.py checks the result. */
    */startup.o(.text* .rodata*)
    */settings.o(.text.settings_write* .text.settings_program_word* .text.settings_latest_slot* .text.settings_copy*)
    */settings.o(.rodata*)
    */fw_update.o(.text.fw_sector_commit* .text.fw_stage_program_and_verify*)
    */board.o(.text.*IRQHandler* .text.*irq_handler* .text.input_read_keys* .rodata*)
    */dmm.o(.text.*IRQHandler* .text.*irq_handler*)
    */w25q.o(.text.w25q_read* .text.spi2_transfer*)
    */usb_msc.o(.text.USB_LP_CAN1_RX0_IRQHandler* .text.cdc_pump_tx* .text.usb_reset_core* .text.pma_write*)
    */usb_msc.o(.text.msc_* .text.ep0_* .text.make_string_desc* .rodata.usb_* .rodata..L.str* .rodata.str*)
    */board.o(.text.board_wall_cycles* .text.board_cycle_counter_read* .text.board_millis* .text.board_idle_wait*)
    *(.text.gpio_config_mask*)
    __quiet_end = .;

    /* Constants lie across the border: no instruction may. */
    */ui_fonts.o(.rodata*)
    __slow_start = .;

    */ui.o(.text.ui_tick* .text.dmm_* .text.gen_wave_preview*)
    *(.text*)
    *(.rodata*)
  } > FLASH

  /DISCARD/ :
  {
    *(.ARM.exidx*)
    *(.ARM.extab*)
  }

  .data :
  {
    __data_load = LOADADDR(.data);
    __data_start = .;
    *(.data*)
    __data_end = .;
  } > RAM AT > FLASH

  .bss (NOLOAD) :
  {
    __bss_start = .;
    *(.bss*)
    *(COMMON)
    __bss_end = .;
  } > RAM

  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    *(.noinit*)
    . = ALIGN(4);
  } > RAM

  . = ALIGN(8);
  __stack_top = ORIGIN(RAM) + LENGTH(RAM);
}

ASSERT(__quiet_end <= 0x08020000, "drawing code and interrupts reach the slow part of the flash")
ASSERT(__slow_start >= 0x08020000, "code lies across the border of the fast part of the flash")
