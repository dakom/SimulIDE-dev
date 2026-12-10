// RMT transmit (circuit: tests/esp32/rmt.sim1): 88 WS2812 pixels on GPIO18 with ESP-IDF's RMT
// driver and a bytes encoder, as Espressif's led_strip does it. 88 x 24 = 2112 pulse codes go
// through 48 words of RMT RAM, so the driver refills it from the threshold interrupt
// (ping-pong) all through the frame. Two different frames; run_tests.py decodes both from the
// pin trace and checks every bit and its timing.
#include <stdio.h>
#include <string.h>
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define PIN_DATA   18
#define NUM_PIXELS 88
#define RES_HZ     10000000   // 0.1 us ticks

static volatile int done_count;

static bool on_done(rmt_channel_handle_t ch, const rmt_tx_done_event_data_t *ev, void *arg)
{
    done_count++;
    return false;
}

void app_main(void)
{
    rmt_channel_handle_t ch = NULL;
    rmt_tx_channel_config_t cfg = {
        .gpio_num = PIN_DATA, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = RES_HZ,
        .mem_block_symbols = 48, .trans_queue_depth = 4,
    };
    esp_err_t err = rmt_new_tx_channel(&cfg, &ch);
    rmt_tx_event_callbacks_t cbs = { .on_trans_done = on_done };
    rmt_tx_register_event_callbacks(ch, &cbs, NULL);

    // WS2812: 0 = 0.3 us high, 0.9 us low; 1 = 0.9 us high, 0.3 us low; MSB first
    rmt_bytes_encoder_config_t ecfg = {
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags.msb_first = 1,
    };
    rmt_encoder_handle_t enc = NULL;
    if (err == ESP_OK) err = rmt_new_bytes_encoder(&ecfg, &enc);
    if (err == ESP_OK) err = rmt_enable(ch);
    test_report("rmt_setup", err == ESP_OK, "%s", esp_err_to_name(err));

    static uint8_t grb[NUM_PIXELS * 3];
    rmt_transmit_config_t tcfg = { .loop_count = 0 };
    for (int frame = 0; frame < 2; frame++) {
        for (int i = 0; i < NUM_PIXELS; i++) {   // Frame 0: G=i R=255-i B=3i; frame 1: inverted
            uint8_t g = i, r = 255 - i, b = 3 * i;
            grb[3 * i] = frame ? ~g : g;
            grb[3 * i + 1] = frame ? ~r : r;
            grb[3 * i + 2] = frame ? ~b : b;
        }
        err = rmt_transmit(ch, enc, grb, sizeof(grb), &tcfg);
        if (err == ESP_OK) err = rmt_tx_wait_all_done(ch, 100);
        test_report(frame ? "rmt_frame1" : "rmt_frame0", err == ESP_OK, "%s", esp_err_to_name(err));
        vTaskDelay(pdMS_TO_TICKS(1));            // > 280 us low: the strip latches
    }
    test_report("rmt_done_cb", done_count == 2, "%d transmissions done (expect 2)", done_count);
    printf("TEST done\n");
}
