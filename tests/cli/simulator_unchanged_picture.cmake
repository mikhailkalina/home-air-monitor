# SPDX-License-Identifier: Apache-2.0
#
# A redraw that draws what the glass shows already is done, not tried again
# (docs/adr/0044-how-a-redraw-ends.md), through the whole simulator; the core's
# own test is tests/unit/test_app_core.c. Humidity goes from 45.6 to 46.3 % and
# stays: over half its delta off for 15 minutes, so a redraw is due, but both
# draw "46 %", and with no wall clock the footer's time does not move. The loop
# once took that for a redraw that had not reached the panel, and made it again
# every second: 1,981 times before the tap below.
#
#   cmake -DSIMULATOR=<path> -DWORK=<dir> -P simulator_unchanged_picture.cmake

foreach(var SIMULATOR WORK)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} must be defined")
    endif()
endforeach()

file(REMOVE_RECURSE ${WORK})
file(MAKE_DIRECTORY ${WORK})
file(WRITE ${WORK}/env.csv
     "t_offset_s,temperature_c,humidity_rh,pressure_hpa,status\n"
     "0,22.1,45.6,1013.2,ok\n"
     "119,22.1,45.6,1013.2,ok\n"
     "120,22.1,46.3,1013.2,ok\n"
     "7200,22.1,46.3,1013.2,ok\n")

# A tap ten minutes before the end: the screen still answers.
execute_process(
    COMMAND ${SIMULATOR} --headless --duration 3600 --no-wall-time
            --scenario-env ${WORK}/env.csv --taps "3000:480,270"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the run failed (${result}):\n${out}")
endif()

string(REGEX MATCHALL "reason=[a-z0-9-]+" reasons "${out}")
# The tap's screen goes home by itself five minutes later.
set(expected "reason=first-frame;reason=settle;reason=request;reason=request")
if(NOT reasons STREQUAL expected)
    list(LENGTH reasons n)
    list(SUBLIST reasons 0 8 reasons)
    message(FATAL_ERROR "${n} redraws, ${reasons} the first of them, not ${expected}")
endif()
string(REGEX MATCHALL "partial refresh skipped" skipped "${out}")
list(LENGTH skipped n_skipped)
if(NOT n_skipped EQUAL 1)
    message(FATAL_ERROR "${n_skipped} redraws skipped, not the one:\n${out}")
endif()
message(STATUS "one redraw drew the same picture, and was not made again")
