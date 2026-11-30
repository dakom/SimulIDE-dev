// M6: LEDC PWM (circuit: tests/esp32/ledc.sim1). The trace checks the waveforms:
//   GPIO8 (D5)  channel 0: 1 kHz, 10-bit, duty 256/1024 = 25 %
//   GPIO7 (D4)  channel 1: 5 kHz, 8-bit, faded from 0 to 200 by the hardware fader
#include <stdio.h>
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

void app_main(void)
{
    ledc_timer_config_t t0 = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_0,
        .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 1000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t0);
    ledc_channel_config_t c0 = {
        .gpio_num = 8, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0, .duty = 256, .hpoint = 0,
    };
    ledc_channel_config(&c0);
    uint32_t freq = ledc_get_freq(LEDC_LOW_SPEED_MODE, LEDC_TIMER_0);
    test_report("ledc_freq", freq == 1000, "ledc_get_freq = %lu Hz", (unsigned long)freq);
    printf("TEST mark pwm0 start\n");
    vTaskDelay(pdMS_TO_TICKS(20));
    printf("TEST mark pwm0 end\n");

    ledc_timer_config_t t1 = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1,
        .duty_resolution = LEDC_TIMER_8_BIT, .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ledc_timer_config(&t1);
    ledc_channel_config_t c1 = {
        .gpio_num = 7, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_1,
        .timer_sel = LEDC_TIMER_1, .duty = 0, .hpoint = 0,
    };
    ledc_channel_config(&c1);
    ledc_fade_func_install(0);
    ledc_set_fade_with_time(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 200, 50);
    ledc_fade_start(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, LEDC_FADE_WAIT_DONE);
    uint32_t duty = ledc_get_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
    test_report("ledc_fade", duty == 200, "duty after fade = %lu (expect 200)", (unsigned long)duty);
    printf("TEST done\n");
}
