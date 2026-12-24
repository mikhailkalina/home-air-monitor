// SPDX-License-Identifier: Apache-2.0
//
// On-target check of what no host can say: the button's pad reads as not pressed when it
// is the RTC's, as ESP-IDF makes it for a deep sleep that the button is to end
// (docs/adr/0053-deep-sleep-on-the-board.md). First the pad with the pulls a power-on
// leaves it, whose level falls -- how soon is printed, for docs/hardware/board_log.md --
// then with board_button_pull_up_asleep(). Built into the test app with
//
//   cd apps/firmware_esp32/test_app && idf.py -T hac_platform build
//
// The button is not to be touched meanwhile.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "unity.h"

#include "board_button.h"
#include "board_config.h"

#define PAD ((gpio_num_t)BOARD_BUTTON_GPIO)

// CHOICE: several times what R8 and C13 take, 0.47 s by the schematic.
#define WATCH_MS 3000u

// The pad as an RTC input: how long it reads high, WATCH_MS if to the end.
static uint32_t high_for_ms(void)
{
    TEST_ASSERT_EQUAL(ESP_OK, rtc_gpio_init(PAD));
    TEST_ASSERT_EQUAL(ESP_OK, rtc_gpio_set_direction(PAD, RTC_GPIO_MODE_INPUT_ONLY));
    uint32_t ms = 0u;
    while (ms < WATCH_MS && rtc_gpio_get_level(PAD) != 0u) {
        vTaskDelay(1);
        ms += portTICK_PERIOD_MS;
    }
    return ms;
}

// The pad a GPIO again, and C13 charged.
static void give_back(void)
{
    TEST_ASSERT_EQUAL(ESP_OK, board_button_init());
    vTaskDelay(pdMS_TO_TICKS(WATCH_MS));
}

TEST_CASE("the button's pad stays high as a deep sleep has it", "[board][button]")
{
    give_back();
    TEST_ASSERT_FALSE_MESSAGE(board_button_pressed(), "the button is held down");

    (void)rtc_gpio_pullup_dis(PAD);
    (void)rtc_gpio_pulldown_en(PAD);
    const uint32_t by_default_ms = high_for_ms();
    give_back();

    TEST_ASSERT_EQUAL(ESP_OK, board_button_pull_up_asleep());
    const uint32_t pulled_up_ms = high_for_ms();
    give_back();

    printf("board_button pad high for, ms: %lu with the default pulls, %lu pulled up, of %u\n",
           (unsigned long)by_default_ms, (unsigned long)pulled_up_ms, WATCH_MS);
    TEST_ASSERT_EQUAL_UINT32(WATCH_MS, pulled_up_ms);
}
