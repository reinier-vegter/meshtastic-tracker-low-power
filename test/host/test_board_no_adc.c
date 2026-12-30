#include <stdio.h>
#include <string.h>

#include "board.h"
#include "config.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

int main(void)
{
    const tracker_board_t *b = board_current();
    CHECK(b != NULL);
    CHECK(strcmp(b->id, "esp32c3_super_mini") == 0);
    CHECK(b->battery.kind == TRACKER_BATTERY_KIND_NONE);

    tracker_config_t cfg;
    CHECK(config_load(&cfg) == ESP_ERR_INVALID_ARG);
    CHECK(!cfg.battery_enabled);

    printf("board_no_adc_config: all checks passed\n");
    return 0;
}
