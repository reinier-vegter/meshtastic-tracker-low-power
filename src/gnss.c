#include "gnss.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "board.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss_parse.h"

static const char *TAG = "gnss";

#define GNSS_UART UART_NUM_1
#define GNSS_LINE_MAX 256
#define GNSS_RESET_PULSE_MS 150
#define GNSS_POWER_SETTLE_MS 50
#define GNSS_BOOT_DELAY_MS 200

static const tracker_gnss_desc_t *desc(void)
{
    return &board_current()->gnss;
}

static int enable_on_level(const tracker_gnss_desc_t *g)
{
    return g->enable_active_high ? 1 : 0;
}

static int enable_off_level(const tracker_gnss_desc_t *g)
{
    return g->enable_active_high ? 0 : 1;
}

static int reset_deassert_level(const tracker_gnss_desc_t *g)
{
    return g->reset_assert_high ? 0 : 1;
}

static int reset_assert_level(const tracker_gnss_desc_t *g)
{
    return g->reset_assert_high ? 1 : 0;
}

static uint64_t pin_mask(int8_t a, int8_t b, int8_t c)
{
    uint64_t mask = 0;
    if (a >= 0) {
        mask |= 1ULL << a;
    }
    if (b >= 0) {
        mask |= 1ULL << b;
    }
    if (c >= 0) {
        mask |= 1ULL << c;
    }
    return mask;
}

static bool s_initialized;

static tracker_gnss_strategy_t strategy_from_cfg(const tracker_config_t *cfg)
{
    if (cfg && cfg->gnss_strategy == TRACKER_GNSS_POWER_DOWN) {
        return TRACKER_GNSS_POWER_DOWN;
    }
    return TRACKER_GNSS_STANDBY;
}

static void log_err(const char *what, esp_err_t err)
{
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "%s failed: %s", what, esp_err_to_name(err));
    }
}

