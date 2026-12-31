# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.16)
set(IDF_TARGET "esp32s3")
set(EXTRA_COMPONENT_DIRS "$ENV{THYMOS_DEPS}/arduino" "$ENV{THYMOS_LFS}")
set(SDKCONFIG_DEFAULTS "boards/reve/sdkconfig.defaults")
set(PROJECT_VER "0.7.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Existing RevE bootloaders compare esp_app_desc_t.project_name during OTA.
project(arduino-lib-builder)
idf_component_get_property(core arduino COMPONENT_LIB)
target_compile_definitions(${core} PUBLIC ARDUINO_USB_MODE=1 ARDUINO_USB_CDC_ON_BOOT=1 BOARD_HAS_PSRAM ARDUINO_ESP32S3_DEV)
