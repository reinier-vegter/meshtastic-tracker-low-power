#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TRACKER_BOARD_SOC_ESP32 = 0,
    TRACKER_BOARD_SOC_ESP32S3 = 1,
    TRACKER_BOARD_SOC_ESP32C3 = 2,
    TRACKER_BOARD_SOC_ESP32C6 = 3,
} tracker_board_soc_t;

typedef enum {
    TRACKER_RADIO_SX1262 = 0,
    TRACKER_RADIO_SX1268 = 1,
    TRACKER_RADIO_LLCC68 = 2,
    TRACKER_RADIO_RF95 = 3,
} tracker_radio_type_t;

typedef enum {
    TRACKER_FEM_KIND_NONE = 0,
    TRACKER_FEM_KIND_BOTH = 1,
    TRACKER_FEM_KIND_GC1109 = 2,
    TRACKER_FEM_KIND_KCT8103L = 3,
} tracker_fem_kind_t;

typedef enum {
    TRACKER_BATTERY_KIND_NONE = 0,
    TRACKER_BATTERY_KIND_ADC = 1,
} tracker_battery_kind_t;

typedef struct {
    int8_t vext_pin;
    bool vext_on_high;
    bool vext_managed;
    int8_t pin_power_en;
    int8_t sx_power_en;
    int8_t ant_sw;
    int8_t lora_en;
} tracker_rails_desc_t;

typedef struct {
    tracker_fem_kind_t kind;
    int8_t pa_power;
    int8_t gc_csd;
    int8_t gc_tx_en;
    int8_t kct_csd;
    int8_t kct_ctx;
} tracker_fem_desc_t;

typedef struct {
    tracker_radio_type_t type;
    int8_t sck;
    int8_t miso;
    int8_t mosi;
    int8_t cs;
    int8_t irq;
    int8_t rst;
    int8_t busy;
    int8_t rxen;
    int8_t txen;
    bool dio2_rf_switch;
    bool tcxo_optional;
    int8_t tcxo_tenths_v;
    bool rf95_rfo;
    int8_t max_power;
    uint16_t pa_ramp;
} tracker_radio_desc_t;

typedef struct {
    int8_t rx;
    int8_t tx;
    uint32_t baud;
    int8_t enable_pin;
    bool enable_active_high;
    int8_t reset_pin;
    bool reset_assert_high;
    int8_t standby_pin;
    bool optional;
} tracker_gnss_desc_t;

typedef struct {
    tracker_battery_kind_t kind;
    uint8_t adc_unit;
    uint8_t adc_channel;
    uint8_t gpio;
    int8_t ctrl_pin;
    bool ctrl_active_high;
    bool ctrl_pullup;
    float atten_db;
    float multiplier;
    bool has_custom_ocv;
    uint16_t ocv_mv[16];
    uint16_t absent_mv;
} tracker_battery_desc_t;

typedef struct {
    const char *id;
    const char *display_name;
    uint16_t hw_model;
    uint8_t flash_mb;
    tracker_board_soc_t soc;
    tracker_rails_desc_t rails;
    tracker_fem_desc_t fem;
    uint8_t radio_count;
    tracker_radio_desc_t radios[4];
    tracker_gnss_desc_t gnss;
    tracker_battery_desc_t battery;
} tracker_board_t;

/* The board selected at build time by TRACKER_BOARD_INDEX (defaults to Heltec V4). */
const tracker_board_t *board_current(void);

/* Helpers used by host tests, diagnostics and future catalog UIs. */
size_t board_count(void);
const tracker_board_t *board_at(size_t index);
const tracker_board_t *board_by_id(const char *id);

#ifdef __cplusplus
}
#endif
