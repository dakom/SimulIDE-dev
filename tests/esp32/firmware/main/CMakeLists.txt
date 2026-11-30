if(NOT DEFINED TEST)
    set(TEST gpio)
endif()
idf_component_register(
    SRCS "test_${TEST}.c" "report.c"
    INCLUDE_DIRS "."
    REQUIRES esp_driver_gpio esp_driver_uart esp_driver_ledc esp_driver_i2c esp_driver_spi esp_driver_rmt
             esp_adc esp_timer freertos)
