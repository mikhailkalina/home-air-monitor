// SPDX-License-Identifier: Apache-2.0
//
// What sdkconfig.defaults gives the firmware, as far as the files under test
// ask.

#ifndef HAC_TESTS_SUPPORT_FAKE_RTOS_SDKCONFIG_H
#define HAC_TESTS_SUPPORT_FAKE_RTOS_SDKCONFIG_H

#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1
#define CONFIG_IDF_FIRMWARE_CHIP_ID 0x0009  // the ESP32-S3's

#endif  // HAC_TESTS_SUPPORT_FAKE_RTOS_SDKCONFIG_H
