#include "gnss.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include <time.h>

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

/* Heltec V4 L76K wiring (expansion kit). */
#define GNSS_PIN_VGNSS GPIO_NUM_34   /* active low: 0 = module powered */
#define GNSS_PIN_STANDBY GPIO_NUM_40 /* low = allow standby, high = force wake */
#define GNSS_PIN_RESET GPIO_NUM_42   /* active low reset, > 100 ms */
#define GNSS_PIN_TX GPIO_NUM_38      /* ESP -> GPS */
#define GNSS_PIN_RX GPIO_NUM_39      /* GPS -> ESP */

#define GNSS_UART UART_NUM_1
#define GNSS_BAUD_RATE 9600
#define GNSS_LINE_MAX 256
#define GNSS_RESET_PULSE_MS 150
#define GNSS_POWER_SETTLE_MS 50
#define GNSS_BOOT_DELAY_MS 200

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

    /* Release deep-sleep pad holds from the previous cycle before driving the pads. */
    gpio_deep_sleep_hold_dis();
    log_err("gpio_hold_dis(VGNSS)", gpio_hold_dis(GNSS_PIN_VGNSS));
    log_err("gpio_hold_dis(STANDBY)", gpio_hold_dis(GNSS_PIN_STANDBY));
    log_err("gpio_hold_dis(RESET)", gpio_hold_dis(GNSS_PIN_RESET));
    log_err("gpio_hold_dis(TX)", gpio_hold_dis(GNSS_PIN_TX));
    log_err("gpio_hold_dis(RX)", gpio_hold_dis(GNSS_PIN_RX));

    const gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << GNSS_PIN_VGNSS) | (1ULL << GNSS_PIN_STANDBY) | (1ULL << GNSS_PIN_RESET),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    log_err("gpio_config GNSS pins", gpio_config(&out_cfg));

    gpio_set_level(GNSS_PIN_VGNSS, 0);   /* power on */
    gpio_set_level(GNSS_PIN_STANDBY, 1); /* force active */
    gpio_set_level(GNSS_PIN_RESET, 1);   /* deassert reset */

    const uart_config_t uart_cfg = {
        .baud_rate = GNSS_BAUD_RATE,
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
        err = uart_set_pin(GNSS_UART, GNSS_PIN_TX, GNSS_PIN_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
        log_err("uart_set_pin", err);
    }

    if (strategy == TRACKER_GNSS_POWER_DOWN) {
        /* Full power cycle: let VGNSS settle, then pulse reset low > 100 ms and let the module boot. */
        vTaskDelay(pdMS_TO_TICKS(GNSS_POWER_SETTLE_MS));
        gpio_set_level(GNSS_PIN_RESET, 0);
        vTaskDelay(pdMS_TO_TICKS(GNSS_RESET_PULSE_MS));
        gpio_set_level(GNSS_PIN_RESET, 1);
        vTaskDelay(pdMS_TO_TICKS(GNSS_BOOT_DELAY_MS));
        ESP_LOGI(TAG, "GNSS init: strategy=power-down VGNSS=0 standby=1 reset pulsed %d ms, UART1 9600 TX=%d RX=%d",
                 GNSS_RESET_PULSE_MS, (int)GNSS_PIN_TX, (int)GNSS_PIN_RX);
    } else {
        /* Hot start: keep backup domain powered and do not reset the module. */
        ESP_LOGI(TAG, "GNSS init: strategy=standby VGNSS=0 standby=1 reset=1 (no pulse), UART1 9600 TX=%d RX=%d",
                 (int)GNSS_PIN_TX, (int)GNSS_PIN_RX);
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

    if (strategy == TRACKER_GNSS_POWER_DOWN) {
        gpio_set_level(GNSS_PIN_STANDBY, 0);
        gpio_set_level(GNSS_PIN_RESET, 1);
        gpio_set_level(GNSS_PIN_VGNSS, 1); /* power off */
        hold_pin(GNSS_PIN_STANDBY);
        hold_pin(GNSS_PIN_RESET);
        hold_pin(GNSS_PIN_VGNSS);
        ESP_LOGI(TAG, "GNSS sleep: strategy=power-down VGNSS=1 standby=0 reset=1 (held)");
    } else {
        gpio_set_level(GNSS_PIN_STANDBY, 0); /* allow standby */
        gpio_set_level(GNSS_PIN_VGNSS, 0);   /* keep backup domain powered */
        gpio_set_level(GNSS_PIN_RESET, 1);
        hold_pin(GNSS_PIN_STANDBY);
        hold_pin(GNSS_PIN_VGNSS);
        hold_pin(GNSS_PIN_RESET);
        ESP_LOGI(TAG, "GNSS sleep: strategy=standby VGNSS=0 standby=0 reset=1 (held)");
    }
}

void gnss_power_off(void)
{
    gpio_deep_sleep_hold_dis();
    log_err("gpio_hold_dis(VGNSS)", gpio_hold_dis(GNSS_PIN_VGNSS));
    log_err("gpio_hold_dis(STANDBY)", gpio_hold_dis(GNSS_PIN_STANDBY));
    log_err("gpio_hold_dis(RESET)", gpio_hold_dis(GNSS_PIN_RESET));

    const gpio_config_t out_cfg = {
        .pin_bit_mask = (1ULL << GNSS_PIN_VGNSS) | (1ULL << GNSS_PIN_STANDBY) | (1ULL << GNSS_PIN_RESET),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    log_err("gpio_config GNSS off", gpio_config(&out_cfg));
    gpio_set_level(GNSS_PIN_STANDBY, 0);
    gpio_set_level(GNSS_PIN_RESET, 1);
    gpio_set_level(GNSS_PIN_VGNSS, 1); /* VGNSS off (active low enable) */
    hold_pin(GNSS_PIN_STANDBY);
    hold_pin(GNSS_PIN_RESET);
    hold_pin(GNSS_PIN_VGNSS);
    s_initialized = false;
    ESP_LOGI(TAG, "GNSS powered off (VGNSS=1, held)");
}
