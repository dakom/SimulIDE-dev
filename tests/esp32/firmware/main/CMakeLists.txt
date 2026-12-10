if(NOT DEFINED TEST)
    set(TEST gpio)
endif()
set(requires esp_driver_gpio esp_driver_uart esp_driver_ledc esp_driver_i2c esp_driver_spi esp_driver_rmt esp_driver_mcpwm esp_driver_pcnt
             esp_adc esp_timer freertos)
if("$ENV{SIMULIDE_TEST}" STREQUAL "wifi")
    list(APPEND requires esp_wifi esp_netif esp_event nvs_flash)
endif()
idf_component_register(
    SRCS "test_${TEST}.c" "report.c"
    INCLUDE_DIRS "."
    REQUIRES ${requires})
