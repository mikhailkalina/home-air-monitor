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
    ${HAC_ROOT}/core/domain/crc32.c
    ${HAC_ROOT}/core/domain/firmware.c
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
    ${HAC_ROOT}/core/frame/framebuffer.c
    ${HAC_ROOT}/core/history/history.c
    ${HAC_ROOT}/core/history/history_log.c
    ${HAC_ROOT}/core/history/history_series.c
    ${HAC_ROOT}/core/recording/card_status.c
    ${HAC_ROOT}/core/recording/log_file.c
    ${HAC_ROOT}/core/recording/record_files.c
    ${HAC_ROOT}/core/recording/record_format.c
    ${HAC_ROOT}/core/recording/record_writer.c
    ${HAC_ROOT}/core/recording/recorder.c
    ${HAC_ROOT}/core/reporting/firmware_offers.c
    ${HAC_ROOT}/core/reporting/ha_discovery.c
    ${HAC_ROOT}/core/reporting/json_writer.c
    ${HAC_ROOT}/core/reporting/mqtt_payload.c
    ${HAC_ROOT}/core/reporting/publish_policy.c
    ${HAC_ROOT}/core/reporting/reporter.c
    ${HAC_ROOT}/core/reporting/topics.c
    ${HAC_ROOT}/core/sensing/sensor_manager.c
    ${HAC_ROOT}/core/text/text_append.c
    ${HAC_ROOT}/core/text/utf8.c
    ${HAC_ROOT}/core/ui/bar_signs.c
    ${HAC_ROOT}/core/ui/button.c
    ${HAC_ROOT}/core/ui/card_view.c
    ${HAC_ROOT}/core/ui/diagnostics_view.c
    ${HAC_ROOT}/core/ui/firmware_view.c
    ${HAC_ROOT}/core/ui/gfx.c
    ${HAC_ROOT}/core/ui/home_layouts.c
    ${HAC_ROOT}/core/ui/icon.c
    ${HAC_ROOT}/core/ui/ink.c
    ${HAC_ROOT}/core/ui/languages.c
    ${HAC_ROOT}/core/ui/menu_parts.c
    ${HAC_ROOT}/core/ui/network_view.c
    ${HAC_ROOT}/core/ui/qr_code.c
    ${HAC_ROOT}/core/ui/setup_form.c
    ${HAC_ROOT}/core/ui/view_model.c
    ${HAC_ROOT}/core/ui/graph_stretch.c
    ${HAC_ROOT}/core/ui/graph_view.c
    ${HAC_ROOT}/core/ui/screen_battery_empty.c
    ${HAC_ROOT}/core/ui/screen_card.c
    ${HAC_ROOT}/core/ui/screen_diagnostics.c
    ${HAC_ROOT}/core/ui/screen_firmware.c
    ${HAC_ROOT}/core/ui/screen_firmware_update.c
    ${HAC_ROOT}/core/ui/screen_home.c
    ${HAC_ROOT}/core/ui/screen_languages.c
    ${HAC_ROOT}/core/ui/screen_look.c
    ${HAC_ROOT}/core/ui/screen_sensors.c
    ${HAC_ROOT}/core/ui/screen_sensor.c
    ${HAC_ROOT}/core/ui/screen_history.c
    ${HAC_ROOT}/core/ui/screen_menu.c
    ${HAC_ROOT}/core/ui/screen_network.c
    ${HAC_ROOT}/core/ui/fonts/font.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_16.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_32.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_40.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_48.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_dejavu_sans_digits_88.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_30.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_32.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_36.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_38.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_40.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_42.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_text_48.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_value_30.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_diag_30.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_written_56.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_28.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_30.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_33.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_35.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_37.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_unit_39.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_108.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_112.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_118.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_150.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_162.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_digits_172.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_narrow_82.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_time_40.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_seconds_28.generated.c
    ${HAC_ROOT}/core/ui/fonts/font_roboto_percent_28.generated.c
    ${HAC_ROOT}/core/ui/icons/home_icons.generated.c
)

# core/ resolves headers as "domain/measurement.h", ports/ as "port_clock.h".
set(HAC_CORE_INCLUDES
    ${HAC_ROOT}/core
    ${HAC_ROOT}/ports
)