static void hold_pin(gpio_num_t pin)
{
    esp_err_t err = gpio_hold_en(pin);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_hold_en(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void gnss_init(const tracker_config_t *cfg)
{
    if (s_initialized) {
        ESP_LOGI(TAG, "GNSS already initialised");
        return;
    }

    const tracker_gnss_strategy_t strategy = strategy_from_cfg(cfg);
    const tracker_gnss_desc_t *g = desc();
    const int8_t pins[5] = {g->enable_pin, g->standby_pin, g->reset_pin, g->tx, g->rx};

    /* Release deep-sleep pad holds from the previous cycle before driving the pads. */
    gpio_deep_sleep_hold_dis();
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        if (pins[i] >= 0) {
            (void)gpio_hold_dis((gpio_num_t)pins[i]);
        }
    }

    const uint64_t out_mask = pin_mask(g->enable_pin, g->standby_pin, g->reset_pin);
    if (out_mask) {
        const gpio_config_t out_cfg = {
            .pin_bit_mask = out_mask,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        log_err("gpio_config GNSS pins", gpio_config(&out_cfg));
    }
    if (g->enable_pin >= 0) {
        gpio_set_level((gpio_num_t)g->enable_pin, enable_on_level(g));
    }
    if (g->standby_pin >= 0) {
        gpio_set_level((gpio_num_t)g->standby_pin, 1); /* force active */
    }
    if (g->reset_pin >= 0) {
        gpio_set_level((gpio_num_t)g->reset_pin, reset_deassert_level(g));
    }

    const uart_config_t uart_cfg = {
        .baud_rate = (int)g->baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .rx_flow_ctrl_thresh = 0,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install(GNSS_UART, 1024, 0, 0, NULL, 0);
    log_err("uart_driver_install", err);
    if (err == ESP_OK) {
        err = uart_param_config(GNSS_UART, &uart_cfg);
        log_err("uart_param_config", err);
    }
    if (err == ESP_OK) {
        err = uart_set_pin(GNSS_UART, g->tx, g->rx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        log_err("uart_set_pin", err);
    }

    if (strategy == TRACKER_GNSS_POWER_DOWN) {
        /* Full power cycle: let the module settle, then pulse reset if wired. */
        vTaskDelay(pdMS_TO_TICKS(GNSS_POWER_SETTLE_MS));
        if (g->reset_pin >= 0) {
            gpio_set_level((gpio_num_t)g->reset_pin, reset_assert_level(g));
            vTaskDelay(pdMS_TO_TICKS(GNSS_RESET_PULSE_MS));
            gpio_set_level((gpio_num_t)g->reset_pin, reset_deassert_level(g));
            vTaskDelay(pdMS_TO_TICKS(GNSS_BOOT_DELAY_MS));
        }
        ESP_LOGI(TAG, "GNSS init: board=%s strategy=power-down en=%d standby=%d reset=%d pulsed %d ms, UART1 %lu TX=%d RX=%d",
                 board_current()->id, (int)g->enable_pin, (int)g->standby_pin, (int)g->reset_pin,
                 GNSS_RESET_PULSE_MS, (unsigned long)g->baud, (int)g->tx, (int)g->rx);
    } else {
        /* Hot start: keep backup domain powered and do not reset the module. */
        ESP_LOGI(TAG, "GNSS init: board=%s strategy=standby en=%d standby=%d reset=%d (no pulse), UART1 %lu TX=%d RX=%d",
                 board_current()->id, (int)g->enable_pin, (int)g->standby_pin, (int)g->reset_pin,
                 (unsigned long)g->baud, (int)g->tx, (int)g->rx);
    }

    s_initialized = true;
}

bool gnss_acquire_fix(tracker_fix_t *fix, uint32_t timeout_ms)
{
    if (!fix) {
        return false;
    }
    memset(fix, 0, sizeof(*fix));
    if (!s_initialized) {
        ESP_LOGE(TAG, "GNSS not initialised");
        return false;
    }
    if (timeout_ms == 0) {
        return false;
    }

    uart_flush_input(GNSS_UART);

    gnss_parser_t parser;
    gnss_parser_init(&parser);

    char line[GNSS_LINE_MAX];
    size_t line_len = 0;
    bool discard = false;

    const int64_t deadline_us = esp_timer_get_time() + (int64_t)timeout_ms * 1000;

    while (true) {
        esp_task_wdt_reset(); /* main task is subscribed; bounded by deadline below */
        const int64_t now = esp_timer_get_time();
        if (now >= deadline_us) {
            break;
        }
        const int64_t remaining_ms = (deadline_us - now + 999) / 1000;
        const uint32_t wait_ms = remaining_ms > 100 ? 100u : (uint32_t)remaining_ms;

        uint8_t c;
        const int n = uart_read_bytes(GNSS_UART, &c, 1, pdMS_TO_TICKS(wait_ms > 0 ? wait_ms : 1));
        if (n != 1) {
            vTaskDelay(1);
            continue;
        }

        if (c == '$') {
            line[0] = '$';
            line_len = 1;
            discard = false;
            continue;
        }
        if (discard || line_len == 0) {
            continue;
        }
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            line[line_len] = '\0';
            line_len = 0;
            gnss_parser_feed(&parser, line);

            gnss_fix_data_t parsed;
            if (gnss_parser_take_fix(&parser, &parsed)) {
                fix->lat_e7 = parsed.lat_e7;
                fix->lon_e7 = parsed.lon_e7;
                fix->alt_m = parsed.alt_m;
                fix->epoch_s = parsed.epoch_s;
                fix->sats = parsed.sats;
                fix->hdop_centi = parsed.hdop_centi;
                fix->pdop_centi = parsed.pdop_centi;
                fix->vdop_centi = parsed.vdop_centi;
                fix->valid = true;
                return true;
            }
            continue;
        }
        if (line_len >= sizeof(line) - 1) {
            discard = true;
            line_len = 0;
            continue;
        }
        line[line_len++] = (char)c;
    }

    ESP_LOGW(TAG, "no valid fix within %lu ms", (unsigned long)timeout_ms);
    return false;
}

void gnss_sleep(const tracker_config_t *cfg)
{
    const tracker_gnss_strategy_t strategy = strategy_from_cfg(cfg);
    const tracker_gnss_desc_t *g = desc();

    if (g->standby_pin >= 0) {
        gpio_set_level((gpio_num_t)g->standby_pin, 0);
    }
    if (g->reset_pin >= 0) {
        gpio_set_level((gpio_num_t)g->reset_pin, reset_deassert_level(g));
    }
    if (strategy == TRACKER_GNSS_POWER_DOWN) {
        if (g->enable_pin >= 0) {
            gpio_set_level((gpio_num_t)g->enable_pin, enable_off_level(g));
        }
        ESP_LOGI(TAG, "GNSS sleep: board=%s strategy=power-down (held)", board_current()->id);
    } else {
        if (g->enable_pin >= 0) {
            gpio_set_level((gpio_num_t)g->enable_pin, enable_on_level(g));
        }
        ESP_LOGI(TAG, "GNSS sleep: board=%s strategy=standby (held)", board_current()->id);
    }
    if (g->enable_pin >= 0) {
        hold_pin((gpio_num_t)g->enable_pin);
    }
    if (g->standby_pin >= 0) {
        hold_pin((gpio_num_t)g->standby_pin);
    }
    if (g->reset_pin >= 0) {
        hold_pin((gpio_num_t)g->reset_pin);
    }
}

void gnss_power_off(void)
{
    const tracker_gnss_desc_t *g = desc();
    gpio_deep_sleep_hold_dis();
    const int8_t pins[3] = {g->enable_pin, g->standby_pin, g->reset_pin};
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        if (pins[i] >= 0) {
            (void)gpio_hold_dis((gpio_num_t)pins[i]);
        }
    }

    const uint64_t out_mask = pin_mask(g->enable_pin, g->standby_pin, g->reset_pin);
    if (out_mask) {
        const gpio_config_t out_cfg = {
            .pin_bit_mask = out_mask,
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        log_err("gpio_config GNSS off", gpio_config(&out_cfg));
    }
    if (g->standby_pin >= 0) {
        gpio_set_level((gpio_num_t)g->standby_pin, 0);
    }
    if (g->reset_pin >= 0) {
        gpio_set_level((gpio_num_t)g->reset_pin, reset_deassert_level(g));
    }
    if (g->enable_pin >= 0) {
        gpio_set_level((gpio_num_t)g->enable_pin, enable_off_level(g));
    }
    if (g->enable_pin >= 0) {
        hold_pin((gpio_num_t)g->enable_pin);
    }
    if (g->standby_pin >= 0) {
        hold_pin((gpio_num_t)g->standby_pin);
    }
    if (g->reset_pin >= 0) {
        hold_pin((gpio_num_t)g->reset_pin);
    }
    s_initialized = false;
    ESP_LOGI(TAG, "GNSS powered off: board=%s (held)", board_current()->id);
}
