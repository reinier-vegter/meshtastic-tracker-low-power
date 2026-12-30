#include "board_power.h"

#include "board.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"

static const char *TAG = "board_power";

static void configure_output(int8_t pin, int level)
{
    if (pin < 0) {
        return;
    }
    (void)gpio_hold_dis((gpio_num_t)pin);
    const gpio_config_t io_cfg = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io_cfg);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "gpio_config(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
    gpio_set_level((gpio_num_t)pin, level ? 1 : 0);
}

static void hold_output(int8_t pin)
{
    if (pin < 0) {
        return;
    }
    esp_err_t err = gpio_hold_en((gpio_num_t)pin);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "gpio_hold_en(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void board_power_init(void)
{
    const tracker_rails_desc_t *r = &board_current()->rails;
    gpio_deep_sleep_hold_dis();
    if (r->vext_managed && r->vext_pin >= 0) {
        configure_output(r->vext_pin, r->vext_on_high ? 1 : 0);
    }
    if (r->pin_power_en >= 0) {
        configure_output(r->pin_power_en, 1);
    }
    if (r->lora_en >= 0) {
        configure_output(r->lora_en, 1);
    }
}

void board_power_sleep(void)
{
    const tracker_rails_desc_t *r = &board_current()->rails;
    if (r->vext_managed && r->vext_pin >= 0) {
        configure_output(r->vext_pin, r->vext_on_high ? 0 : 1);
        hold_output(r->vext_pin);
    }
    if (r->pin_power_en >= 0) {
        configure_output(r->pin_power_en, 0);
        hold_output(r->pin_power_en);
    }
    if (r->lora_en >= 0) {
        configure_output(r->lora_en, 0);
        hold_output(r->lora_en);
    }
}
