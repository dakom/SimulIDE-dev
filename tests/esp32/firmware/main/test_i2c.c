// M7: I2C master (circuit: tests/esp32/i2c.sim1): ESP-IDF's i2c_master driver talks to
// SimulIDE's PCF8574 ("I2C to Parallel", address 0x20) on SDA = GPIO11 (A4), SCL = GPIO12 (A5),
// with the internal pull-ups, at 100 kHz.
#include <stdio.h>
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

void app_main(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = 11, .scl_io_num = 12,
        .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus;
    esp_err_t err = i2c_new_master_bus(&bus_cfg, &bus);
    test_report("i2c_bus", err == ESP_OK, "i2c_new_master_bus: %s", esp_err_to_name(err));

    i2c_device_config_t dev_cfg = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x20, .scl_speed_hz = 100000 };
    i2c_master_dev_handle_t pcf;
    i2c_master_bus_add_device(bus, &dev_cfg, &pcf);

    err = i2c_master_probe(bus, 0x20, 100);
    test_report("i2c_probe", err == ESP_OK, "probe 0x20: %s", esp_err_to_name(err));
    err = i2c_master_probe(bus, 0x27, 100);
    test_report("i2c_nack", err == ESP_ERR_NOT_FOUND, "probe 0x27 (nobody): %s", esp_err_to_name(err));

    uint8_t out = 0xA5, in = 0;
    int64_t t0 = esp_timer_get_time();
    err = i2c_master_transmit(pcf, &out, 1, 100);
    int64_t us = esp_timer_get_time() - t0;
    test_report("i2c_write", err == ESP_OK, "write 0x%02X: %s in %lld us", out, esp_err_to_name(err), (long long)us);

    err = i2c_master_receive(pcf, &in, 1, 100);
    test_report("i2c_read", err == ESP_OK && in == 0xA5, "read back 0x%02X: %s", in, esp_err_to_name(err));

    out = 0x3C;
    uint8_t in2[2] = {0};
    err = i2c_master_transmit_receive(pcf, &out, 1, in2, 2, 100);
    test_report("i2c_wr_rd", err == ESP_OK && in2[0] == 0x3C && in2[1] == 0x3C,
                "write 0x3C then read 0x%02X 0x%02X: %s", in2[0], in2[1], esp_err_to_name(err));
    printf("TEST done\n");
}
