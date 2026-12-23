#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
#
# Proves scripts/check_sources.sh's include check (section 2) reports exactly
# the violations in scripts/tests/fixtures/includes/: every line of its
# violations files and nothing of the files beside them, which hold what each
# layer may include. A check that has never been seen to fail is not known to
# work, and one that fires on more than it should gets ignored.
#
# Run locally with: ./scripts/tests/test_include_check.sh

set -uo pipefail
cd "$(dirname "$0")/../.."

red()  { printf '\033[31m%s\033[0m\n' "$*"; }
green(){ printf '\033[32m%s\033[0m\n' "$*"; }

# Sourcing rather than executing: the guard at the bottom of check_sources.sh
# skips the real run and just loads its functions into this shell.
# shellcheck source=../check_sources.sh
source scripts/check_sources.sh

FIXTURE="scripts/tests/fixtures/includes"
hac_populate_dirs "$FIXTURE"

# "<file> <the include>", comments and spacing after it left out.
EXPECTED='core/app/violations.c # include <stdlib.h>
core/app/violations.c #include "../platform/someboard/adp_i2c.h"
core/app/violations.c #include "adp_i2c.h"
core/app/violations.c #include "app/allowed.c"
core/app/violations.c #include "driver/gpio.h"
core/app/violations.c #include "freertos/FreeRTOS.h"
core/app/violations.c #include "somechip.h"
core/app/violations.c #include "stdio.h"
core/app/violations.c #include <SDL2/SDL.h>
core/app/violations.c #include <esp_timer.h>
core/app/violations.c #include <pthread.h>
core/app/violations.c #include <stdio.h>
core/app/violations.c #include <sys/time.h>
core/app/violations.c #include <time.h>
core/app/violations.c #include PLATFORM_HEADER
core/app/violations.c #include<stdio.h>
core/app/violations.c #include_next <stdint.h>
core/domain/violations.c #include "app/thing.h"
core/domain/violations.c #include "port_clock.h"
core/newcomer/violations.c #include "domain/measurement.h"
core/newcomer/violations.c #include "newcomer/newcomer.h"
core/newcomer/violations.c #include "port_clock.h"
core/recording/violations.c #include "app/thing.h"
core/ui/font.generated.c #include <stdlib.h>
core/ui/violations.c #include "app/thing.h"
core/ui/violations.c #include "recording/recorder.h"
drivers/somechip/violations.c # include <stdio.h>
drivers/somechip/violations.c #include "SDL2/SDL.h"
drivers/somechip/violations.c #include "adp_i2c.h"
drivers/somechip/violations.c #include "bsec_iaq.h"
drivers/somechip/violations.c #include "driver/i2c_master.h"
drivers/somechip/violations.c #include "freertos/FreeRTOS.h"
drivers/somechip/violations.c #include "frame/framebuffer.h"
drivers/somechip/violations.c #include <esp_log.h>
drivers/somechip/violations.c #include <time.h>
ports/port_violations.h #include "app/thing.h"
ports/port_violations.h #include "esp_err.h"'

STATUS=0

actual=$(include_violations | sed -E "s|^$FIXTURE/||; s|: [0-9]+:| |; s|[[:space:]]*//.*||")
if difference=$(diff <(printf '%s\n' "$EXPECTED" | LC_ALL=C sort) \
                     <(printf '%s\n' "$actual" | LC_ALL=C sort)); then
    green "flagged exactly the $(printf '%s\n' "$EXPECTED" | wc -l) violations of the fixture"
else
    red "not the violations expected ('<' should be flagged and is not, '>' is and should not be):"
    printf '%s\n' "$difference" | grep '^[<>]' | sed 's/^/  /'
    STATUS=1
fi

# The section itself: a finding must fail the run and say which file.
if output=$(run_checks); then
    red "run_checks succeeded on a tree with violations"
    STATUS=1
elif ! grep -q 'core/app/violations\.c: 6:#include <stdio\.h>' <<< "$output"; then
    red "run_checks failed without naming the violation:"
    printf '%s\n' "$output" | sed 's/^/  /'
    STATUS=1
else
    green "run_checks fails and names the violations"
fi

if [ $STATUS -eq 0 ]; then
    green "include check fixture test: OK"
else
    red "include check fixture test: FAILED"
fi
exit $STATUS
