// PCNT (circuit: tests/esp32/pcnt.sim1): ESP-IDF's pcnt driver decodes the mechanical encoder
// on GPIO5 (A) and GPIO6 (B) in hardware, x4 quadrature as in Espressif's rotary encoder
// example: limits +-8 with accum_count (so the count runs past them; the limits need watch
// points for that), a 1 us glitch filter and a watch point at 4.
// Script: +5 detents at 500 ms, -2 at 700 ms, +1 at 800 ms (4 edges each). The contacts bounce
// twice within 300 ns, which the glitch filter must swallow.
// Two more units count A's rising edges (one per detent, either way) with the control input on
// the GPIO matrix's constant-one input: plain (counts 8), and inverted (holds: 0).
#include <stdio.h>
#include <stdlib.h>
#include "driver/pulse_cnt.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

static volatile int watch4;

static bool on_reach(pcnt_unit_handle_t unit, const pcnt_watch_event_data_t *ev, void *ctx)
{
    if (ev->watch_point_value == 4) watch4++;
    return false;
}

// A unit counting rising edges of GPIO5, gated by a virtual control level (high: count)
static pcnt_unit_handle_t rising_counter(bool invert_level)
{
    pcnt_unit_config_t ucfg = { .high_limit = 100, .low_limit = -100 };
    pcnt_unit_handle_t unit = NULL;
    pcnt_new_unit(&ucfg, &unit);
    pcnt_glitch_filter_config_t fcfg = { .max_glitch_ns = 1000 };
    pcnt_unit_set_glitch_filter(unit, &fcfg);
    pcnt_chan_config_t cfg = { .edge_gpio_num = 5, .level_gpio_num = -1,
                               .flags.virt_level_io_level = 1, .flags.invert_level_input = invert_level };
    pcnt_channel_handle_t ch = NULL;
    pcnt_new_channel(unit, &cfg, &ch);
    pcnt_channel_set_edge_action(ch, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD);
    pcnt_channel_set_level_action(ch, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_HOLD);
    pcnt_unit_enable(unit);
    pcnt_unit_clear_count(unit);
    pcnt_unit_start(unit);
    return unit;
}

static void wait_until_ms(int ms)
{
    while (esp_timer_get_time() < ms * 1000LL) vTaskDelay(1);
}

void app_main(void)
{
    pcnt_unit_config_t ucfg = { .high_limit = 8, .low_limit = -8, .flags.accum_count = 1 };
    pcnt_unit_handle_t unit = NULL;
    esp_err_t err = pcnt_new_unit(&ucfg, &unit);
    pcnt_glitch_filter_config_t fcfg = { .max_glitch_ns = 1000 };
    if (err == ESP_OK) err = pcnt_unit_set_glitch_filter(unit, &fcfg);

    pcnt_chan_config_t a_cfg = { .edge_gpio_num = 5, .level_gpio_num = 6 };
    pcnt_chan_config_t b_cfg = { .edge_gpio_num = 6, .level_gpio_num = 5 };
    pcnt_channel_handle_t a = NULL, b = NULL;
    if (err == ESP_OK) err = pcnt_new_channel(unit, &a_cfg, &a);
    if (err == ESP_OK) err = pcnt_new_channel(unit, &b_cfg, &b);
    if (err == ESP_OK) {
        pcnt_channel_set_edge_action(a, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
        pcnt_channel_set_level_action(a, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
        pcnt_channel_set_edge_action(b, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
        pcnt_channel_set_level_action(b, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
        gpio_pullup_en(5);
        gpio_pullup_en(6);
        pcnt_unit_add_watch_point(unit, 4);
        pcnt_unit_add_watch_point(unit, 8);    // The limits: accum_count needs their events
        pcnt_unit_add_watch_point(unit, -8);
        pcnt_event_callbacks_t cbs = { .on_reach = on_reach };
        pcnt_unit_register_event_callbacks(unit, &cbs, NULL);
        pcnt_unit_enable(unit);
        pcnt_unit_clear_count(unit);
        err = pcnt_unit_start(unit);
    }
    test_report("pcnt_setup", err == ESP_OK, "%s", esp_err_to_name(err));
    pcnt_unit_handle_t rising = rising_counter(false);
    pcnt_unit_handle_t held = rising_counter(true);
    gpio_pullup_en(5);

    int c[3];
    const int at_ms[3] = { 650, 760, 1100 };
    for (int i = 0; i < 3; i++) {
        wait_until_ms(at_ms[i]);
        pcnt_unit_get_count(unit, &c[i]);
    }
    int s = c[0] < 0 ? -1 : 1;     // Which way is clockwise depends on the channel actions
    test_report("pcnt_cw", abs(c[0]) == 20, "%d after +5 detents (expect +-20)", c[0]);
    test_report("pcnt_ccw", c[1] == 12 * s, "%d after -2 detents (expect %d)", c[1], 12 * s);
    test_report("pcnt_net", c[2] == 16 * s, "%d after +1 detent (expect %d)", c[2], 16 * s);
    test_report("pcnt_watch", watch4 == 3, "watch point 4 reached %d times (expect 3: counts 4, 12, 20)", watch4);
    int r = -1, h = -1;
    pcnt_unit_get_count(rising, &r);
    pcnt_unit_get_count(held, &h);
    test_report("pcnt_const_in", r == 8, "%d rising edges of A, control on constant one (expect 8)", r);
    test_report("pcnt_inverted", h == 0, "%d with that control inverted (expect 0: held)", h);
    printf("TEST done\n");
}
