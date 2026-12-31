# SPDX-License-Identifier: Apache-2.0

# Shared harness and fakes. The fake clock lives here rather than under
# platform/host/ because it is a test double, not an adapter that ships.
add_library(hac_test_support STATIC
    support/hac_test.c
    support/fake_clock.c
    support/fake_device.c
    support/empty_box.c
    support/pictures.c
)
target_include_directories(hac_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/support)
target_link_libraries(hac_test_support PUBLIC hac_core)  # for ports/ and core/ headers
hac_apply_warnings(hac_test_support)

# One test file is one executable and one CTest entry.
set(HAC_UNIT_TESTS
    test_hal_status
    test_fake_clock
    test_measurement
    test_air_quality
    test_civil_time
    test_firmware
    test_framebuffer
    test_gfx
    test_update_policy
    test_link_hold
    test_battery_gauge
    test_power_status
    test_power_policy
    test_duty_cycle
    test_look
    test_energy_model
    test_energy_meter
    test_power_profile
    test_persisted_state
    test_history
    test_history_log
    test_history_series
    test_tap
    test_screen_controller
    test_firmware_update_progress
    test_sensor_manager
    test_languages
    test_view_model
    test_graph_stretch
    test_graph_view
    test_diagnostics_view
    test_diagnostics_facts
    test_home_layouts
    test_home_icons
    test_screen_home_layout
    test_button
    test_menu_header
    test_screen_menu
    test_screen_look
    test_screen_sensors
    test_screen_history
    test_screen_languages
    test_card_status
    test_card_view
    test_screen_card
    test_network_view
    test_screen_network
    test_firmware_view
    test_screen_firmware
    test_qr_code
    test_setup_form
    test_screen_texts
    test_screen_diagnostics_layout
    test_adp_clock_virtual
    test_replay_source
    test_fault_inject
    test_epd_model
    test_epd_glass
    test_text_append
    test_utf8
    test_font
    test_json_writer
    test_mqtt_topics
    test_mqtt_payload
    test_ha_discovery
    test_firmware_offers
    test_publish_policy
)

foreach(test IN LISTS HAC_UNIT_TESTS)
    add_executable(${test} unit/${test}.c)
    target_link_libraries(${test} PRIVATE hac_core hac_test_support)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# The platform/host tests additionally need adp_clock_virtual and
# replay/fault_inject; test_replay_source also writes scratch CSV files
# under its own binary directory for the duration of one check.
target_link_libraries(test_adp_clock_virtual PRIVATE hac_platform_host)
target_link_libraries(test_power_status PRIVATE hac_platform_host)
target_link_libraries(test_look PRIVATE hac_platform_host)
target_link_libraries(test_screen_controller PRIVATE hac_platform_host)
target_link_libraries(test_history PRIVATE hac_platform_host)
target_link_libraries(test_history_log PRIVATE hac_platform_host)
target_link_libraries(test_energy_model PRIVATE hac_platform_host)
target_link_libraries(test_energy_meter PRIVATE hac_platform_host)
target_link_libraries(test_power_profile PRIVATE hac_platform_host)
target_compile_definitions(test_power_profile PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    HAC_SCENARIOS_DIR="${HAC_ROOT}/scenarios")
target_link_libraries(test_replay_source PRIVATE hac_platform_host)
target_link_libraries(test_fault_inject PRIVATE hac_platform_host)
target_link_libraries(test_epd_model PRIVATE hac_platform_host)
target_link_libraries(test_epd_glass PRIVATE hac_platform_host)

# The reporter (docs/adr/0030-telemetry-ports-and-the-reporter.md) on a fake
# clock against the broker model and the simulated network, the broker model's
# own behaviour past the port_telemetry contract, and the core's loop around the
# reporter and everything else (docs/adr/0047-app-core.md).
foreach(test IN ITEMS test_reporter test_telemetry_loopback test_app_core)
    add_executable(${test} unit/${test}.c)
    target_link_libraries(${test} PRIVATE hac_platform_host hac_test_support)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# Days of the device in seconds: the core's loop over the scenario files, held to
# bounds (docs/architecture.md 9.3).
add_executable(test_day scenario/test_day.c)
target_link_libraries(test_day PRIVATE hac_platform_host hac_test_support)
target_compile_definitions(test_day PRIVATE HAC_SCENARIOS_DIR="${HAC_ROOT}/scenarios")
hac_apply_warnings(test_day)
add_test(NAME test_day COMMAND test_day)

# The same loop on a battery, over the board's own sensor drivers and put into a deep
# sleep wherever it may be: test_deep_sleep holds it to the day of a device that keeps
# its RAM (docs/adr/0051-what-survives-a-deep-sleep.md), test_battery_day to what a day
# may cost and has to notice (docs/adr/0052-the-battery-policy.md).
foreach(test IN ITEMS test_deep_sleep test_battery_day)
    add_executable(${test} scenario/${test}.c support/battery_rig.c)
    target_link_libraries(${test} PRIVATE hac_drivers hac_platform_host hac_test_support)
    target_compile_definitions(${test} PRIVATE HAC_SCENARIOS_DIR="${HAC_ROOT}/scenarios")
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# The numbers on the simulator's and the slideshow's command lines, and both
# refusing one they cannot read (tests/cli/bad_numbers.cmake).
add_executable(test_host_args unit/test_host_args.c)
target_link_libraries(test_host_args PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_host_args)
add_test(NAME test_host_args COMMAND test_host_args)
add_test(NAME simulator_bad_numbers
    COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:simulator>
            "-DWHOLE=--duration" "-DPOSITIVE=--time-scale;--zoom"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/bad_numbers.cmake)
