# SPDX-License-Identifier: AGPL-3.0-only
set(fw "${CMAKE_CURRENT_LIST_DIR}/..")
idf_component_register(
    SRCS "../src/main.cpp" "../src/gen2_board.cpp" "../src/gen2_modules.cpp"
         "../lib/BoschBMI270/bmi2.c" "../lib/BoschBMI270/bmi270.c"
         "../lib/BME68x/bme68x.c" "../lib/VL53L1X/VL53L1X.cpp"
    INCLUDE_DIRS "../src" "../sdk" "../drivers" "../services" "../protocol" "../runtime"
                 "../lib/BoschBMI270" "../lib/BME68x" "../lib/VL53L1X" "$ENV{THYMOS_DEPS}/json"
    REQUIRES arduino esp_littlefs thymos esp_http_client esp-tls esp_websocket_client esp_https_ota nvs_flash mbedtls app_update
)
target_compile_definitions(${COMPONENT_LIB} PRIVATE GEN2_REVE GEN2_HEARTBEAT_BENCH THYMOS_IDF)
target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17>)
add_custom_target(thymos_assets
    COMMAND "${PYTHON}" "${fw}/tools/embed_channel_editor.py"
    WORKING_DIRECTORY "${fw}" VERBATIM)
add_dependencies(${COMPONENT_LIB} thymos_assets)
