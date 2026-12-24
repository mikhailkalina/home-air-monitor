# SPDX-License-Identifier: Apache-2.0
#
# The simulated board put to sleep from the command line (--deep-sleep,
# docs/adr/0051-what-survives-a-deep-sleep.md), in both sensor modes: most of an
# hour on a battery is twelve cold boots and one first frame, and a touch in between
# goes nowhere; on USB and with a broker's session it stays awake, and says why.

function(simulate out)
    execute_process(
        COMMAND ${SIMULATOR} --headless --wall-time 2026-12-23T10:00:00Z
                --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
                --scenario-env ${SCENARIOS}/normal_day.csv ${ARGN}
        OUTPUT_VARIABLE text ERROR_VARIABLE err RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "the simulator ended with ${status}: ${err}")
    endif()
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(expect_count text pattern count what)
    string(REGEX MATCHALL "${pattern}" found "${text}")
    list(LENGTH found n)
    if(NOT n EQUAL count)
        message(FATAL_ERROR "${what}: ${n} times, not ${count}\n${text}")
    endif()
endfunction()

foreach(sensors IN ITEMS replay fake-i2c)
    simulate(text --duration 3500 --sensors ${sensors} --power battery:3900 --deep-sleep
             --taps "100:480,270")
    expect_count("${text}" "\\[sleep\\] deep sleep now_ms" 12 "${sensors}: deep sleeps")
    expect_count("${text}" "reason=first-frame" 1 "${sensors}: first frames")
    expect_count("${text}" "\\[sleep\\] stays awake" 0 "${sensors}: reasons to stay awake")
    expect_count("${text}" "the device is asleep" 1 "${sensors}: touches lost")
    expect_count("${text}" "\\[screen\\]" 0 "${sensors}: changes of screen")
    if(NOT text MATCHES "\\[sleep\\] summary: 12 deep sleeps, 3[45][0-9][0-9] of 3500 s asleep")
        message(FATAL_ERROR "${sensors}: not asleep for most of the hour\n${text}")
    endif()
endforeach()

simulate(text --duration 1200 --power usb --deep-sleep)
expect_count("${text}" "\\[sleep\\] stays awake: on_usb" 1 "on USB")
expect_count("${text}" "\\[sleep\\] deep sleep now_ms" 0 "sleeps on USB")

simulate(text --duration 1200 --power battery:3900 --deep-sleep --telemetry loopback)
expect_count("${text}" "\\[sleep\\] stays awake: network" 1 "with a broker")
expect_count("${text}" "\\[sleep\\] deep sleep now_ms" 0 "sleeps with a broker")

execute_process(
    COMMAND ${SIMULATOR} --headless --deep-sleep --scenario-env ${SCENARIOS}/normal_day.csv
    OUTPUT_QUIET ERROR_VARIABLE err RESULT_VARIABLE status)
if(NOT status EQUAL 2 OR NOT err MATCHES "--deep-sleep needs --power")
    message(FATAL_ERROR "--deep-sleep without a battery: status ${status}, ${err}")
endif()
