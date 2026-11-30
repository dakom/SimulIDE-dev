// M9: ADC one-shot (circuit: tests/esp32/adc.sim1):
//   A0 = GPIO1 = ADC1 channel 0: 3.3 V through a 10k/10k divider = 1.65 V, 12 dB attenuation
//   A4 = GPIO11 = ADC2 channel 0: a 0.6 V source, 6 dB attenuation
// The eFuses are blank (no factory calibration), so the raw code is converted with the nominal
// full scale and must land within the datasheet's error for that range (Table 5-5).
#include <stdio.h>
#include <stdlib.h>
#include "esp_adc/adc_oneshot.h"
#include "report.h"

static int read_mv(adc_unit_t unit, adc_channel_t ch, adc_atten_t atten, int full_mv, int *raw)
{
    adc_oneshot_unit_handle_t h;
    adc_oneshot_unit_init_cfg_t ucfg = { .unit_id = unit };
    if (adc_oneshot_new_unit(&ucfg, &h) != ESP_OK) return -1;
    adc_oneshot_chan_cfg_t ccfg = { .atten = atten, .bitwidth = ADC_BITWIDTH_12 };
    adc_oneshot_config_channel(h, ch, &ccfg);
    esp_err_t err = adc_oneshot_read(h, ch, raw);
    adc_oneshot_del_unit(h);
    return err == ESP_OK ? (int)((long long)*raw * full_mv / 4095) : -1;
}

void app_main(void)
{
    int raw = 0;
    int mv = read_mv(ADC_UNIT_1, ADC_CHANNEL_0, ADC_ATTEN_DB_12, 3100, &raw);
    test_report("adc1", abs(mv - 1650) <= 50, "A0: raw %d = %d mV (expect 1650 +-50)", raw, mv);
    mv = read_mv(ADC_UNIT_2, ADC_CHANNEL_0, ADC_ATTEN_DB_6, 1750, &raw);
    test_report("adc2", abs(mv - 600) <= 10, "A4: raw %d = %d mV (expect 600 +-10)", raw, mv);
    printf("TEST done\n");
}
