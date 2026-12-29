# SPDX-License-Identifier: Apache-2.0
#
# The simulator's scripted taps (docs/adr/0025-touch-input-gt911.md): a
# headless run taps on a reading, which does nothing, opens the menu, chooses a unit,
# opens the page of the languages, chooses one and goes back, to the menu and home, then
# through the menu to the diagnostics, where a tap on a reading does nothing either, back to
# the menu and in again, and home by that screen's own timeout -- and says, for each change a tap made, how long it took to reach the glass;
# each change of screen is a redraw a person asked for, so it goes out at once as a
# full refresh (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md), and a choice as a
# partial one (docs/adr/0058-the-menu-and-the-look.md).
# Content redraws within diagnostics stay partial (ADR 0038). A malformed
# --taps is refused before anything runs.
#
#   cmake -DSIMULATOR=<path> -DSCENARIOS=<dir> -P simulator_taps.cmake

foreach(var SIMULATOR SCENARIOS)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} must be defined")
    endif()
endforeach()

execute_process(
    COMMAND ${SIMULATOR} --headless --duration 420 --wall-time 2026-10-16T12:00:00Z
            --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
            --scenario-env ${SCENARIOS}/normal_day.csv
            --taps "20:480,270;30:60,30;40:523,337;45:60,416;50:712,179;55:60,30;60:60,30;80:60,30;85:60,495;90:480,270;95:900,72;100:60,495"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run with taps failed (${result}):\n${out}")
endif()

# In this order: each a tap's, the last the timeout's, 300 s after the last tap.
set(expected
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[look\\] pressure: mmhg, stored: ok"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 60,416: languages next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] languages \\(tap\\) latency_ms=[0-9]+"
    "\\[look\\] language: polish, stored: ok"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: home next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] tap at 60,495: diagnostics next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] diagnostics \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 900,72: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,495: diagnostics next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] diagnostics \\(tap\\) latency_ms=[0-9]+"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(timeout\\)")
set(rest "${out}")
foreach(line IN LISTS expected)
    string(REGEX MATCH "${line}" found "${rest}")
    if(NOT found)
        message(FATAL_ERROR "expected \"${line}\" (in order) in:\n${out}")
    endif()
    string(FIND "${rest}" "${found}" at)
    string(LENGTH "${found}" len)
    math(EXPR after "${at} + ${len}")
    string(SUBSTRING "${rest}" ${after} -1 rest)
endforeach()

# A reading is no way into anything yet, on the home screen or the diagnostics.
if(out MATCHES "tap at 480,270")
    message(FATAL_ERROR "a tap on a reading changed the screen:\n${out}")
endif()

# No change of screen waited for the sensor cycle: none was ever held.
string(REGEX MATCHALL "\\[screen\\] [a-z]+ \\(tap\\) latency_ms=[0-9]+: ([0-9]+) waiting" waits "${out}")
foreach(w IN LISTS waits)
    if(NOT w MATCHES ": 0 waiting")
        message(FATAL_ERROR "a tap's screen waited for the loop: ${w}\n${out}")
    endif()
endforeach()

# Every change of screen is full: the eight taps' and the timeout's.
string(REGEX MATCHALL "\\[policy\\] [a-z]+ +reason=request" requests "${out}")
string(REGEX REPLACE " +reason=request" "" requests "${requests}")
string(REPLACE "[policy] " "" requests "${requests}")
if(NOT requests STREQUAL "full;full;full;full;full;full;full;full;full")
    message(FATAL_ERROR "the changes of screen were \"${requests}\", not "
                        "full nine times:\n${out}")
endif()

execute_process(
    COMMAND ${SIMULATOR} --headless --duration 10
            --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv --taps "10:2000,10"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(result EQUAL 0 OR NOT out MATCHES "--taps: the tap \"10:2000,10\" is off the 960x540 panel")
    message(FATAL_ERROR "a tap off the panel was not refused (${result}):\n${out}")
endif()
