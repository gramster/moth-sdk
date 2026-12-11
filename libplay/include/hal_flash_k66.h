#ifndef LIBPLAY_HAL_FLASH_K66_H
#define LIBPLAY_HAL_FLASH_K66_H

#if defined(LIBPLAY_BOARD_RT) || defined(LIBPLAY_BOARD_PLUS)
#error "hal_flash_k66.h is only for K66 Play"
#endif

#include <stdint.h>

/* MK66 Play application region. The bootloader above this window is untouched. */
#define HAL_FLASH_APP_WINDOW 0x000B1000u
#define HAL_FLASH_SECTOR_SIZE 0x00001000u

/* Replace the application from a complete, validated, word-aligned SDRAM
 * image. Runs in SRAM with interrupts and DMA stopped and always resets.
 * Only available on the K66 board; callers must validate vectors and the
 * flash configuration field before entry. */
__attribute__((noreturn))
void hal_flash_k66_replace_and_reboot(const uint32_t *src32);

#endif
