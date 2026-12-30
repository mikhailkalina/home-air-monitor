# SPDX-License-Identifier: Apache-2.0
#
# The network on the simulator's screens, and its setup from a phone
# (docs/adr/0066-the-network-set-up-from-a-phone.md): a headless run opens the setup through the
# menu, by its page; the device leaves its network for as long, is seen offline by the broker, and
# has its session back once somebody has cancelled it. Opened again, it is over by itself after ten
# minutes. Nothing opens before its page is on the glass, and measuring goes on throughout.
# A device without telemetry has no network, and its setup opens all the same.
#
#   cmake -DSIMULATOR=<path> -DSCENARIOS=<dir> -P simulator_network.cmake

foreach(var SIMULATOR SCENARIOS)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} must be defined")
    endif()
endforeach()

# Each line after the one before it.
function(expect_in_order out)
    set(rest "${out}")
    foreach(line IN LISTS ARGN)
        string(REGEX MATCH "${line}" found "${rest}")
        if(NOT found)
            message(FATAL_ERROR "expected \"${line}\" (in order) in:\n${out}")
        endif()
        string(FIND "${rest}" "${found}" at)
        string(LENGTH "${found}" len)
        math(EXPR after "${at} + ${len}")
        string(SUBSTRING "${rest}" ${after} -1 rest)
    endforeach()
endfunction()

set(common --headless --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
           --scenario-env ${SCENARIOS}/normal_day.csv)

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 1100 --telemetry loopback
            --taps "60:60,30;65:600,370;70:480,480;200:480,480;250:480,480"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run through the network's setup failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "\\[screen\\] tap at 600,370: network next"
    "\\[screen\\] network \\(tap\\)"
    "\\[screen\\] tap at 480,480: network_setup next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] network_setup \\(tap\\)"
    "\\[setup\\] opening now_ms="
    "\\[setup\\] open, name HomeAir-5CF8 now_ms="
    "\\[net\\] connecting now_ms="
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 480,480: network next"
    "\\[screen\\] network \\(tap\\)"
    "\\[setup\\] closed now_ms="
    "\\[net\\] up now_ms="
    "\\[screen\\] tap at 480,480: network_setup next"
    "\\[setup\\] opening now_ms="
    "\\[setup\\] open, "
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(timeout\\)"
    "\\[setup\\] closed now_ms="
    "\\[net\\] up now_ms="
    "\\[sim\\] telemetry: 3 sessions, 2 lost")

# The timeout is ten minutes from the last tap.
string(REGEX MATCHALL "\\[setup\\] closed now_ms=[0-9]+" closed "${out}")
list(GET closed 1 last)
string(REGEX REPLACE ".*=" "" last "${last}")
if(last LESS 850000 OR last GREATER 855000)
    message(FATAL_ERROR "the setup was over at ${last} ms, not ten minutes after the last tap:\n${out}")
endif()

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 90 --taps "30:60,30;35:600,370;40:480,480;60:60,30"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run without telemetry failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "\\[screen\\] network_setup \\(tap\\)"
    "\\[setup\\] open, "
    "\\[screen\\] tap at 60,30: home next"
    "\\[setup\\] closed now_ms=")
if(out MATCHES "\\[net\\]")
    message(FATAL_ERROR "a device without telemetry has a network:\n${out}")
endif()
