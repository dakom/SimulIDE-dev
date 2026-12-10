// Unsimulated peripherals (circuit: tests/esp32/stubs.sim1): the firmware sets up an MCPWM
// timer, which SimulIDE doesn't simulate. SimulIDE must say so (the test runner checks its
// log for "MCPWM ... isn't simulated"); the firmware itself must not be stopped by it.
#include <stdio.h>
#include "driver/mcpwm_timer.h"
#include "report.h"

void app_main(void)
{
    mcpwm_timer_handle_t timer = NULL;
    mcpwm_timer_config_t cfg = {
        .group_id = 0, .clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT, .resolution_hz = 1000000,
        .count_mode = MCPWM_TIMER_COUNT_MODE_UP, .period_ticks = 1000,
    };
    esp_err_t err = mcpwm_new_timer(&cfg, &timer);
    printf("TEST stubs_mcpwm_setup returned %s\n", esp_err_to_name(err));
    printf("TEST done\n");
}
