# SPDX-License-Identifier: Apache-2.0
#
# platform/esp32_t5s3/: the adapters implementing the ports on this board.
#
# Sources are listed here, not in a shared cmake/ file: unlike core/ and the
# contract bodies, there is exactly one ESP32 platform, so there is no second
# build that could drift from this list.

get_filename_component(HAC_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../../.. ABSOLUTE)

idf_component_register(
    SRCS
        ${HAC_ROOT}/platform/esp32_t5s3/adp_clock.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_clock_pure.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_log.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_display_null.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_display.c
        ${HAC_ROOT}/platform/esp32_t5s3/epd_white_path.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_i2c.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_i2c_pure.c
        # The GT911 behind port_input: its interrupt and its task. The
        # driver and the port_input over it are hac_drivers' (ADR 0025).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_input.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_sd.c
        # The Wi-Fi station behind port_net, and its decisions, which the
        # host tests from this location (phase 4e, docs/adr/0032).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_net.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
        # The MQTT client behind port_telemetry, over esp-mqtt, and its
        # decisions, which the host tests from this location (phase 4g,
        # docs/adr/0033).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt.c
        ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
        # The network and the broker that are kept on the board (docs/adr/0065).
        ${HAC_ROOT}/platform/esp32_t5s3/net_settings.c
        ${HAC_ROOT}/platform/esp32_t5s3/board_power.c
        # Deep sleep and its wakes (docs/adr/0053): linked into the firmware alone.
        ${HAC_ROOT}/platform/esp32_t5s3/board_sleep.c
        # The RTC's INT on IO9, its falling edges stamped in an interrupt
        # (phase 4f, docs/adr/0023's amendment), and the GPIO ISR service it
        # shares with the touch adapter, installed once.
        ${HAC_ROOT}/platform/esp32_t5s3/board_rtc_int.c
        ${HAC_ROOT}/platform/esp32_t5s3/board_gpio_isr.c
        # The card as a USB disk: TinyUSB's mass storage over the card's
        # sectors, the USB PHY switched from USB-Serial-JTAG and back, its
        # decisions -- tested on the host from this location -- and the button
        # that asks for it (docs/adr/0036). Linked into the firmware, whose
        # card task calls it; the other apps leave it and TinyUSB to the linker.
        ${HAC_ROOT}/platform/esp32_t5s3/usb_disk.c
        ${HAC_ROOT}/platform/esp32_t5s3/usb_disk_pure.c
        ${HAC_ROOT}/platform/esp32_t5s3/board_button.c
        # The battery's divider on GPIO14 (docs/adr/0040). Linked into the
        # firmware, whose main.c and console read it.
        ${HAC_ROOT}/platform/esp32_t5s3/board_battery.c
        # port_power over G1 and that divider (docs/adr/0043).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_power.c
        ${HAC_ROOT}/platform/esp32_t5s3/board_markers.c
        # port_storage over NVS and RTC slow memory (docs/adr/0051).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_storage.c
        # port_flash over a data partition (docs/adr/0062).
        ${HAC_ROOT}/platform/esp32_t5s3/adp_flash.c
        # Whether the board's owner has signed a firmware (docs/adr/0067).
        ${HAC_ROOT}/platform/esp32_t5s3/image_signature.c
    INCLUDE_DIRS
        ${HAC_ROOT}/platform/esp32_t5s3
    PRIV_INCLUDE_DIRS
        # tusb_config.h, TinyUSB's configuration, for usb_disk.c's tusb.h.
        ${HAC_ROOT}/platform/esp32_t5s3/tinyusb
    REQUIRES
        hac_core
        hac_drivers
        epdiy
        esp_timer
        esp_driver_i2c
        esp_driver_gpio
        # The battery's divider (board_battery.c).
        esp_adc
        # The microSD card (adp_sd.c): ESP-IDF's FATFS, which links ChaN's
        # FatFs (THIRD_PARTY_NOTICES.md), the SD protocol and SD over SPI.
        fatfs
        sdmmc
        esp_driver_sdspi
        esp_driver_spi
        vfs
        # The Wi-Fi station (adp_net.c): the driver, lwIP behind esp_netif,
        # the default event loop, and NVS for the radio's calibration data and
        # adp_storage.c.
        esp_wifi
        esp_netif
        esp_event
        nvs_flash
        esp_partition
        # The MQTT client (adp_mqtt.c): esp-mqtt, bundled with ESP-IDF
        # (THIRD_PARTY_NOTICES.md).
        mqtt
        # The arithmetic of image_signature.c: mbed TLS, bundled with ESP-IDF too.
        mbedtls
        # The USB disk (usb_disk.c): TinyUSB, a managed component (MIT,
        # THIRD_PARTY_NOTICES.md, pinned in idf_component.yml), and ESP-IDF's
        # usb component for the PHY's switch between its two controllers.
        espressif__tinyusb
        usb
        esp_psram
        esp_hw_support
        esp_rom
        heap
        freertos
        log
)

include(${HAC_ROOT}/cmake/warnings_idf.cmake)
hac_apply_warnings_idf(${COMPONENT_LIB})

# TinyUSB includes its configuration by name, from the application: this
# project's, beside usb_disk.c (as esp_tinyusb, which is not used, would give
# its own). TinyUSB's sources are built with ESP-IDF's options, not this
# project's -Werror set: third-party code, as the vendored drivers are.
idf_component_get_property(hac_tinyusb_lib espressif__tinyusb COMPONENT_LIB)
target_include_directories(${hac_tinyusb_lib} PRIVATE ${HAC_ROOT}/platform/esp32_t5s3/tinyusb
                                                      ${HAC_ROOT}/platform/esp32_t5s3)
