# SPDX-License-Identifier: Apache-2.0
#
# The card on the screens (docs/adr/0064-the-card-on-the-screen.md), over whole runs of the
# simulator:
#
#   * on USB: --card-script takes the card through its states, each once in the bar -- a [card]
#     line, and a redraw within the sensor cycle after it -- and then somebody gives it up on its
#     page and has it back: two taps to eject it, one to connect it, and rows written after that;
#   * without --record there is no card, and the bar says so from the first frame on;
#   * on a battery a card that was ejected stays so through the sleeps, whatever is put into the
#     slot;
#   * a malformed --card-script is refused before anything runs.
#
#   cmake -DSIMULATOR=<path> -DSCENARIOS=<dir> -DWORK=<dir> -P simulator_card.cmake

foreach(var SIMULATOR SCENARIOS WORK)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} must be defined")
    endif()
endforeach()
file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})

set(common --headless --wall-time 2026-10-16T12:00:00Z
           --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
           --scenario-env ${SCENARIOS}/normal_day.csv)

function(card_lines out text)
    string(REGEX MATCHALL "\\[card\\] [a-z-]+ now_ms=[0-9]+" lines "${text}")
    string(REPLACE "[card] " "" lines "${lines}")
    set(${out} "${lines}" PARENT_SCOPE)
endfunction()

function(expect_card_lines text)
    card_lines(lines "${text}")
    if(NOT lines STREQUAL "${ARGN}")
        message(FATAL_ERROR "the card's states were \"${lines}\", not \"${ARGN}\":\n${text}")
    endif()
endfunction()

# --- on USB ------------------------------------------------------------------------------

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 500 --power usb --record ${WORK}/usb
            --card-script "60:low;120:full;180:out;240:in;300:lent;360:unreadable;420:in"
            --taps "450:60,30;455:600,304;460:480,480;465:700,480;480:480,480"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run with a card failed (${result}):\n${out}")
endif()
# On the page a second passes with each request, which its own words say; the scripted finger
# lifts 100 ms after it came down.
expect_card_lines("${out}"
    "recording now_ms=0" "low now_ms=60000" "full now_ms=120000" "lost now_ms=180000"
    "recording now_ms=240000" "lent now_ms=300000" "unreadable now_ms=360000"
    "recording now_ms=420000" "ejected now_ms=466100" "searching now_ms=480100"
    "ready now_ms=481100" "recording now_ms=485000")
foreach(ms 60000 120000 180000 240000 300000 360000 420000)
    math(EXPR later "${ms} + 5000")
    if(NOT out MATCHES "\\[policy\\] [a-z]+ +reason=[a-z0-9-]+ +partials=[0-9]+ now_ms=(${ms}|${later})[ \n]")
        message(FATAL_ERROR "no redraw for the card's change at ${ms} ms:\n${out}")
    endif()
endforeach()
foreach(line "tap at 600,304: card next" "tap at 480,480: card_eject next" "tap at 700,480: card next"
             "tap at 480,480: card next")
    if(NOT out MATCHES "\\[screen\\] ${line}")
        message(FATAL_ERROR "expected \"${line}\" in:\n${out}")
    endif()
endforeach()
if(out MATCHES "partial refresh skipped")
    message(FATAL_ERROR "a redraw that changes nothing was asked for:\n${out}")
endif()
file(GLOB files ${WORK}/usb/data/*_scd4x_*.csv)
list(LENGTH files n)
if(n LESS 4)
    message(FATAL_ERROR "after each return a file of its own was to begin, not ${n} in all:\n${out}")
endif()

# --- without a card ------------------------------------------------------------------------

execute_process(COMMAND ${SIMULATOR} ${common} --duration 30
                RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
expect_card_lines("${out}" "absent now_ms=0")

# --- on a battery ---------------------------------------------------------------------------

# Ejected while USB is in; then an hour on the battery, a card put in meanwhile.
file(WRITE ${WORK}/usb_then_battery.csv 
     "t_offset_s,battery_percent,battery_mv,charging,status\n0,90,4200,1,ok\n60,80,3900,0,ok\n")
execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 3660 --record ${WORK}/battery
            --power profile:${WORK}/usb_then_battery.csv
            --card-script "600:out;1800:in"
            --taps "30:60,30;35:600,304;40:480,480;45:700,480;50:60,30"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run on a battery failed (${result}):\n${out}")
endif()
card_lines(lines "${out}")
list(GET lines -1 last)
if(NOT last STREQUAL "ejected now_ms=46100" OR NOT out MATCHES "\\[sleep\\] summary: [1-9][0-9]* deep sleeps")
    message(FATAL_ERROR "an ejected card did not stay so through the sleeps: \"${lines}\"\n${out}")
endif()

# --- refused -----------------------------------------------------------------------------

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 10 --record ${WORK}/refused --card-script "10:gone"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(result EQUAL 0 OR NOT out MATCHES "--card-script: a change is <seconds>:in or .* or <seconds>:lent, not \"10:gone\"")
    message(FATAL_ERROR "a word the card does not know was not refused (${result}):\n${out}")
endif()
execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 10 --card-script "10:out"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(result EQUAL 0 OR NOT out MATCHES "--card-script needs --record")
    message(FATAL_ERROR "a card's script without a card was not refused (${result}):\n${out}")
endif()
