# SPDX-License-Identifier: AGPL-3.0-only
idf_component_register(SRCS "tasks.cpp" INCLUDE_DIRS "." "../../sdk" "../../runtime" REQUIRES freertos esp_timer driver)
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu++17)
