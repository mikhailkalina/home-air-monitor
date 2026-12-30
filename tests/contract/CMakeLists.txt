# SPDX-License-Identifier: Apache-2.0
#
# Contract suites: one shared body per port, run against every implementation
# of it (see docs/architecture.md §5.3 and §9.2).
#
# The contract bodies themselves (port_clock_contract.c, port_log_contract.c,
# port_i2c_contract.c, port_sensor_contract.c, port_files_contract.c,
# port_input_contract.c, port_net_contract.c, port_telemetry_contract.c,
# port_power_contract.c, port_storage_contract.c, port_flash_contract.c) are NOT
# compiled directly by this file. They come from
# cmake/sources_contract.cmake, the same list
# apps/firmware_esp32/components/hac_contract/CMakeLists.txt includes, so the
# object code exercised here is exactly what the device runs -- at boot for
# port_clock and port_log (docs/adr/0005-contract-suites-run-at-boot.md), in
# the test app for the rest (docs/adr/0009, 0011, 0024). This CMakeLists.txt
# supplies only the host runners that adapt the shared bodies to HAC_CHECK.
include(${HAC_ROOT}/cmake/sources_contract.cmake)

add_library(hac_contract_bodies STATIC ${HAC_CONTRACT_SOURCES})
target_include_directories(hac_contract_bodies PUBLIC ${HAC_CONTRACT_INCLUDES})
hac_apply_warnings(hac_contract_bodies)

