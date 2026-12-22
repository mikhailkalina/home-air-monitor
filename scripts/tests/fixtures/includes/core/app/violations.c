// SPDX-License-Identifier: Apache-2.0
//
// What a file in core/ may not include, each line to be flagged. The
// deny-list this check replaced let ten of them through.

#include <stdio.h>
#include<stdio.h>
# include <stdlib.h>
#include <time.h>
#include <sys/time.h>
#include <pthread.h>
#include <esp_timer.h>
#include <SDL2/SDL.h>
#include "stdio.h"
#include "freertos/FreeRTOS.h"
#include "driver/gpio.h"
#include "adp_i2c.h"   // exists, under platform/
#include "somechip.h"  // exists, under drivers/
#include "../platform/someboard/adp_i2c.h"
#include "app/allowed.c"
#include PLATFORM_HEADER
#include_next <stdint.h>
