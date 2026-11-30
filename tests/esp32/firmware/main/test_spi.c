// M8: SPI master (circuit: tests/esp32/spi.sim1), ESP-IDF's spi_master on SPI2 with the
// Nano ESP32's SPI pins: SCK = GPIO48 (D13), MOSI = GPIO38 (D11), MISO = GPIO47 (D12),
// CS = GPIO21 (D10). MOSI is wired to MISO (loopback) and to a SimulIDE shift register
// (74HC595-like: DI = MOSI, clock = SCK) whose outputs Q0..Q7 come back on GPIO1..8.
#include <stdio.h>
#include <string.h>
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

void app_main(void)
{
    spi_bus_config_t bus = {
        .mosi_io_num = 38, .miso_io_num = 47, .sclk_io_num = 48,
        .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 64,
    };
    esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_DISABLED);
    test_report("spi_bus", err == ESP_OK, "spi_bus_initialize: %s", esp_err_to_name(err));

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = 1000000, .mode = 0, .spics_io_num = 21, .queue_size = 2,
    };
    spi_device_handle_t dev;
    spi_bus_add_device(SPI2_HOST, &devcfg, &dev);

    // Loopback, full duplex, interrupt driven
    uint8_t tx[16], rx[16] = {0};
    for (int i = 0; i < 16; i++) tx[i] = (uint8_t)(0x11 * i + 3);
    spi_transaction_t t = { .length = 16 * 8, .tx_buffer = tx, .rx_buffer = rx };
    err = spi_device_transmit(dev, &t);
    test_report("spi_loopback", err == ESP_OK && memcmp(tx, rx, 16) == 0,
                "%s, rx[0]=0x%02X rx[15]=0x%02X", esp_err_to_name(err), rx[0], rx[15]);

    // One byte into the shift register, polling
    for (int g = 1; g <= 8; g++) {
        gpio_reset_pin(g);
        gpio_set_direction(g, GPIO_MODE_INPUT);
    }
    uint8_t b = 0xA5;
    spi_transaction_t t2 = { .length = 8, .tx_buffer = &b };
    err = spi_device_polling_transmit(dev, &t2);
    vTaskDelay(1);
    uint8_t q = 0;
    for (int i = 0; i < 8; i++) q |= gpio_get_level(1 + i) << i;
    test_report("spi_shiftreg", err == ESP_OK && q == 0xA5, "shift register holds 0x%02X (sent 0x%02X)", q, b);
    printf("TEST done\n");
}
