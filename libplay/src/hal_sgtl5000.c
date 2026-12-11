/* SPDX-License-Identifier: MIT */
/* Shared SGTL5000 control path for Play-family digital audio backends. */
#include "hal_sgtl5000.h"
#include "hal_i2c.h"

typedef struct { uint16_t reg, value; } reg_write_t;

/* Stock Play K66/RT/Play+ power sequence, followed by the Play+ muted
 * I2S-to-DAP-to-DAC route. Digital clocking is supplied by the caller. */
static const reg_write_t power_sequence[] = {
    {0x0030u, 0x4060u}, {0x0026u, 0x006cu},
    {0x0028u, 0x01f3u}, {0x002cu, 0x0f22u},
    {0x003cu, 0x4446u}, {0x0024u, 0x0137u},
    {0x0030u, 0x40ffu}, {0x0002u, 0x0073u},
};

static const reg_write_t route_sequence[] = {
    {0x000eu, 0x0000u}, {0x0010u, 0x3c3cu},
    {0x0022u, 0x7f7fu}, {0x000au, 0x0070u},
    {0x0100u, 0x0001u}, {0x0024u, 0x0136u},
};

void hal_sgtl5000_bind(hal_sgtl5000_t *codec, uint8_t bus, uint8_t address)
{
    if (!codec) return;
    codec->bus = bus;
    codec->address = address;
    codec->prepared = 0u;
    codec->chip_id = 0xffffu;
    codec->failed_register = 0u;
    codec->last_error = HAL_SGTL5000_OK;
}

int hal_sgtl5000_read(hal_sgtl5000_t *codec, uint16_t reg, uint16_t *value)
{
    if (!codec || !value) return HAL_SGTL5000_INVALID;
    if (hal_i2c_read_reg16(codec->bus, codec->address, reg, value) != 0) {
        codec->failed_register = reg;
        codec->last_error = HAL_SGTL5000_IO;
        return HAL_SGTL5000_IO;
    }
    return HAL_SGTL5000_OK;
}

int hal_sgtl5000_write(hal_sgtl5000_t *codec, uint16_t reg, uint16_t value)
{
    if (!codec) return HAL_SGTL5000_INVALID;
    if (hal_i2c_write_reg16(codec->bus, codec->address, reg, value) != 0) {
        codec->failed_register = reg;
        codec->last_error = HAL_SGTL5000_IO;
        return HAL_SGTL5000_IO;
    }
    return HAL_SGTL5000_OK;
}

static int write_sequence(hal_sgtl5000_t *codec,
                          const reg_write_t *sequence, unsigned count)
{
    for (unsigned i = 0u; i < count; ++i) {
        if (hal_sgtl5000_write(codec, sequence[i].reg,
                                sequence[i].value) != 0)
            return HAL_SGTL5000_IO;
    }
    return HAL_SGTL5000_OK;
}

int hal_sgtl5000_prepare_muted(hal_sgtl5000_t *codec,
                                uint32_t sclk_per_frame,
                                hal_sgtl5000_delay_ms_fn delay_ms,
                                hal_sgtl5000_control_fn control,
                                void *context)
{
    uint16_t value;
    int rc = HAL_SGTL5000_IO;
    if (!codec || !delay_ms ||
        (sclk_per_frame != 32u && sclk_per_frame != 64u))
        return HAL_SGTL5000_INVALID;
    codec->prepared = 0u;
    codec->last_error = HAL_SGTL5000_OK;
    codec->failed_register = 0u;
    if (control) control(1, context);
    if (hal_sgtl5000_read(codec, 0x0000u, &value) != 0) goto out;
    codec->chip_id = value;
    if ((value & 0xff00u) != 0xa000u) {
        codec->last_error = HAL_SGTL5000_BAD_ID;
        return HAL_SGTL5000_BAD_ID;
    }
    if (control) control(0, context);
    delay_ms(5u, context);
    if (write_sequence(codec, power_sequence,
                       sizeof power_sequence / sizeof power_sequence[0]) != 0)
        goto fail_muted;
    delay_ms(400u, context);
    if (hal_sgtl5000_write(codec, 0x002eu, 0x1d1du) != 0 ||
        hal_sgtl5000_write(codec, 0x0004u, 0x0004u) != 0 ||
        hal_sgtl5000_write(codec, 0x0006u,
            sclk_per_frame == 32u ? 0x0130u : 0x0030u) != 0)
        goto fail_muted;
    if (write_sequence(codec, route_sequence,
                       sizeof route_sequence / sizeof route_sequence[0]) != 0)
        goto fail_muted;
    if (hal_sgtl5000_read(codec, 0x0024u, &value) != 0) goto fail_muted;
    if ((value & 0x0030u) != 0x0030u) {
        codec->last_error = HAL_SGTL5000_VERIFY;
        codec->failed_register = 0x0024u;
        rc = HAL_SGTL5000_VERIFY;
        goto fail_muted;
    }
    codec->prepared = 1u;
    rc = HAL_SGTL5000_OK;
    goto out;

fail_muted:
    /* Best effort rollback; preserve the first failure for diagnostics. */
    if (rc != HAL_SGTL5000_VERIFY) rc = codec->last_error;
    (void)hal_i2c_write_reg16(codec->bus, codec->address, 0x0024u, 0x0137u);
    (void)hal_i2c_write_reg16(codec->bus, codec->address, 0x0022u, 0x7f7fu);
out:
    if (control) control(1, context);
    return rc;
}

int hal_sgtl5000_enable_headphones(hal_sgtl5000_t *codec,
                                    uint8_t attenuation)
{
    if (!codec || !codec->prepared) return HAL_SGTL5000_NOT_READY;
    if (attenuation < 0x18u || attenuation > 0x7fu)
        return HAL_SGTL5000_INVALID;
    uint16_t gain = (uint16_t)attenuation |
                    (uint16_t)((uint16_t)attenuation << 8u);
    if (hal_sgtl5000_write(codec, 0x0024u, 0x0136u) != 0 ||
        hal_sgtl5000_write(codec, 0x0022u, gain) != 0 ||
        hal_sgtl5000_write(codec, 0x0024u, 0x0126u) != 0) {
        (void)hal_i2c_write_reg16(codec->bus, codec->address,
                                    0x0024u, 0x0136u);
        return HAL_SGTL5000_IO;
    }
    return HAL_SGTL5000_OK;
}

int hal_sgtl5000_mute_headphones(hal_sgtl5000_t *codec)
{
    if (!codec || !codec->prepared) return HAL_SGTL5000_NOT_READY;
    if (hal_sgtl5000_write(codec, 0x0024u, 0x0136u) != 0 ||
        hal_sgtl5000_write(codec, 0x0022u, 0x7f7fu) != 0)
        return HAL_SGTL5000_IO;
    return HAL_SGTL5000_OK;
}
