// The radio isn't simulated (circuit: tests/esp32/wifi.sim1): firmware that starts Wi-Fi gets a
// warning in SimulIDE's output, once per run, and the simulation carries on. The test runner
// checks SimulIDE's log; what Wi-Fi itself does here (it never connects) doesn't matter, but a
// task on the other core must keep running whatever the Wi-Fi driver does.
#include <stdio.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void ticker(void *arg)
{
    for (int i = 0; ; ++i) {
        printf("TEST wifi_tick %d\n", i);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

void app_main(void)
{
    xTaskCreatePinnedToCore(ticker, "ticker", 2048, NULL, 5, NULL, 1);
    nvs_flash_init();
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    printf("TEST wifi_init returned %s\n", esp_err_to_name(esp_wifi_init(&cfg)));
    esp_wifi_set_mode(WIFI_MODE_STA);
    printf("TEST wifi_start returned %s\n", esp_err_to_name(esp_wifi_start()));
    printf("TEST done\n");
}
