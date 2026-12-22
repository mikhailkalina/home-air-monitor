# SPDX-License-Identifier: Apache-2.0
#
# A number a host program cannot read ends it with a message naming the option
# and what was given, before anything runs (platform/host/host_args.h).
#
#   cmake -DPROGRAM=<path> "-DWHOLE=<option>;..." "-DPOSITIVE=<option>;..."
#         -P bad_numbers.cmake
#
# WHOLE are the options that take whole seconds, POSITIVE those that take a
# number greater than 0.

foreach(var PROGRAM WHOLE POSITIVE)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "${var} must be defined")
    endif()
endforeach()

function(refused option value)
    # A program that takes the number would run: headless, and not for long.
    execute_process(COMMAND ${PROGRAM} --headless ${option} ${value} TIMEOUT 10
                    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 2 OR NOT err MATCHES "${option} [^\n]*, not ${value}\n")
        message(FATAL_ERROR "${option} ${value}: not refused as it should be (${result}):\n"
                            "${out}${err}")
    endif()
endfunction()

foreach(option IN LISTS WHOLE)
    refused(${option} abc)
    refused(${option} 6o0)
    refused(${option} -5)
endforeach()
foreach(option IN LISTS POSITIVE)
    refused(${option} abc)
    refused(${option} 2x)
    refused(${option} 0)
endforeach()
