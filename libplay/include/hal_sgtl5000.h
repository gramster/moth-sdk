/* SPDX-License-Identifier: MIT */
#ifndef LIBPLAY_HAL_SGTL5000_H
#define LIBPLAY_HAL_SGTL5000_H

#include <stdint.h>

/* Board-neutral SGTL5000 output setup over libplay's 16-bit I2C API. The
 * caller owns the digital I2S/SAI clock and any board control pin. */
typedef struct {
    uint8_t bus;
    uint8_t address;
    uint8_t prepared;
    uint16_t chip_id;
    uint16_t failed_register;
    int last_error;
} hal_sgtl5000_t;

typedef void (*hal_sgtl5000_delay_ms_fn)(uint32_t ms, void *context);
typedef void (*hal_sgtl5000_control_fn)(int high, void *context);

enum {
    HAL_SGTL5000_OK = 0,
    HAL_SGTL5000_INVALID = -1,
    HAL_SGTL5000_IO = -2,
    HAL_SGTL5000_BAD_ID = -3,
    HAL_SGTL5000_VERIFY = -4,
    HAL_SGTL5000_NOT_READY = -5,
};

void hal_sgtl5000_bind(hal_sgtl5000_t *codec, uint8_t bus, uint8_t address);
int hal_sgtl5000_read(hal_sgtl5000_t *codec, uint16_t reg, uint16_t *value);
int hal_sgtl5000_write(hal_sgtl5000_t *codec, uint16_t reg, uint16_t value);

/* Verify CHIP_ID before writing. Bring up the stock-derived output route
 * with headphone and line outputs muted. sclk_per_frame is 32 or 64. The
 * optional control callback is high at idle and low during programming. */
int hal_sgtl5000_prepare_muted(hal_sgtl5000_t *codec,
                                uint32_t sclk_per_frame,
                                hal_sgtl5000_delay_ms_fn delay_ms,
                                hal_sgtl5000_control_fn control,
                                void *context);

/* Explicit output control after prepare_muted. The supported attenuation
 * range follows the existing Play output diagnostic's guarded HP range. */
int hal_sgtl5000_enable_headphones(hal_sgtl5000_t *codec,
                                    uint8_t attenuation);
int hal_sgtl5000_mute_headphones(hal_sgtl5000_t *codec);

#endif