if(TARGET slideshow)
    add_test(NAME slideshow_bad_numbers
        COMMAND ${CMAKE_COMMAND} -DPROGRAM=$<TARGET_FILE:slideshow>
                "-DWHOLE=--duration;--interval-s" "-DPOSITIVE=--time-scale;--zoom"
                -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/bad_numbers.cmake)
endif()

# The simulator's scripted taps (--taps), from platform/host.
add_executable(test_adp_input_script unit/test_adp_input_script.c)
target_link_libraries(test_adp_input_script PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_adp_input_script)
add_test(NAME test_adp_input_script COMMAND test_adp_input_script)
target_link_libraries(test_sensor_manager PRIVATE hac_platform_host)
target_compile_definitions(test_sensor_manager PRIVATE HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(test_replay_source PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
    HAC_SCENARIOS_DIR="${HAC_ROOT}/scenarios"
)

# The one pure piece of the firmware's panel calibration mode, compiled from
# where the firmware compiles it.
add_executable(test_duration_stats
    unit/test_duration_stats.c
    ${HAC_ROOT}/apps/firmware_esp32/main/bench/duration_stats.c
)
target_include_directories(test_duration_stats PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main/bench)
target_link_libraries(test_duration_stats PRIVATE hac_test_support)
hac_apply_warnings(test_duration_stats)
add_test(NAME test_duration_stats COMMAND test_duration_stats)

# The debug log's ring between the logging tasks and the card's writer
# (docs/adr/0024), from where the firmware compiles it.
add_executable(test_log_ring
    unit/test_log_ring.c
    ${HAC_ROOT}/apps/firmware_esp32/main/log_ring.c
)
target_include_directories(test_log_ring PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_log_ring PRIVATE hac_test_support)
hac_apply_warnings(test_log_ring)
add_test(NAME test_log_ring COMMAND test_log_ring)

# A firmware file's header and whether the card's update installs it -- no
# version compared (docs/adr/0037-firmware-from-the-card.md).
add_executable(test_fw_image
    unit/test_fw_image.c
    ${HAC_ROOT}/apps/firmware_esp32/main/fw_image.c
)
target_include_directories(test_fw_image PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_fw_image PRIVATE hac_test_support)
hac_apply_warnings(test_fw_image)
add_test(NAME test_fw_image COMMAND test_fw_image)

# The board's event loop, the task around the core, over a fake FreeRTOS in
# virtual time: when it wakes, an update waiting for it, a loop that stands still
# (docs/adr/0045-a-hung-firmware-restarts.md).
find_package(Threads REQUIRED)
add_executable(test_event_loop
    unit/test_event_loop.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/event_loop.c
)
target_include_directories(test_event_loop PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
)
target_link_libraries(test_event_loop PRIVATE hac_test_support hac_platform_host Threads::Threads)
hac_apply_warnings(test_event_loop)
add_test(NAME test_event_loop COMMAND test_event_loop)
# A loop that wakes at every tick instead of sleeping has hours of them to get
# through: a failure here, not a wait for ctest's 25 minutes.
set_tests_properties(test_event_loop PROPERTIES TIMEOUT 60)

# What the board does with the time between that loop's steps on a battery
# (docs/adr/0053-deep-sleep-on-the-board.md).
add_executable(test_battery_rest
    unit/test_battery_rest.c
    ${HAC_ROOT}/apps/firmware_esp32/main/battery_rest.c
)
target_include_directories(test_battery_rest PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_battery_rest PRIVATE hac_test_support)
hac_apply_warnings(test_battery_rest)
add_test(NAME test_battery_rest COMMAND test_battery_rest)

# What that loop says in the log, through the board's port_log: the lines as the
# card holds them (docs/adr/0047-app-core.md).
add_executable(test_loop_log
    unit/test_loop_log.c
    support/fake_rtos/fake_esp_log.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/loop_log.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_log.c
)
target_include_directories(test_loop_log PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)
target_link_libraries(test_loop_log PRIVATE hac_platform_host)

# The hook that copies the log into that ring, and the board's port_log, under
# a stand-in for ESP-IDF's logging (support/fake_rtos/esp_log.h).
add_executable(test_log_tee
    unit/test_log_tee.c
    support/fake_rtos/fake_esp_log.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/log_ring.c
    ${HAC_ROOT}/apps/firmware_esp32/main/log_tee.c
)
target_include_directories(test_log_tee PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
)
add_executable(test_adp_log
    unit/test_adp_log.c
    support/fake_rtos/fake_esp_log.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_log.c
)
target_include_directories(test_adp_log PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/platform/esp32_t5s3
)

# The task that owns the card, over the same fake FreeRTOS and a card in
# memory: the recordings and the log on it, no card, one pulled out, ejected or
# lent to USB, the console's requests, and an update's restart.
add_executable(test_card_writer
    unit/test_card_writer.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/card_writer.c
    ${HAC_ROOT}/apps/firmware_esp32/main/log_ring.c
    ${HAC_ROOT}/platform/esp32_t5s3/usb_disk_pure.c
)
target_include_directories(test_card_writer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)

# The watch that restarts a firmware which stands still, over a stand-in for
# ESP-IDF's task watchdog (docs/adr/0045-a-hung-firmware-restarts.md).
add_executable(test_hang_watch
    unit/test_hang_watch.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/hang_watch.c
)
target_include_directories(test_hang_watch PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
)

# What a crash left in the flash, on its way to the card
# (docs/adr/0063-the-report-of-a-crash.md).
add_executable(test_crash_report
    unit/test_crash_report.c
    ${HAC_ROOT}/apps/firmware_esp32/main/crash_report.c
)
target_include_directories(test_crash_report PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)

# The network's settings on their way from the console into the flash, over a storage in
# memory (docs/adr/0065-the-networks-settings-on-the-device.md).
add_executable(test_net_settings_writer
    unit/test_net_settings_writer.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/net_settings_writer.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/net_settings.c
)
target_include_directories(test_net_settings_writer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)
target_link_libraries(test_net_settings_writer PRIVATE hac_platform_host)

# How long the SCD41 has been measuring, across the chip's resets.
add_executable(test_measuring_since
    unit/test_measuring_since.c
    ${HAC_ROOT}/apps/firmware_esp32/main/measuring_since.c
)
target_include_directories(test_measuring_since PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
)

# An update from the card and from any other source: real files in a directory,
# the flash in memory. Two calls of libc's are the test's to fail: a card's read
# and its delete.
add_executable(test_fw_update
    unit/test_fw_update.c
    support/fake_rtos/fake_rtos.c
    support/fake_rtos/fake_sha256.c
    ${HAC_ROOT}/apps/firmware_esp32/main/fw_image.c
    ${HAC_ROOT}/apps/firmware_esp32/main/fw_update.c
)
target_include_directories(test_fw_update PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
)
target_link_options(test_fw_update PRIVATE -Wl,--wrap=fread -Wl,--wrap=unlink)

# An update over the network, up to what installs it: the server, the signature's
# check and the installer are the test's (docs/adr/0067-firmware-over-the-network.md).
add_executable(test_fw_fetch
    unit/test_fw_fetch.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/fw_fetch.c
)
target_include_directories(test_fw_fetch PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)

# Time from the network: ESP-IDF's part played by the test, the RTC its model,
# the lines those of the board's port_log. The system time is the test's too:
# the PC's is neither read nor set.
add_executable(test_net_time
    unit/test_net_time.c
    support/fake_rtos/fake_esp_log.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/net_time.c
    ${HAC_ROOT}/apps/firmware_esp32/main/rtc_sync.c
    ${HAC_ROOT}/apps/firmware_esp32/main/wall_clock.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_log.c
)
target_include_directories(test_net_time PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)
target_compile_definitions(test_net_time PRIVATE _DEFAULT_SOURCE)  # settimeofday(), not C11's
target_link_libraries(test_net_time PRIVATE hac_drivers hac_platform_host)
target_link_options(test_net_time PRIVATE -Wl,--wrap=gettimeofday -Wl,--wrap=settimeofday)

# port_storage over the board's NVS, which the test plays.
add_executable(test_adp_storage
    unit/test_adp_storage.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_storage.c
)
target_include_directories(test_adp_storage PRIVATE
    ${HAC_ROOT}/ports
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/platform/esp32_t5s3
)

# The board's I2C bus under two callers: who waits for it, how long, and what one is
# told who waited in vain (docs/adr/0011-i2c-bus-adapter.md). The rest of adp_i2c.c is
# the port_i2c contract's, on the device.
add_executable(test_adp_i2c
    unit/test_adp_i2c.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_i2c.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_i2c_pure.c
)
target_include_directories(test_adp_i2c PRIVATE
    ${HAC_ROOT}/ports
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/platform/esp32_t5s3
)

foreach(test IN ITEMS
        test_adp_i2c test_loop_log test_log_tee test_adp_log test_card_writer test_hang_watch
        test_crash_report test_measuring_since test_fw_update test_fw_fetch test_net_time test_adp_storage
        test_net_settings_writer)
    target_link_libraries(${test} PRIVATE hac_test_support Threads::Threads)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
    set_tests_properties(${test} PROPERTIES TIMEOUT 60)
endforeach()

add_executable(test_power_probe_plan
    unit/test_power_probe_plan.c
    ${HAC_ROOT}/apps/firmware_esp32/main/bench/power_probe_plan.c
)
target_include_directories(test_power_probe_plan PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main/bench)
target_link_libraries(test_power_probe_plan PRIVATE hac_test_support)
hac_apply_warnings(test_power_probe_plan)
add_test(NAME test_power_probe_plan COMMAND test_power_probe_plan)

# The firmware's I2C bus scan, against the host's fake bus.
add_executable(test_i2c_scan
    unit/test_i2c_scan.c
    ${HAC_ROOT}/apps/firmware_esp32/main/i2c_scan.c
)
target_include_directories(test_i2c_scan PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_i2c_scan PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_i2c_scan)
add_test(NAME test_i2c_scan COMMAND test_i2c_scan)

# The firmware's wall clock -- which RTC readings set the system time, and
# time_set's write -- against the fake bus, from where the firmware compiles it.
add_executable(test_wall_clock
    unit/test_wall_clock.c
    ${HAC_ROOT}/apps/firmware_esp32/main/wall_clock.c
)
target_include_directories(test_wall_clock PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_wall_clock PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_wall_clock)
add_test(NAME test_wall_clock COMMAND test_wall_clock)

# The board's own devices in the diagnostics screen's words.
add_executable(test_screen_facts
    unit/test_screen_facts.c
    ${HAC_ROOT}/apps/firmware_esp32/main/screen_facts.c
    ${HAC_ROOT}/apps/firmware_esp32/main/wall_clock.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
)
target_include_directories(test_screen_facts PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos
    ${HAC_ROOT}/apps/firmware_esp32/main
    ${HAC_ROOT}/platform/esp32_t5s3
)
target_link_libraries(test_screen_facts PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_screen_facts)
add_test(NAME test_screen_facts COMMAND test_screen_facts)

# Phase 4f's RTC against the network's time: the measurement by the RTC's
# alarm, the aligned write and the drift, in the steps the event loop takes,
# against the PCF8563 model and its INT, from where the firmware compiles it.
add_executable(test_rtc_sync
    unit/test_rtc_sync.c
    ${HAC_ROOT}/apps/firmware_esp32/main/rtc_sync.c
    ${HAC_ROOT}/apps/firmware_esp32/main/wall_clock.c
)
target_include_directories(test_rtc_sync PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_rtc_sync PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_rtc_sync)
add_test(NAME test_rtc_sync COMMAND test_rtc_sync)

# The SCD41 command-level model against the datasheet, and the SCD4x driver --
# Sensirion's code behind sensor_source_t -- against the model, over the fake
# bus (docs/adr/0015-scd4x-driver.md).
add_executable(test_scd41_model unit/test_scd41_model.c)
target_link_libraries(test_scd41_model PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_scd41_model)
add_test(NAME test_scd41_model COMMAND test_scd41_model)

add_executable(test_scd4x_source unit/test_scd4x_source.c)
target_link_libraries(test_scd4x_source PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_scd4x_source)
add_test(NAME test_scd4x_source COMMAND test_scd4x_source)

# The BME680 register-level model against the datasheet and a published set
# of test vectors, and the BME68x driver -- Bosch's code behind
# sensor_source_t -- against the model, over the fake bus
# (docs/adr/0016-bme68x-driver.md).
add_executable(test_bme680_model unit/test_bme680_model.c)
target_link_libraries(test_bme680_model PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_bme680_model)
add_test(NAME test_bme680_model COMMAND test_bme680_model)

add_executable(test_bme68x_source unit/test_bme68x_source.c)
target_link_libraries(test_bme68x_source PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_bme68x_source)
add_test(NAME test_bme68x_source COMMAND test_bme68x_source)

# The GT911 touch controller (docs/adr/0025-touch-input-gt911.md): its model
# against Goodix's documents; the driver against the model, which refuses and
# counts any write into the vendor's configuration; the snapshots-to-events
# function and the coordinate mapping, pure; and port_input over the driver.
add_executable(test_gt911_model unit/test_gt911_model.c)
target_link_libraries(test_gt911_model PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_gt911_model)
add_test(NAME test_gt911_model COMMAND test_gt911_model)

foreach(test IN ITEMS test_gt911 test_gt911_touch test_gt911_input)
    add_executable(${test} unit/${test}.c)
    target_link_libraries(${test} PRIVATE hac_drivers hac_platform_host hac_test_support)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# The PCF8563 real-time clock driver against the fake bus's register file,
# which is the chip as it is (drivers/pcf8563/pcf8563.h); and the model of
# the chip that keeps time and raises its alarm on INT (phase 4f), against the
# datasheet, which test_rtc_sync measures and sets to the millisecond.
add_executable(test_pcf8563_model unit/test_pcf8563_model.c)
target_link_libraries(test_pcf8563_model PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_pcf8563_model)
add_test(NAME test_pcf8563_model COMMAND test_pcf8563_model)

add_executable(test_pcf8563 unit/test_pcf8563.c)
target_link_libraries(test_pcf8563 PRIVATE hac_drivers hac_platform_host hac_test_support)
hac_apply_warnings(test_pcf8563)
add_test(NAME test_pcf8563 COMMAND test_pcf8563)

# How BSEC's accuracy and gas statuses become value_status_t
# (docs/adr/0020-bsec-iaq.md). Pure and free of Bosch's headers, so it runs
# in every build, CI's included.
add_executable(test_bme68x_bsec_status unit/test_bme68x_bsec_status.c)
target_link_libraries(test_bme68x_bsec_status PRIVATE hac_drivers hac_test_support)
hac_apply_warnings(test_bme68x_bsec_status)
add_test(NAME test_bme68x_bsec_status COMMAND test_bme68x_bsec_status)

# The BME68x under BSEC -- Bosch's library deciding when and how it measures
# -- against the same BME680 model, over the same fake bus. Only with the
# library (HAC_BSEC, cmake/bsec.cmake), which is never in CI.
if(HAC_BSEC)
    add_executable(test_bme68x_bsec_source unit/test_bme68x_bsec_source.c)
    target_link_libraries(test_bme68x_bsec_source PRIVATE
        hac_drivers_bsec hac_platform_host hac_test_support)
    target_compile_definitions(test_bme68x_bsec_source PRIVATE
        HAC_BSEC_TEST_CONFIG_NAME="${HAC_BSEC_CONFIG_NAME}")
    hac_apply_warnings(test_bme68x_bsec_source)
    add_test(NAME test_bme68x_bsec_source COMMAND test_bme68x_bsec_source)
endif()

# The recordings (docs/adr/0024): the row format against the replay parser
# that reads it back, the file names and the bound over adp_files_dir, the
# recorder itself over the same directory, the round trip -- scenarios
# recorded and the recordings replayed through the same sensor manager -- and
# the debug log's files.
foreach(test IN ITEMS test_record_format test_record_files test_recorder
                      test_recording_round_trip test_log_file)
    add_executable(${test} unit/${test}.c)
    target_link_libraries(${test} PRIVATE hac_platform_host hac_test_support)
    target_compile_definitions(${test} PRIVATE HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# The same through the simulator's command line: --record, then --recording,
# deciding the same redraws (tests/cli/simulator_record_replay.cmake).
add_test(NAME simulator_record_replay
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/simulator_record_replay
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_record_replay.cmake)

# Taps through the menu to every screen from the simulator's command line
# (tests/cli/simulator_taps.cmake, docs/adr/0025-touch-input-gt911.md).
add_test(NAME simulator_taps
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_taps.cmake)

# The card through its states, given up on its page and had back
# (tests/cli/simulator_card.cmake, docs/adr/0064-the-card-on-the-screen.md).
add_test(NAME simulator_card
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/simulator_card
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_card.cmake)

# The network's page and its setup from a phone, opened, cancelled and left alone
# (tests/cli/simulator_network.cmake, docs/adr/0066-the-network-set-up-from-a-phone.md).
add_test(NAME simulator_network
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_network.cmake)

# A newer firmware offered over the broker model, and installed from Home Assistant, from the menu
# and on a battery (tests/cli/simulator_firmware.cmake, docs/adr/0067-firmware-over-the-network.md).
add_test(NAME simulator_firmware
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_firmware.cmake)

# The simulated board on a battery: its sleeps, reports and its cell's end
# (tests/cli/simulator_battery.cmake, docs/adr/0052-the-battery-policy.md).
add_test(NAME simulator_battery
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/simulator_battery
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_battery.cmake)

# IAQ trembling on a band's boundary does not redraw, a real change does
# (tests/cli/simulator_iaq_flapping.cmake, docs/adr/0026-iaq-redraw-delta.md).
add_test(NAME simulator_iaq_flapping
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_iaq_flapping.cmake)

# The reporter through the simulator's command line: a day's state messages,
# a network outage that changes nothing on the card and reaches the panel only
# as the status bar's link, a minute late, the next session announcing itself
# again (tests/cli/simulator_telemetry.cmake,
# docs/adr/0030-telemetry-ports-and-the-reporter.md,
# docs/adr/0031-the-network-on-the-screen.md).
add_test(NAME simulator_telemetry
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/simulator_telemetry
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_telemetry.cmake)

# A link that flaps every few seconds redraws nothing, one slower than the
# hold a change a minute at most (tests/cli/simulator_link_flapping.cmake,
# docs/adr/0031-the-network-on-the-screen.md).
add_test(NAME simulator_link_flapping
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DSCENARIOS=${HAC_ROOT}/scenarios
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_link_flapping.cmake)

# A redraw that draws what the glass shows already is not made again
# (tests/cli/simulator_unchanged_picture.cmake, docs/adr/0044-how-a-redraw-ends.md).
add_test(NAME simulator_unchanged_picture
    COMMAND ${CMAKE_COMMAND} -DSIMULATOR=$<TARGET_FILE:simulator>
            -DWORK=${CMAKE_CURRENT_BINARY_DIR}/simulator_unchanged_picture
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_unchanged_picture.cmake)

# The simulator's two sensor modes on one scenario: replay sources, and both
# drivers over the fake bus measuring platform/host/scenario_world.c -- each
# under core/sensing/sensor_manager.c, which this exercises over real drivers.
add_executable(test_scenario_world unit/test_scenario_world.c)
target_link_libraries(test_scenario_world PRIVATE hac_drivers hac_platform_host hac_test_support)
target_compile_definitions(test_scenario_world PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
hac_apply_warnings(test_scenario_world)
add_test(NAME test_scenario_world COMMAND test_scenario_world)

# The pure half of the ESP32 I2C adapter -- deadline-to-driver-wait
# arithmetic and failure classification -- compiled from where the firmware
# compiles it, like duration_stats.c above. adp_i2c.c itself is test_adp_i2c's,
# above, and on the device the port_i2c contract's.
add_executable(test_adp_i2c_pure
    unit/test_adp_i2c_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_i2c_pure.c
)
target_include_directories(test_adp_i2c_pure PRIVATE ${HAC_ROOT}/platform/esp32_t5s3)
target_link_libraries(test_adp_i2c_pure PRIVATE hac_test_support)
hac_apply_warnings(test_adp_i2c_pure)
add_test(NAME test_adp_i2c_pure COMMAND test_adp_i2c_pure)

# The Wi-Fi station's decisions -- the backoff, the timeouts, which events
# belong to the attempt under way -- compiled from where the firmware compiles
# them, as adp_i2c_pure.c is (docs/adr/0032-wifi-on-the-board.md). adp_net.c
# itself needs ESP-IDF and is held to the port_net contract in the test app.
add_executable(test_adp_net_pure
    unit/test_adp_net_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
)
target_include_directories(test_adp_net_pure PRIVATE
    ${HAC_ROOT}/platform/esp32_t5s3
    ${HAC_ROOT}/ports
)
target_link_libraries(test_adp_net_pure PRIVATE hac_test_support)
hac_apply_warnings(test_adp_net_pure)
add_test(NAME test_adp_net_pure COMMAND test_adp_net_pure)

# What the board's clock goes on from after a deep sleep
# (docs/adr/0053-deep-sleep-on-the-board.md).
add_executable(test_adp_clock_pure
    unit/test_adp_clock_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_clock_pure.c
)
target_include_directories(test_adp_clock_pure PRIVATE
    ${HAC_ROOT}/platform/esp32_t5s3
)
target_link_libraries(test_adp_clock_pure PRIVATE hac_test_support)
hac_apply_warnings(test_adp_clock_pure)
add_test(NAME test_adp_clock_pure COMMAND test_adp_clock_pure)

# The partial refresh's mode "through white", built at boot from EPDiy's GL16
# and WHITE_TO_GL16 -- compiled from where the firmware compiles it
# (docs/adr/0035-the-vendors-full-refresh.md, second amendment).
add_executable(test_epd_white_path
    unit/test_epd_white_path.c
    ${HAC_ROOT}/platform/esp32_t5s3/epd_white_path.c
)
target_include_directories(test_epd_white_path PRIVATE ${HAC_ROOT}/platform/esp32_t5s3)
target_link_libraries(test_epd_white_path PRIVATE hac_test_support)
hac_apply_warnings(test_epd_white_path)
add_test(NAME test_epd_white_path COMMAND test_epd_white_path)

# The MQTT client's decisions -- the broker's URI, the queues' indices, a
# message put together from pieces, which session an esp-mqtt event belongs
# to and what the adapter's task does next -- compiled from where the firmware
# compiles them (docs/adr/0033-mqtt-on-the-board.md). adp_mqtt.c itself needs
# ESP-IDF and is held to the port_telemetry contract in the test app.
add_executable(test_adp_mqtt_pure
    unit/test_adp_mqtt_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
)
target_include_directories(test_adp_mqtt_pure PRIVATE
    ${HAC_ROOT}/platform/esp32_t5s3
    ${HAC_ROOT}/ports
)
target_link_libraries(test_adp_mqtt_pure PRIVATE hac_test_support)
hac_apply_warnings(test_adp_mqtt_pure)
add_test(NAME test_adp_mqtt_pure COMMAND test_adp_mqtt_pure)

# The network and the broker that are kept on the board, and the password's line at its
# console (docs/adr/0065-the-networks-settings-on-the-device.md).
add_executable(test_net_settings
    unit/test_net_settings.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/net_settings.c
)
target_include_directories(test_net_settings PRIVATE ${HAC_ROOT}/platform/esp32_t5s3)
target_link_libraries(test_net_settings PRIVATE hac_test_support hac_platform_host)
hac_apply_warnings(test_net_settings)
add_test(NAME test_net_settings COMMAND test_net_settings)

# The network set up from a phone (docs/adr/0066-the-network-set-up-from-a-phone.md): what the page
# brings back, every name's address, the order of it all, and the page's server over a stand-in for
# ESP-IDF's (support/fake_rtos/esp_http_server.h).
add_executable(test_setup_request
    unit/test_setup_request.c
    ${HAC_ROOT}/apps/firmware_esp32/main/setup_request.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/net_settings.c
)
add_executable(test_setup_dns
    unit/test_setup_dns.c
    ${HAC_ROOT}/apps/firmware_esp32/main/setup_dns.c
)
add_executable(test_setup_session
    unit/test_setup_session.c
    ${HAC_ROOT}/apps/firmware_esp32/main/setup_session.c
)
add_executable(test_setup_server
    unit/test_setup_server.c
    support/fake_rtos/fake_esp_log.c
    support/fake_rtos/fake_rtos.c
    ${HAC_ROOT}/apps/firmware_esp32/main/setup_request.c
    ${HAC_ROOT}/apps/firmware_esp32/main/setup_server.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_mqtt_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/adp_net_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/net_settings.c
)
target_include_directories(test_setup_server PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/support/fake_rtos)
target_link_libraries(test_setup_server PRIVATE Threads::Threads)
foreach(test IN ITEMS
        test_setup_request test_setup_dns test_setup_session test_setup_server)
    target_include_directories(${test} PRIVATE
        ${HAC_ROOT}/apps/firmware_esp32/main
        ${HAC_ROOT}/platform/esp32_t5s3
    )
    target_link_libraries(${test} PRIVATE hac_test_support hac_core)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

add_executable(test_secret_line
    unit/test_secret_line.c
    ${HAC_ROOT}/apps/firmware_esp32/main/secret_line.c
)
target_include_directories(test_secret_line PRIVATE ${HAC_ROOT}/apps/firmware_esp32/main)
target_link_libraries(test_secret_line PRIVATE hac_test_support)
hac_apply_warnings(test_secret_line)
add_test(NAME test_secret_line COMMAND test_secret_line)

# The card's USB disk mode: when the card is given back to the recorder, and
# the button that asks for it -- compiled from where the firmware compiles
# them (docs/adr/0036-the-card-as-a-usb-disk.md). usb_disk.c itself needs
# ESP-IDF and TinyUSB, and is the board's to check.
add_executable(test_usb_disk_pure
    unit/test_usb_disk_pure.c
    ${HAC_ROOT}/platform/esp32_t5s3/usb_disk_pure.c
)
target_include_directories(test_usb_disk_pure PRIVATE ${HAC_ROOT}/platform/esp32_t5s3)
target_link_libraries(test_usb_disk_pure PRIVATE hac_test_support)
hac_apply_warnings(test_usb_disk_pure)
add_test(NAME test_usb_disk_pure COMMAND test_usb_disk_pure)

# The device's panel limits against the simulator's. Only board_config.h's
# directory is added -- it is plain data -- not anything that builds for the
# ESP32.
add_executable(test_panel_limits_agree unit/test_panel_limits_agree.c)
target_include_directories(test_panel_limits_agree PRIVATE ${HAC_ROOT}/platform/esp32_t5s3)
target_link_libraries(test_panel_limits_agree PRIVATE hac_platform_host hac_test_support)
hac_apply_warnings(test_panel_limits_agree)
add_test(NAME test_panel_limits_agree COMMAND test_panel_limits_agree)

# The slideshow test app's schedule and layout, compiled from where its two
# compositions compile it, like duration_stats.c above.
add_executable(test_slideshow
    unit/test_slideshow.c
    ${HAC_ROOT}/apps/slideshow/slideshow.c
)
target_include_directories(test_slideshow PRIVATE ${HAC_ROOT}/apps/slideshow)
target_link_libraries(test_slideshow PRIVATE hac_core hac_test_support)
hac_apply_warnings(test_slideshow)
add_test(NAME test_slideshow COMMAND test_slideshow)

# The picture pipeline end to end (docs/adr/0012-image-pipeline.md): PNG
# fixtures embedded by apps/tools/image_gen/image_gen.py through the same
# cmake/image_gen.cmake the slideshow uses, then blitted. Needs a Python 3
# interpreter -- the standard library only -- and is left out without one,
# as the slideshow is.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    include(${HAC_ROOT}/cmake/image_gen.cmake)
    set(HAC_IMAGE_FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/unit/fixtures/image_gen)

    add_executable(test_image_embed unit/test_image_embed.c)
    target_link_libraries(test_image_embed PRIVATE hac_core hac_test_support)
    hac_embed_images(test_image_embed
        NAME test_images
        PYTHON ${Python3_EXECUTABLE}
        IMAGES
            ${HAC_IMAGE_FIXTURES}/gray16.png
            ${HAC_IMAGE_FIXTURES}/gray4.png
            ${HAC_IMAGE_FIXTURES}/gray8.png
            ${HAC_IMAGE_FIXTURES}/palette4.png
            ${HAC_IMAGE_FIXTURES}/rgb.png
    )
    hac_apply_warnings(test_image_embed)
    add_test(NAME test_image_embed COMMAND test_image_embed)

    # embed must refuse what is not panel-ready rather than guess. Each case
    # passes only on its own refusal message, so a crash -- or a refusal for
    # the wrong reason -- fails it.
    set(image_gen ${HAC_ROOT}/apps/tools/image_gen/image_gen.py)
    set(reject_dir ${CMAKE_CURRENT_BINARY_DIR}/image_gen_rejects)
    foreach(case IN ITEMS
            "off_level|pixel [(]3, 1[)] is grey 100, not one of the sixteen levels"
            "colour|pixel [(]2, 2[)] is a colour, not a grey"
            "transparent|pixel [(]0, 0[)] is not fully opaque")
        string(REPLACE "|" ";" parts "${case}")
        list(GET parts 0 name)
        list(GET parts 1 message)
        add_test(NAME image_gen_rejects_${name}
            COMMAND ${Python3_EXECUTABLE} ${image_gen} embed --name rejected
                    --out-dir ${reject_dir} ${HAC_IMAGE_FIXTURES}/reject_${name}.png)
        set_tests_properties(image_gen_rejects_${name} PROPERTIES
            PASS_REGULAR_EXPRESSION "not panel-ready: ${message}")
    endforeach()

    # prepare reads how light each level is from platform/host/epd_emulation.h,
    # the simulator's own table (docs/adr/0013-grey-level-lightness.md); this
    # proves it still finds and accepts it.
    add_test(NAME image_gen_reads_the_level_table
        COMMAND ${Python3_EXECUTABLE} ${image_gen} levels)
    set_tests_properties(image_gen_reads_the_level_table PROPERTIES
        PASS_REGULAR_EXPRESSION "level 15: lightness 1[.]000")

    # The committed demo pictures are what the generator makes now. A change
    # to the dithering or a test pattern that is not regenerated fails here
    # instead of leaving the repository's pictures quietly out of step.
    add_test(NAME image_gen_demo_pictures_are_current
        COMMAND ${Python3_EXECUTABLE} ${image_gen} demo --verify
                --out-dir ${HAC_ROOT}/apps/slideshow/images)

    # Every message core/reporting/ builds, parsed by Python's own JSON
    # parser, with the cross-checks no C test can make: the templates name
    # only keys the state message has, "~" expands to the device's topics,
    # escaped text comes back as it went in
    # (docs/adr/0029-mqtt-topics-payload-and-discovery.md).
    add_executable(mqtt_messages_dump unit/mqtt_messages_dump.c)
    target_link_libraries(mqtt_messages_dump PRIVATE hac_core)
    hac_apply_warnings(mqtt_messages_dump)
    add_test(NAME mqtt_messages_parse
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/unit/mqtt_messages_check.py
                $<TARGET_FILE:mqtt_messages_dump>)
    set_tests_properties(mqtt_messages_parse PROPERTIES
        PASS_REGULAR_EXPRESSION "[0-9]+ messages parsed, 0 failures")

    # ...and round, when asked to, instead.
    add_test(NAME image_gen_quantize_accepts_off_level
        COMMAND ${Python3_EXECUTABLE} ${image_gen} embed --name quantized --quantize
                --out-dir ${reject_dir} ${HAC_IMAGE_FIXTURES}/reject_off_level.png)
    set_tests_properties(image_gen_quantize_accepts_off_level PROPERTIES
        PASS_REGULAR_EXPRESSION "embedded 1 image")
else()
    message(WARNING "Python 3 not found: the image pipeline tests and the MQTT messages' "
                    "parse check are not built.")
endif()

# The mosquitto broker, for the tests that need a real one: the port_telemetry
# contract against libmosquitto (tests/contract/) and the simulator in front of
# a broker that restarts (tests/cli/simulator_broker.py). Each starts a private
# one on a free port of 127.0.0.1. Without it, both say they were not exercised.
find_program(HAC_MOSQUITTO_BROKER mosquitto PATHS /usr/sbin /usr/local/sbin)
find_program(HAC_MOSQUITTO_PASSWD mosquitto_passwd)

# The simulator in front of that broker: it appears, Home Assistant's birth
# brings the configs again, a broker restart and the run's end recover and
# leave the will, a broker with a password logs in and the password is printed
# nowhere (tests/cli/simulator_broker.py). Skipped -- "not exercised" -- without
# a broker or without libmosquitto.
if(Python3_Interpreter_FOUND)
    set(broker_args "")
    if(TARGET hac_platform_host_mqtt)
        list(APPEND broker_args --with-mqtt)
    endif()
    if(HAC_MOSQUITTO_BROKER)
        list(APPEND broker_args --mosquitto ${HAC_MOSQUITTO_BROKER})
    endif()
    if(HAC_MOSQUITTO_PASSWD)
        list(APPEND broker_args --mosquitto-passwd ${HAC_MOSQUITTO_PASSWD})
    endif()
    add_test(NAME simulator_broker
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli/simulator_broker.py
                --simulator $<TARGET_FILE:simulator> --scenarios ${HAC_ROOT}/scenarios
                --work ${CMAKE_CURRENT_BINARY_DIR}/simulator_broker ${broker_args})
    set_tests_properties(simulator_broker PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)

    # scripts/offer_firmware.py, which offers the boards at home a firmware over that
    # broker, the simulator for a board (docs/adr/0067-firmware-over-the-network.md).
    add_test(NAME offer_firmware
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/cli/offer_firmware.py
                --script ${HAC_ROOT}/scripts/offer_firmware.py
                --simulator $<TARGET_FILE:simulator> --scenarios ${HAC_ROOT}/scenarios
                --work ${CMAKE_CURRENT_BINARY_DIR}/offer_firmware ${broker_args})
    set_tests_properties(offer_firmware PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
endif()

add_subdirectory(golden)
add_subdirectory(contract)
add_subdirectory(fuzz)
