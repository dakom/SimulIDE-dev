// M1 input controls: a mechanical rotary encoder and a pushbutton, both bouncing, and a 5 V
// signal on a pin (circuit: tests/esp32/input.sim1). The circuit's scripts move the controls:
//
//   GPIO5, GPIO6  encoder A, B (C to GND), pull-ups, any-edge interrupts: quadrature decoding.
//                 Script: +5 detents at 500 ms, -2 at 700 ms, +1 at 800 ms (4 edges per
//                 detent, 10 ms per detent, contacts bounce 2 times within 300 us).
//   GPIO7         SET button to GND, pull-up, any-edge interrupt (so the trace shows the bounce),
//                 debounced by polling every 1 ms. Script: pressed 550-650 ms and 900-1000 ms,
//                 bounces 3 times within 2 ms.
//   GPIO10        tied to 5 V: SimulIDE must warn about it (checked by run_tests.py).
#include <stdio.h>
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define PIN_A   GPIO_NUM_5
#define PIN_B   GPIO_NUM_6
#define PIN_SET GPIO_NUM_7

static volatile int32_t quarters;    // Quadrature steps, + clockwise
static volatile uint32_t invalid;    // Both lines changed between two reads
static volatile uint8_t ab;

static void IRAM_ATTR on_encoder(void *arg)
{
    // Index old<<2 | new, states AB with 1 = open (pulled up). Clockwise A closes first:
    // 11 -> 01 -> 00 -> 10 -> 11. 2 marks an invalid jump (both lines changed).
    static const int8_t step[16] = { 0, -1, 1, 2, 1, 0, 2, -1, -1, 2, 0, 1, 2, 1, -1, 0 };
    uint8_t now = (gpio_get_level(PIN_A) << 1) | gpio_get_level(PIN_B);
    int8_t s = step[(ab << 2) | now];
    if (s == 2) invalid++;
    else quarters += s;
    ab = now;
}

static void IRAM_ATTR on_set(void *arg) {}   // Only so the trace logs its edges

static void wait_until_ms(int ms)
{
    while (esp_timer_get_time() < ms * 1000LL) vTaskDelay(1);
}

void app_main(void)
{
    gpio_config_t in = {
        .pin_bit_mask = (1ULL << PIN_A) | (1ULL << PIN_B) | (1ULL << PIN_SET),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    gpio_config(&in);
    ab = (gpio_get_level(PIN_A) << 1) | gpio_get_level(PIN_B);
    test_report("input_rest", ab == 3 && gpio_get_level(PIN_SET) == 1,
                "at rest A=%d B=%d SET=%d (expect 1 1 1: open, pulled up)", ab >> 1, ab & 1,
                gpio_get_level(PIN_SET));
    gpio_install_isr_service(0);
    gpio_isr_handler_add(PIN_A, on_encoder, NULL);
    gpio_isr_handler_add(PIN_B, on_encoder, NULL);
    gpio_isr_handler_add(PIN_SET, on_set, NULL);

    if (esp_timer_get_time() > 450000) {
        test_report("input_ready", false, "ready only at %lld ms, after the scripts start",
                    esp_timer_get_time() / 1000);
    }

    // SET: debounce by polling, a level counts once it has held for 5 ms
    int stable = 1, last = 1, held = 0, presses = 0;
    int32_t at[3] = { 0 };
    const int sample_ms[3] = { 650, 760, 1100 };
    int next = 0;
    while (next < 3) {
        int level = gpio_get_level(PIN_SET);
        if (level != last) { last = level; held = 0; }
        else if (++held >= 5 && level != stable) {
            stable = level;
            if (level == 0) presses++;
        }
        if (esp_timer_get_time() >= sample_ms[next] * 1000LL) at[next++] = quarters;
        vTaskDelay(1);
    }
    test_report("input_cw", at[0] == 20, "%ld quarter steps after +5 detents (expect 20)", (long)at[0]);
    test_report("input_ccw", at[1] == 12, "%ld quarter steps after -2 detents (expect 12)", (long)at[1]);
    test_report("input_net", at[2] == 16 && invalid == 0, "%ld quarter steps = %ld detents after +1, %lu invalid (expect 16, 4, 0)",
                (long)at[2], (long)(at[2] / 4), (unsigned long)invalid);
    test_report("input_set", presses == 2 && stable == 1, "%d debounced presses, released=%d (expect 2, 1)",
                presses, stable);
    printf("TEST done\n");
}
