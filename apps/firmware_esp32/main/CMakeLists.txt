# SPDX-License-Identifier: Apache-2.0

get_filename_component(HAC_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)

idf_component_register(
    SRCS
        main.c
        # The task that steps the core (core/app/app_core.h), what it says in
        # the log, and what the diagnostics screen shows of the board: all
        # three tested on the host from this location, event_loop.c over a
        # fake FreeRTOS (tests/unit/test_event_loop.c, test_loop_log.c,
        # test_screen_facts.c).
        event_loop.c
        loop_log.c
        screen_facts.c
        # The boot: its report in the log, and the RTC once the bus is up.
        boot_report.c
        boot_clock.c
        # Pure over port_i2c, and tested on the host from this location
        # (tests/unit/test_i2c_scan.c).
        i2c_scan.c
        # Pure over port_i2c and the PCF8563 driver, and tested on the host
        # from this location (tests/unit/test_wall_clock.c).
        wall_clock.c
        console.c
        # The microSD card's task and the log's tee into it (phase 3f,
        # docs/adr/0024). log_ring.c is pure, and tested on the host from
        # this location (tests/unit/test_log_ring.c).
        card_writer.c
        log_ring.c
        log_tee.c
        # Time from the network (phase 4f, docs/adr/0023's amendment): SNTP,
        # and the RTC measured and set from it in the event loop's steps.
        # Linked only into an image with a network: without one nothing calls
        # net_time_init() or net_time_step(). rtc_sync.c is pure, and tested
        # on the host from this location (tests/unit/test_rtc_sync.c).
        net_time.c
        rtc_sync.c
        # Firmware from the card (docs/adr/0037): the update into the other
        # OTA slot, and the image's header, which is pure and tested on the
        # host from this location (tests/unit/test_fw_image.c).
        fw_update.c
        fw_image.c
        # The task watchdog over the event loop (docs/adr/0045).
        hang_watch.c
        # The bench: what a board is measured with, each called only in an
        # image built for it -- the bring-up pattern
        # (CONFIG_HAC_EPD_TEST_PATTERN), the panel's calibration
        # (CONFIG_HAC_EPD_CALIBRATION, docs/adr/0008) and the power probe
        # (CONFIG_HAC_POWER_PROBE, docs/adr/0042). Compiled into every build
        # all the same: a mode that is never compiled rots unnoticed, and the
        # linker drops it from an image that does not call it.
        # duration_stats.c and power_probe_plan.c are pure, and tested on the
        # host from this location.
        bench/epd_test_pattern.c
        bench/epd_calibration.c
        bench/duration_stats.c
        bench/power_probe.c
        bench/power_probe_plan.c
    INCLUDE_DIRS .
    REQUIRES hac_core hac_drivers hac_platform hac_contract esp_timer console heap log
             # net_time.c: esp_netif's SNTP, lwIP's esp_sntp.h, the IP event.
             esp_netif lwip esp_event
             # main.c's MQTT discovery: the image's version, from its app
             # description (phase 4g).
             esp_app_format
             # fw_update.c: the OTA slots, the image's header, the partitions.
             app_update bootloader_support esp_partition
             # bench/power_probe.c: NVS for its run's end, the station's power save,
             # automatic light sleep, sleep and pad holds.
             nvs_flash esp_wifi esp_pm esp_hw_support esp_driver_gpio
)

include(${HAC_ROOT}/cmake/warnings_idf.cmake)
hac_apply_warnings_idf(${COMPONENT_LIB})
