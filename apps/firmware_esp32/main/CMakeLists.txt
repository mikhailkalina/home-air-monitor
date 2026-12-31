# SPDX-License-Identifier: Apache-2.0

get_filename_component(HAC_ROOT ${CMAKE_CURRENT_LIST_DIR}/../../.. ABSOLUTE)

# Tested on the host from this location, by a test of the file's own name in
# tests/unit/: all but the composition, the boot's two, the console, the access to
# a crash's dump and, of the bench, what drives the board.
idf_component_register(
    SRCS
        main.c
        # The task that steps the core (core/app/app_core.h), what it says in
        # the log, and what the diagnostics screen shows of the board.
        event_loop.c
        loop_log.c
        screen_facts.c
        # The boot: its report in the log, and the RTC once the bus is up.
        boot_report.c
        boot_clock.c
        i2c_scan.c
        wall_clock.c
        console.c
        # The network and the broker, from the console into the flash
        # (docs/adr/0065), and a password's line, which is not echoed.
        net_settings_writer.c
        secret_line.c
        # ... and from a phone (docs/adr/0066): the board's own network, the page on it
        # and what it brings back, and every name's address there. setup_names.c is
        # lwIP's, and the one of them that no test on the host compiles.
        setup_dns.c
        setup_names.c
        setup_request.c
        setup_server.c
        setup_session.c
        # The microSD card's task and the log's tee into it (docs/adr/0024).
        card_writer.c
        log_ring.c
        log_tee.c
        # Time from the network (docs/adr/0023's amendment): SNTP, and the RTC
        # measured and set from it in the event loop's steps.
        net_time.c
        rtc_sync.c
        # The battery's sleeps between two steps of the core (docs/adr/0053).
        battery_rest.c
        # Firmware from the card (docs/adr/0037): the update into the other
        # OTA slot, and the image's header. And over the network (docs/adr/0067).
        fw_update.c
        fw_image.c
        fw_fetch.c
        # The task watchdog over the event loop (docs/adr/0045), and what a panic
        # left in flash, onto the card (docs/adr/0063).
        hang_watch.c
        crash_dump.c
        crash_report.c
        measuring_since.c
        # The bench: what a board is measured with, each called only in an
        # image built for it -- the bring-up pattern
        # (CONFIG_HAC_EPD_TEST_PATTERN), the panel's calibration
        # (CONFIG_HAC_EPD_CALIBRATION, docs/adr/0008) and the power probe
        # (CONFIG_HAC_POWER_PROBE, docs/adr/0042). Compiled into every build
        # all the same: a mode that is never compiled rots unnoticed, and the
        # linker drops it from an image that does not call it.
        bench/epd_test_pattern.c
        bench/epd_calibration.c
        bench/duration_stats.c
        bench/power_probe.c
        bench/power_probe_plan.c
    INCLUDE_DIRS .
    REQUIRES hac_core hac_drivers hac_platform hac_contract esp_timer console heap log
             # net_time.c: esp_netif's SNTP, lwIP's esp_sntp.h, the IP event.
             esp_netif lwip esp_event
             # setup_server.c.
             esp_http_server
             # main.c's MQTT discovery: the image's version, from its app
             # description (phase 4g).
             esp_app_format
             # main.c: whether a PC is on the serial port's cable; console.c: a
             # password read from that port.
             esp_driver_usb_serial_jtag
             # fw_update.c: the OTA slots, the image's header, the partitions.
             app_update bootloader_support esp_partition
             # ... and the hash of what it writes; fw_fetch.c.
             mbedtls esp_http_client
             # crash_dump.c: what is in the dump.
             espcoredump
             # bench/power_probe.c: NVS for its run's end, the station's power save,
             # automatic light sleep, sleep and pad holds.
             nvs_flash esp_wifi esp_pm esp_hw_support esp_driver_gpio
)

include(${HAC_ROOT}/cmake/warnings_idf.cmake)
hac_apply_warnings_idf(${COMPONENT_LIB})
