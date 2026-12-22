// SPDX-License-Identifier: Apache-2.0

#include "adp_power.h"

#include <stddef.h>
#include <string.h>

#include "board_config.h"
#include "driver/gpio.h"
#include "esp_err.h"

static power_source_t source(const port_power_t *self)
{
    const adp_power_t *p = (const adp_power_t *)self->impl;
    if (!BOARD_USB_SENSE_FITTED || !p->sense_ready) {
        return POWER_SOURCE_UNKNOWN;
    }
    return (gpio_get_level((gpio_num_t)BOARD_USB_SENSE_GPIO) != 0) ? POWER_SOURCE_USB
                                                                   : POWER_SOURCE_BATTERY;
}

static hal_status_t battery_mv(port_power_t *self, uint16_t *mv)
{
    adp_power_t *p = (adp_power_t *)self->impl;
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!p->adc_ready) {
        return HAL_ERR_NOT_READY;
    }
    if (!board_battery_burst(ADP_POWER_BURST_READS, 0u, &p->last)) {
        // Every read refused -- Wi-Fi held ADC2 -- or none calibrated.
        return (p->last.refused > 0u) ? HAL_ERR_BUSY : HAL_ERR_NOT_READY;
    }
    *mv = (uint16_t)((p->last.battery_mv > UINT16_MAX) ? UINT16_MAX : p->last.battery_mv);
    return HAL_OK;
}

hal_status_t adp_power_init(adp_power_t *p, const port_log_t *log)
{
    memset(p, 0, sizeof(*p));
    p->port.source = source;
    p->port.battery_mv = battery_mv;
    p->port.impl = p;

    esp_err_t sense = ESP_OK;
    if (BOARD_USB_SENSE_FITTED) {
        const gpio_config_t cfg = {
            .pin_bit_mask = 1ull << BOARD_USB_SENSE_GPIO,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,  // G1's 12 kOhm is the pull-down
            .intr_type = GPIO_INTR_DISABLE,
        };
        sense = gpio_config(&cfg);
        p->sense_ready = sense == ESP_OK;
    }
    const esp_err_t adc = board_battery_init();
    p->adc_ready = adc == ESP_OK && board_battery_ready();

    const log_field_t fields[] = {
        log_bool("usb_sense_fitted", BOARD_USB_SENSE_FITTED != 0),
        log_i64("sense_err", (int64_t)sense),
        log_i64("adc_err", (int64_t)adc),
        log_str("source", power_source_name(source(&p->port))),
    };
    port_log_write(log, (sense == ESP_OK && p->adc_ready) ? LOG_LEVEL_INFO : LOG_LEVEL_ERROR,
                   "adp_power", "power port ready", fields, sizeof(fields) / sizeof(fields[0]));
    return HAL_OK;
}

port_power_t *adp_power_port(adp_power_t *p)
{
    return &p->port;
}

const board_battery_burst_t *adp_power_last_burst(const adp_power_t *p)
{
    return &p->last;
}
