# This file was automatically generated for projects
# without default 'CMakeLists.txt' file.

FILE(GLOB_RECURSE app_sources ${CMAKE_SOURCE_DIR}/src/*.*)

idf_component_register(SRCS ${app_sources}
                       REQUIRES esp_driver_spi esp_driver_gpio esp_adc esp_timer esp_rom esp_wifi esp_netif esp_event esp_http_server nvs_flash lwip)
