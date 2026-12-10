// M2/M3 wiring, electrically (circuit: tests/esp32/strip.sim1), as the Secret Code handbook
// wires it:
//   USB-C 5 V -> 2 A fuse -> LED rail (1000 uF) -> strip A VDD and 74AHCT125 VCC (100 nF)
//   GPIO18 -> 74AHCT125 1A, 1Y -> 330 R -> strip A DIN (88 pixels)
//   GPIO18 -> strip B DIN directly (88 pixels, its own unfused 5 V): 3.3 V data is too weak
//   Each strip's GND returns through 0.05 R; GPIO1 (ADC1 ch0) and GPIO2 (ch1) read those.
// Frame 1, every pixel at 16/255: strip A draws 88 x (1 mA + 3 x 16/255 x 20 mA) = 0.42 A,
// strip B only its idle 88 mA (it never saw the data). Frame 2, full white: strip A wants
// 5.4 A, so the fuse blows (2 A, 1.6 A2s: about 65 ms) and strip A goes dark.
#include <stdio.h>
#include <stdlib.h>
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_adc/adc_oneshot.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define NUM_PIXELS 88
#define SENSE_MOHM 50

static adc_oneshot_unit_handle_t adc;

static int sense_ma(adc_channel_t ch)      // 0 dB: about 0..950 mV full scale
{
    int raw = 0, sum = 0;
    for (int i = 0; i < 4; i++) {
        adc_oneshot_read(adc, ch, &raw);
        sum += raw;
    }
    int uv = (int)((long long)sum * 950000 / 4095 / 4);
    return uv / SENSE_MOHM;                 // uV / mOhm = mA
}

static void frame(rmt_channel_handle_t ch, rmt_encoder_handle_t enc, uint8_t level)
{
    static uint8_t grb[NUM_PIXELS * 3];
    for (int i = 0; i < NUM_PIXELS * 3; i++) grb[i] = level;
    rmt_transmit_config_t tcfg = { .loop_count = 0 };
    rmt_transmit(ch, enc, grb, sizeof(grb), &tcfg);
    rmt_tx_wait_all_done(ch, 100);
}

void app_main(void)
{
    adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = ADC_UNIT_1 };
    adc_oneshot_new_unit(&ucfg, &adc);
    adc_oneshot_chan_cfg_t ccfg = { .atten = ADC_ATTEN_DB_0, .bitwidth = ADC_BITWIDTH_12 };
    adc_oneshot_config_channel(adc, ADC_CHANNEL_0, &ccfg);
    adc_oneshot_config_channel(adc, ADC_CHANNEL_1, &ccfg);

    rmt_channel_handle_t ch = NULL;
    rmt_tx_channel_config_t cfg = {
        .gpio_num = 18, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 10000000,
        .mem_block_symbols = 48, .trans_queue_depth = 4,
    };
    rmt_new_tx_channel(&cfg, &ch);
    rmt_bytes_encoder_config_t ecfg = {
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags.msb_first = 1,
    };
    rmt_encoder_handle_t enc = NULL;
    rmt_new_bytes_encoder(&ecfg, &enc);
    rmt_enable(ch);

    vTaskDelay(pdMS_TO_TICKS(20));          // Supplies up, both strips dark
    int a = sense_ma(ADC_CHANNEL_0), b = sense_ma(ADC_CHANNEL_1);
    test_report("strip_dark", abs(a - 88) <= 10 && abs(b - 88) <= 10,
                "dark: strip A %d mA, strip B %d mA (expect 88, 88: 1 mA per LED)", a, b);

    frame(ch, enc, 16);
    vTaskDelay(pdMS_TO_TICKS(5));
    a = sense_ma(ADC_CHANNEL_0); b = sense_ma(ADC_CHANNEL_1);
    test_report("strip_dim", abs(a - 419) <= 20 && abs(b - 88) <= 10,
                "16/255: strip A %d mA (expect 419, buffered), strip B %d mA (expect 88: ignored 3.3 V data)", a, b);

    frame(ch, enc, 255);
    vTaskDelay(pdMS_TO_TICKS(200));
    a = sense_ma(ADC_CHANNEL_0);
    test_report("strip_fuse", a <= 5, "full white: strip A %d mA 200 ms later (expect 0: fuse blown)", a);
    printf("TEST done\n");
}
