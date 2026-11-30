// Unsimulated peripherals (circuit: tests/esp32/stubs.sim1): the firmware sets up an RMT TX
// channel, which SimulIDE doesn't simulate. SimulIDE must say so (the test runner checks its
// log for "RMT ... isn't simulated"); the firmware itself must not be stopped by it.
#include <stdio.h>
#include "driver/rmt_tx.h"
#include "report.h"

void app_main(void)
{
    rmt_channel_handle_t ch = NULL;
    rmt_tx_channel_config_t cfg = {
        .gpio_num = 8, .clk_src = RMT_CLK_SRC_DEFAULT, .resolution_hz = 1000000,
        .mem_block_symbols = 48, .trans_queue_depth = 1,
    };
    esp_err_t err = rmt_new_tx_channel(&cfg, &ch);
    printf("TEST stubs_rmt_setup returned %s\n", esp_err_to_name(err));
    printf("TEST done\n");
}
