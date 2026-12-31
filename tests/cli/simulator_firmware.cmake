# SPDX-License-Identifier: Apache-2.0
#
# Firmware over the network (docs/adr/0067-firmware-over-the-network.md), over whole runs of the
# simulator, whose --firmware-script offers a newer one over the broker model and asks for it as Home
# Assistant does:
#
#   * Home Assistant's command installs it: every stage once, the command off the broker, and the
#     run over where the board would restart;
#   * the menu's page does: without an offer it has nothing to press, and with one a button; a
#     server that breaks off is a failure on the screen, which goes home from there, and another try
#     installs it;
#   * on a battery both the offer and the command wait for the next report, and the device stays
#     awake from then on;
#   * --firmware-script without the broker model, or malformed, is refused before anything runs.
#
#   cmake -DSIMULATOR=<path> -DSCENARIOS=<dir> -P simulator_firmware.cmake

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

set(common --headless --telemetry loopback
           --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
           --scenario-env ${SCENARIOS}/normal_day.csv)

# --- Home Assistant asks -----------------------------------------------------------------

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 400 --firmware-script "30:offer;60:install"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run that Home Assistant ends failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "no newer firmware is offered"
    "\\[firmware\\] script: offer now_ms=30000"
    "a newer firmware is offered version=v9.9.9 bytes=1748336 running=simulator"
    "\\[firmware\\] script: install now_ms=60000"
    "asked to install the firmware understood=true kept=false"
    "\\[firmware\\] v9.9.9 installing"
    "\\[policy\\] full     reason=request"
    "\\[screen\\] firmware_update \\(firmware\\)"
    "\\[firmware\\] v9.9.9 installed:[^\n]* now_ms=99000"
    "\\[policy\\] partial  reason=status"
    "\\[broker\\] homeair/simulator/firmware/install: 2 messages, nothing kept")

# Four steps of the fetching, the ten tenths written, the check and the restart, a redraw each, and
# nothing after them. That it fetches is the first frame, the full one.
string(REGEX REPLACE "^.*\\[screen\\] firmware_update" "" installing "${out}")
string(REGEX MATCHALL "\\[policy\\] partial  reason=status" stages "${installing}")
list(LENGTH stages count)
if(NOT count EQUAL 16 OR installing MATCHES "\\[policy\\] (full|partial +reason=[^s])")
    message(FATAL_ERROR "the stages of the installation took ${count} redraws, not 16:\n${out}")
endif()

# --- somebody at the screen ----------------------------------------------------------------

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 400
            --firmware-script "45:offer;46:broken;90:mended"
            --taps "30:60,30;35:907,36;38:240,155;40:480,480;55:480,480;100:60,30;105:907,36;107:240,155;110:480,480"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run that a tap ends failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "\\[screen\\] tap at 907,36: menu next"
    "\\[screen\\] tap at 240,155: firmware next"
    "\\[screen\\] firmware \\(tap\\)"
    "\\[firmware\\] script: offer"
    "\\[policy\\] partial  reason=status"
    "\\[firmware\\] v9.9.9 installing[^\n]* now_ms=55100"
    "\\[screen\\] tap at 480,480: firmware_update next"
    "\\[screen\\] firmware_update \\(firmware\\)"
    "\\[firmware\\] v9.9.9 failed: its server broke off"
    "\\[screen\\] home \\(timeout\\)"
    "\\[firmware\\] v9.9.9 installing[^\n]* now_ms=110100"
    "\\[firmware\\] v9.9.9 installed")
string(REGEX MATCHALL "tap at 480,480" pressed "${out}")
if(NOT pressed STREQUAL "tap at 480,480;tap at 480,480")
    message(FATAL_ERROR "the page did something with nothing offered:\n${out}")
endif()

# --- on a battery ----------------------------------------------------------------------------

execute_process(
    COMMAND ${SIMULATOR} ${common} --duration 9000 --power battery:3900
            --firmware-script "1000:offer;1200:install"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run on a battery failed (${result}):\n${out}")
endif()
expect_in_order("${out}"
    "\\[firmware\\] script: install now_ms=1200000"
    "\\[sleep\\] deep sleep"
    "\\[publish\\] state "
    "a newer firmware is offered version=v9.9.9"
    "asked to install the firmware understood=true kept=true"
    "\\[firmware\\] v9.9.9 installing"
    "\\[sleep\\] stays awake: screen"
    "\\[firmware\\] v9.9.9 installed")
string(REGEX REPLACE "^.*v9.9.9 installing" "" installing "${out}")
if(installing MATCHES "\\[sleep\\] deep sleep")
    message(FATAL_ERROR "the device slept in the middle of an installation:\n${out}")
endif()

# --- refused ---------------------------------------------------------------------------------

function(expect_refusal says)
    execute_process(
        COMMAND ${SIMULATOR} --headless --duration 10 ${ARGN}
                --scenario-co2 ${SCENARIOS}/co2_spike_meeting.csv
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
    if(result EQUAL 0 OR NOT out MATCHES "${says}")
        message(FATAL_ERROR "\"${ARGN}\" was not refused (${result}):\n${out}")
    endif()
endfunction()

expect_refusal("--firmware-script needs --telemetry" --firmware-script "5:offer")
expect_refusal("--firmware-script: .*bought" --telemetry loopback --firmware-script "5:bought")
