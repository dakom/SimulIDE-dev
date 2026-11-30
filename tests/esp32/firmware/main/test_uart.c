// M5: serial (circuit: tests/esp32/uart.sim1).
//
//   printf          console on UART0 (GPIO43/44, IO_MUX) and USB-Serial/JTAG: the TEST lines
//                   themselves must show on both
//   UART1           ESP-IDF's interrupt-driven driver, TX on GPIO9 (D6) and RX on GPIO10 (D7)
//                   through the GPIO matrix, the two pins wired together in the circuit
#include <stdio.h>
#include <string.h>
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define PIN_TX GPIO_NUM_9
#define PIN_RX GPIO_NUM_10

void app_main(void)
{
    printf("TEST console hello from UART0 and USB\n");

    const uart_config_t cfg = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_driver_install(UART_NUM_1, 256, 0, 0, NULL, 0);
    uart_param_config(UART_NUM_1, &cfg);
    uart_set_pin(UART_NUM_1, PIN_TX, PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    const char *msg = "hello simulide, this is a loopback over the GPIO matrix";
    size_t len = strlen(msg);
    int64_t start = esp_timer_get_time();
    uart_write_bytes(UART_NUM_1, msg, len);

    char buf[128] = {0};
    int got = uart_read_bytes(UART_NUM_1, buf, len, pdMS_TO_TICKS(100));
    int64_t us = esp_timer_get_time() - start;
    // 10 bits per byte at 115200 baud: 86.8 us per byte
    int expect_us = (int)(len * 10 * 1000000LL / 115200);
    bool ok = got == (int)len && memcmp(buf, msg, len) == 0;
    test_report("uart_loopback", ok, "got %d of %d bytes \"%s\"", got, (int)len, buf);
    test_report("uart_timing", us >= expect_us && us < expect_us + 2000,
                "%lld us for %d bytes (line time %d us)", (long long)us, (int)len, expect_us);
    printf("TEST done\n");
}
