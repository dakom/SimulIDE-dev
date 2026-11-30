// M3 and M4: GPIO output, GPIO input and GPIO interrupts (circuit: tests/esp32/gpio.sim1).
//
//   GPIO48 (D13, the LED)  output, toggled 3 times, 100 ms apart
//   GPIO5  (D2)            input with pull-up, driven by a 10 Hz clock: count its edges by polling
//   GPIO6  (D3)            input, driven by a 1 kHz clock: falling-edge interrupt
//   GPIO7  (D4)            output, the interrupt handler toggles it: the trace shows the latency
#include <stdio.h>
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define PIN_LED   GPIO_NUM_48
#define PIN_POLL  GPIO_NUM_5
#define PIN_IRQ   GPIO_NUM_6
#define PIN_ECHO  GPIO_NUM_7

static volatile uint32_t irq_count;
static volatile bool echo;

static void IRAM_ATTR on_falling(void *arg)
{
    echo = !echo;
    gpio_set_level(PIN_ECHO, echo);
    irq_count++;
}

void app_main(void)
{
    // Output
    gpio_reset_pin(PIN_LED);
    gpio_set_direction(PIN_LED, GPIO_MODE_OUTPUT);
    for (int i = 0; i < 3; i++) {
        gpio_set_level(PIN_LED, 1);
        vTaskDelay(pdMS_TO_TICKS(100));
        gpio_set_level(PIN_LED, 0);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    test_report("gpio_out", true, "GPIO48 toggled (see trace)");

    // Input by polling: a 10 Hz square wave has 2 edges every 100 ms
    gpio_config_t in = {
        .pin_bit_mask = 1ULL << PIN_POLL,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&in);
    int last = gpio_get_level(PIN_POLL);
    int edges = 0;
    int64_t end = esp_timer_get_time() + 500000;
    while (esp_timer_get_time() < end) {
        int level = gpio_get_level(PIN_POLL);
        if (level != last) {
            edges++;
            last = level;
        }
        vTaskDelay(1);
    }
    test_report("gpio_in", edges >= 9 && edges <= 11, "%d edges in 500 ms (expect 10)", edges);

    // Interrupt: a 1 kHz clock has 1 falling edge per ms
    gpio_reset_pin(PIN_ECHO);
    gpio_set_direction(PIN_ECHO, GPIO_MODE_OUTPUT);
    gpio_config_t irq = {
        .pin_bit_mask = 1ULL << PIN_IRQ,
        .mode = GPIO_MODE_INPUT,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    gpio_config(&irq);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(PIN_IRQ, on_falling, NULL);
    irq_count = 0;
    vTaskDelay(pdMS_TO_TICKS(200));
    uint32_t n = irq_count;
    gpio_isr_handler_remove(PIN_IRQ);
    test_report("gpio_irq", n >= 198 && n <= 202, "%lu interrupts in 200 ms (expect 200)", (unsigned long)n);

    printf("TEST done\n");
}
