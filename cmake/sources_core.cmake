# SPDX-License-Identifier: Apache-2.0
#
# THE source list for core/. It is included by both the host build
# (root CMakeLists.txt) and the ESP-IDF build
# (apps/firmware_esp32/components/hac_core/CMakeLists.txt), so a file added
# here reaches both and the two builds cannot drift apart.
#
# Never copy these paths into a component CMakeLists.txt.
#
# The includer must define HAC_ROOT as the absolute path of the repository root.

if(NOT DEFINED HAC_ROOT)
    message(FATAL_ERROR "HAC_ROOT must be set before including sources_core.cmake")
endif()

set(HAC_CORE_SOURCES
    ${HAC_ROOT}/core/domain/air_quality.c
    ${HAC_ROOT}/core/domain/civil_time.c
    ${HAC_ROOT}/core/domain/measurement.c
    ${HAC_ROOT}/core/app/app_core.c
    ${HAC_ROOT}/core/app/battery_gauge.c
    ${HAC_ROOT}/core/app/diagnostics_facts.c
    ${HAC_ROOT}/core/app/duty_cycle.c
    ${HAC_ROOT}/core/app/persisted_state.c
    ${HAC_ROOT}/core/app/power_policy.c
    ${HAC_ROOT}/core/app/power_status.c
    ${HAC_ROOT}/core/app/link_hold.c
    ${HAC_ROOT}/core/app/screen_controller.c
    ${HAC_ROOT}/core/app/tap.c
    ${HAC_ROOT}/core/app/update_policy.c
    ${HAC_ROOT}/core/config/look.c
    ${HAC_ROOT}/core/config/settings.c
    ${HAC_ROOT}/core/frame/framebuffer.c
    ${HAC_ROOT}/core/recording/log_file.c
    ${HAC_ROOT}/core/recording/record_files.c
    ${HAC_ROOT}/core/recording/record_format.c
    ${HAC_ROOT}/core/recording/record_writer.c
    ${HAC_ROOT}/core/recording/recorder.c
    ${HAC_ROOT}/core/reporting/ha_discovery.c
    ${HAC_ROOT}/core/reporting/json_writer.c
    ${HAC_ROOT}/core/reporting/mqtt_payload.c
    ${HAC_ROOT}/core/reporting/publish_policy.c
    ${HAC_ROOT}/core/reporting/reporter.c
    ${HAC_ROOT}/core/reporting/topics.c
    ${HAC_ROOT}/core/sensing/sensor_manager.c
    ${HAC_ROOT}/core/text/text_append.c
    ${HAC_ROOT}/core/text/utf8.c
    ${HAC_ROOT}/core/ui/diagnostics_view.c
    ${HAC_ROOT}/core/ui/gfx.c
    ${HAC_ROOT}/core/ui/home_layouts.c
    ${HAC_ROOT}/core/ui/ink.c
    ${HAC_ROOT}/core/ui/view_model.c
    ${HAC_ROOT}/core/ui/screen_battery_empty.c
    ${HAC_ROOT}/core/ui/screen_diagnostics.c
    ${HAC_ROOT}/core/ui/screen_firmware_update.c
    ${HAC_ROOT}/core/ui/screen_home.c
    ${HAC_ROOT}/core/ui/screen_menu.c
    ${HAC_ROOT}/core/ui/theme_ordinary.c
    ${HAC_ROOT}/core/ui/fonts/font.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_16.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_32.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_40.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_48.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_digits_88.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_digits_108.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_digits_116.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_digits_200.generated.c
    ${HAC_ROOT}/core/ui/icons/icons_ordinary.generated.c
)

# core/ resolves headers as "domain/measurement.h", ports/ as "port_clock.h".
set(HAC_CORE_INCLUDES
    ${HAC_ROOT}/core
    ${HAC_ROOT}/ports
)
