# SPDX-License-Identifier: Apache-2.0
#
# The simulated device on a battery, from the command line (--power battery,
# docs/adr/0051-what-survives-a-deep-sleep.md, 0052-the-battery-policy.md): most of an
# hour of still air is twelve deep sleeps and one first frame, in both sensor modes, and a
# touch in between goes nowhere, which the glass says from before the first sleep; the
# settings; a report for each session; the cell that runs down by a profile, and USB that
# wakes the device; and what is refused.

file(WRITE ${WORK_DIR}/still_air.csv
     "t_offset_s,temperature_c,humidity_rh,pressure_hpa,co2_ppm,gas_res_ohm,status\n"
     "0,22,45,1013,600,180000,ok\n")

function(simulate out)
    execute_process(
        COMMAND ${SIMULATOR} --headless --wall-time 2026-12-23T10:00:00Z
                --scenario-co2 ${WORK_DIR}/still_air.csv
                --scenario-env ${WORK_DIR}/still_air.csv ${ARGN}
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

function(expect text pattern what)
    if(NOT text MATCHES "${pattern}")
        message(FATAL_ERROR "${what}: no \"${pattern}\"\n${text}")
    endif()
endfunction()

function(refuse pattern)
    execute_process(
        COMMAND ${SIMULATOR} --headless --scenario-env ${SCENARIOS}/normal_day.csv ${ARGN}
        OUTPUT_QUIET ERROR_VARIABLE err RESULT_VARIABLE status)
    if(NOT status EQUAL 2 OR NOT err MATCHES "${pattern}")
        message(FATAL_ERROR "${ARGN}: status ${status}, not refused with \"${pattern}\": ${err}")
    endif()
endfunction()

foreach(sensors IN ITEMS replay fake-i2c)
    simulate(text --duration 3500 --sensors ${sensors} --power battery:3900 --dynamic off
             --taps "100:60,30")
    expect_count("${text}" "reason=first-frame" 1 "${sensors}: first frames")
    expect_count("${text}" "\\[sleep\\] stays awake" 0 "${sensors}: reasons to stay awake")
    expect_count("${text}" "the device is asleep" 1 "${sensors}: touches lost")
    expect_count("${text}" "rect=642,11 36x35" 1 "${sensors}: the touch sign taken off, once")
    expect_count("${text}" "\\[screen\\]" 0 "${sensors}: changes of screen")
    expect_count("${text}" "\\[pace\\]" 0 "${sensors}: extra measurements")
    expect("${text}" "\\[sleep\\] summary: 1[23] deep sleeps, 3[45][0-9][0-9] of 3500 s asleep"
           "${sensors}: asleep for most of the hour")
    expect("${text}" "summary: 3500 s, 1[12] wakes, 1[23] CO2 and 12 air measurements, 0 looks"
           "${sensors}: what the battery was spent on")
endforeach()

# The menu, before the first sleep. Left alone it goes home after a minute, without the touch
# sign and straight to sleep; closed by a tap, touch goes on for ten seconds and then the
# sign goes (docs/adr/0058-the-menu-and-the-look.md).
simulate(text --duration 200 --power battery:3900 --taps "4:60,30")
expect("${text}" "\\[screen\\] home \\(timeout\\)\n\\[sleep\\] deep sleep now_ms=64100 "
       "asleep as soon as the menu left alone has gone")
expect_count("${text}" "rect=642,11 36x35" 0 "a redraw for the touch sign alone")
simulate(text --duration 200 --power battery:3900 --taps "4:60,30\;14:60,30")
expect("${text}" "home \\(tap\\).*rect=642,11 36x35.*\\[sleep\\] deep sleep now_ms=2[0-9][0-9][0-9][0-9] "
       "ten seconds more after the menu was closed, and the sign taken off")
expect_count("${text}" "rect=642,11 36x35" 1 "the touch sign taken off, once")

# The card through a dozen sleeps: one file a sensor, the rows' times on one clock
# (docs/adr/0053-deep-sleep-on-the-board.md).
file(REMOVE_RECURSE ${WORK_DIR}/card)
simulate(text --duration 3500 --power battery:3900 --record ${WORK_DIR}/card)
expect("${text}" "recorded 2[45] rows, [0-9]+ bytes, 0 dropped" "the rows counted over the sleeps")
file(GLOB files RELATIVE ${WORK_DIR}/card/data ${WORK_DIR}/card/data/*)
if(NOT files STREQUAL "2026-12-23_bme68x.csv;2026-12-23_scd4x.csv")
    message(FATAL_ERROR "not one file a sensor: ${files}")
endif()
foreach(file IN LISTS files)
    file(READ ${WORK_DIR}/card/data/${file} rows)
    expect_count("${rows}" "t_offset_s" 1 "${file}: headers")
    expect("${rows}" "\n0[.,].*\n300[.,].*\n3300[.,]" "${file}: an hour's times")
endforeach()

# Every ten minutes, and the looks in between, which are there unless they are put off.
simulate(text --duration 3500 --power battery:3900 --interval 600)
expect("${text}" "CO2 every 600 s, looks on" "the settings")
expect("${text}" " 6 CO2 and 12 air measurements, 30 looks" "the settings' day")

# A session for each report, the first with the discovery, and no will.
simulate(text --duration 7000 --power battery:3900 --telemetry loopback)
expect_count("${text}" "online, [1-9][0-9]* discovery configs" 1 "sessions with the discovery")
expect("${text}" "homeair/simulator/state: 2 messages" "the first report and the hour's")
expect("${text}" "\\[broker\\] 0 wills published, 2 sessions" "sessions")

# An empty cell: one last frame that says so, and a sleep with no end but USB, which wakes the
# device at once and brings the home screen back (docs/adr/0054-the-cut-off.md).
file(WRITE ${WORK_DIR}/empty_cell.csv
     "t_offset_s,battery_percent,battery_mv,charging,status\n"
     "0,5,3550,0,ok\n600,0,3400,0,ok\n9000,0,3400,0,ok\n9001,5,3900,1,ok\n")
simulate(text --duration 9100 --power profile:${WORK_DIR}/empty_cell.csv --telemetry loopback)
expect("${text}" "\\[power\\] low, .*\\[power\\] critical, 3400 mV" "the cell's modes")
expect("${text}" "critical, .*\\[policy\\] full .*\\[screen\\] battery_empty \\(supply\\)"
       "the last frame")
expect("${text}" "battery_empty \\(supply\\)\n\\[sleep\\] deep sleep now_ms=[0-9]+ until USB comes"
       "nothing after it")
expect("${text}" "until USB comes\n\\[power\\] usb, 3900 mV now_ms=900[01]000" "USB's wake")
expect("${text}" "usb, 3900 mV.*\\[screen\\] home \\(supply\\)" "the home screen after it")
expect_count("${text}" "\\[screen\\]" 2 "changes of screen")

# On USB nothing sleeps and nothing is counted.
simulate(text --duration 1200 --power usb)
expect_count("${text}" "\\[sleep\\]|\\[battery\\]|\\[power\\]" 0 "a battery's lines on USB")

refuse("--interval must be 60 to 600 whole seconds" --power battery:3900 --interval 59)
refuse("--interval must be 60 to 600 whole seconds" --power battery:3900 --interval 5m)
refuse("they need --power" --dynamic off)
refuse("--dynamic must be on or off, not 300" --power battery:3900 --dynamic 300)
refuse("--power must be usb" --power battery:full)
refuse("the header is not" --power profile:${SCENARIOS}/normal_day.csv)
