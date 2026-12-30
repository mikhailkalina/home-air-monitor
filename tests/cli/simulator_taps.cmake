# SPDX-License-Identifier: Apache-2.0
#
# The simulator's scripted taps (docs/adr/0025-touch-input-gt911.md): a
# headless run taps on the title, which does nothing, opens the menu by the stripes, where neither a
# line's name nor the firmware's line does anything, and its page of the look, chooses a layout and
# goes back, opens the page of the languages, chooses one and goes back, to the menu and home, then
# through the menu to the diagnostics, where neither a reading nor the title does anything, home
# from there by the house and in again, and home by that screen's own timeout -- and says, for each
# change a tap made, how long it took to reach the glass;
# each change of screen is a redraw a person asked for, so it goes out at once as a
# full refresh (docs/adr/0034-a-change-of-screen-is-a-full-refresh.md), and a choice as a
# partial one (docs/adr/0058-the-menu-and-the-look.md).
# A second run opens the history of a reading on the home screen, looks at another period, goes up
# to that reading's page and the others', chooses a unit there, and is taken home from a history by
# its own timeout (docs/adr/0062-the-history-of-the-readings.md).
# Content redraws within diagnostics stay partial (ADR 0038). A malformed
# --taps is refused before anything runs.
#
#   cmake -DSIMULATOR=<path> -DSCENARIOS=<dir> -P simulator_taps.cmake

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

execute_process(
    COMMAND ${SIMULATOR} --headless --duration 420 --wall-time 2026-10-16T12:00:00Z
            --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
            --scenario-env ${SCENARIOS}/normal_day.csv
            --taps "20:480,30;22:150,36;30:60,30;32:60,111;34:600,496;36:600,111;40:531,111;43:200,36;46:600,265;50:712,179;55:200,36;60:60,30;80:60,30;85:600,419;90:480,270;92:480,30;95:60,30;98:60,30;102:600,419"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run with taps failed (${result}):\n${out}")
endif()

# In this order: each a tap's, the last the timeout's, 300 s after the last tap.
set(expected
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 600,111: look next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] look \\(tap\\) latency_ms=[0-9]+"
    "\\[look\\] layout: climate, stored: ok"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 200,36: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 600,265: languages next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] languages \\(tap\\) latency_ms=[0-9]+"
    "\\[look\\] language: polish, stored: ok"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 200,36: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: home next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] tap at 600,419: diagnostics next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] diagnostics \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: home next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 60,30: menu next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] menu \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 600,419: diagnostics next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] diagnostics \\(tap\\) latency_ms=[0-9]+"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(timeout\\)")
expect_in_order("${out}" ${expected})

# A reading is no way into anything on the diagnostics, nor is a line's name, the firmware's line,
# or the title of any screen.
if(out MATCHES "tap at (480,270|150,36|60,111|600,496|480,30)")
    message(FATAL_ERROR "a tap on nothing changed the screen:\n${out}")
endif()

# No change of screen waited for the sensor cycle: none was ever held.
string(REGEX MATCHALL "\\[screen\\] [a-z]+ \\(tap\\) latency_ms=[0-9]+: ([0-9]+) waiting" waits "${out}")
foreach(w IN LISTS waits)
    if(NOT w MATCHES ": 0 waiting")
        message(FATAL_ERROR "a tap's screen waited for the loop: ${w}\n${out}")
    endif()
endforeach()

# Every change of screen is full: the eleven taps' and the timeout's.
string(REGEX MATCHALL "\\[policy\\] [a-z]+ +reason=request" requests "${out}")
string(REGEX REPLACE " +reason=request" "" requests "${requests}")
string(REPLACE "[policy] " "" requests "${requests}")
if(NOT requests STREQUAL "full;full;full;full;full;full;full;full;full;full;full;full")
    message(FATAL_ERROR "the changes of screen were \"${requests}\", not "
                        "full twelve times:\n${out}")
endif()

# --- a history ---------------------------------------------------------------------------

# CO2 on the home screen, a week, and up: its page, the sensors, the temperature's, a unit; its
# history, which nobody touches again.
execute_process(
    COMMAND ${SIMULATOR} --headless --duration 420 --wall-time 2026-10-16T12:00:00Z
            --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
            --scenario-env ${SCENARIOS}/normal_day.csv
            --taps "180:60,200;190:828,500;200:200,36;210:200,36;220:600,265;230:531,188;240:600,111"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run through the histories failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "\\[screen\\] tap at 60,200: history next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] history \\(tap\\) latency_ms=[0-9]+"
    "\\[screen\\] tap at 828,500: history next"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 200,36: sensor next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] tap at 200,36: sensors next"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] tap at 600,265: sensor next"
    "\\[policy\\] full     reason=request"
    "\\[look\\] temperature: fahrenheit, stored: ok"
    "\\[policy\\] partial  reason=status"
    "\\[screen\\] tap at 600,111: history next"
    "\\[policy\\] full     reason=request"
    "\\[policy\\] partial  reason=status"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] home \\(timeout\\)")
if(NOT out MATCHES "\\[history\\] ok, written on from sector 0 slot 2 now_ms=")
    message(FATAL_ERROR "the history has not said that it is kept:\n${out}")
endif()

execute_process(
    COMMAND ${SIMULATOR} --headless --duration 10
            --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv --taps "10:2000,10"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(result EQUAL 0 OR NOT out MATCHES "--taps: the tap \"10:2000,10\" is off the 960x540 panel")
    message(FATAL_ERROR "a tap off the panel was not refused (${result}):\n${out}")
endif()