add_executable(test_port_clock_contract test_port_clock_contract.c)
target_link_libraries(test_port_clock_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
hac_apply_warnings(test_port_clock_contract)
add_test(NAME test_port_clock_contract COMMAND test_port_clock_contract)

add_executable(test_port_log_contract test_port_log_contract.c)
target_link_libraries(test_port_log_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
hac_apply_warnings(test_port_log_contract)
add_test(NAME test_port_log_contract COMMAND test_port_log_contract)

# port_i2c: the shared body against the register-level fake bus, plus the
# deliberately broken wrappers that prove the body catches what it claims to.
# The same body runs on the device in the test app (ADR 0011), never at boot.
add_executable(test_port_i2c_contract test_port_i2c_contract.c)
target_link_libraries(test_port_i2c_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
hac_apply_warnings(test_port_i2c_contract)
add_test(NAME test_port_i2c_contract COMMAND test_port_i2c_contract)

# port_sensor: the shared body against replay_source, and against
# scd4x_source and bme68x_source over the fake bus and their device models,
# plus broken wrappers that prove the body catches what it claims to.
add_executable(test_port_sensor_contract test_port_sensor_contract.c)
target_link_libraries(test_port_sensor_contract PRIVATE
    hac_contract_bodies hac_drivers hac_platform_host hac_test_support)
target_compile_definitions(test_port_sensor_contract PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
)
# With Bosch's BSEC2 library (HAC_BSEC), the BME68x as BSEC measures it too.
if(HAC_BSEC)
    target_link_libraries(test_port_sensor_contract PRIVATE hac_drivers_bsec)
endif()
hac_apply_warnings(test_port_sensor_contract)
add_test(NAME test_port_sensor_contract COMMAND test_port_sensor_contract)

# port_files: the shared body against adp_files_dir in a scratch directory,
# plus broken wrappers that prove the body catches what it claims to. The
# same body runs on the board's card in the test app (docs/adr/0024).
add_executable(test_port_files_contract test_port_files_contract.c)
target_link_libraries(test_port_files_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
target_compile_definitions(test_port_files_contract PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
)
hac_apply_warnings(test_port_files_contract)
add_test(NAME test_port_files_contract COMMAND test_port_files_contract)

# port_input: the shared body against gt911_input over the GT911 model, the
# simulator's scripted taps and, where SDL is built, the window's mouse --
# plus broken wrappers that prove the body catches what it claims to. The
# same body runs on the board against the real controller in the test app
# (docs/adr/0025-touch-input-gt911.md), where nobody's finger is on the
# panel: the checks that need one say they were not exercised.
add_executable(test_port_input_contract test_port_input_contract.c)
target_link_libraries(test_port_input_contract PRIVATE
    hac_contract_bodies hac_drivers hac_platform_host hac_test_support)
if(TARGET hac_platform_host_gui)
    target_link_libraries(test_port_input_contract PRIVATE hac_platform_host_gui)
endif()
hac_apply_warnings(test_port_input_contract)
add_test(NAME test_port_input_contract COMMAND test_port_input_contract)

# port_power (docs/adr/0043-usb-sensed-and-the-rail-down-when-idle.md): the
# shared body against the simulator's supply -- changed by the runner, fixed,
# and every reading refused -- plus broken wrappers that prove the body
# catches what it claims to. The same body runs on the board against G1 and
# the cell's divider in the test app, where nobody plugs USB in or out: the
# checks that need it say they were not exercised.
add_executable(test_port_power_contract test_port_power_contract.c)
target_link_libraries(test_port_power_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
hac_apply_warnings(test_port_power_contract)
add_test(NAME test_port_power_contract COMMAND test_port_power_contract)

# port_storage (docs/adr/0051-what-survives-a-deep-sleep.md): the shared body
# against the host's storage, in memory and over a file that a power cut makes it
# read again, plus broken wrappers that prove the body catches what it claims to.
# The same body runs on the board against NVS and RTC memory in the test app.
add_executable(test_port_storage_contract test_port_storage_contract.c)
target_link_libraries(test_port_storage_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
target_compile_definitions(test_port_storage_contract PRIVATE
    HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}"
)
hac_apply_warnings(test_port_storage_contract)
add_test(NAME test_port_storage_contract COMMAND test_port_storage_contract)

# port_flash (docs/adr/0062-the-history-of-the-readings.md): the shared body against
# the host's flash, plus broken wrappers. The same body runs on the board against a
# partition in the test app.
add_executable(test_port_flash_contract test_port_flash_contract.c)
target_link_libraries(test_port_flash_contract PRIVATE
    hac_contract_bodies hac_platform_host hac_test_support)
hac_apply_warnings(test_port_flash_contract)
add_test(NAME test_port_flash_contract COMMAND test_port_flash_contract)

# port_net and port_telemetry (docs/adr/0030-telemetry-ports-and-the-reporter.md):
# the shared bodies against the simulator's network and the loopback client
# of the in-memory broker -- each taken away and given back, the broker
# stalled -- plus broken wrappers that prove each body catches what it
# claims to. The board's Wi-Fi and MQTT adapters are to run the same bodies
# in the test app.
foreach(test IN ITEMS test_port_net_contract test_port_telemetry_contract)
    add_executable(${test} ${test}.c)
    target_link_libraries(${test} PRIVATE hac_contract_bodies hac_platform_host hac_test_support)
    hac_apply_warnings(${test})
    add_test(NAME ${test} COMMAND ${test})
endforeach()

# port_telemetry against libmosquitto and a real broker as well, where the
# build has the client (docs/adr/0030, amendment "The simulator on a real
# broker"): a private mosquitto started from the binary found at configure
# time (HAC_MOSQUITTO_BROKER, tests/CMakeLists.txt), or the broker
# HAC_TEST_MQTT_BROKER names. On real time, so this run takes half a minute.
if(TARGET hac_platform_host_mqtt)
    target_sources(test_port_telemetry_contract PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../support/mqtt_test_broker.c)
    target_link_libraries(test_port_telemetry_contract PRIVATE hac_platform_host_mqtt)
    target_compile_definitions(test_port_telemetry_contract PRIVATE
        HAC_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    if(HAC_MOSQUITTO_BROKER)
        target_compile_definitions(test_port_telemetry_contract PRIVATE
            HAC_MOSQUITTO_BROKER="${HAC_MOSQUITTO_BROKER}")
    endif()
    set_tests_properties(test_port_telemetry_contract PROPERTIES TIMEOUT 180)
endif()
