#include "radio.h"

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "fem_power.h"
#include "hal/ESP-IDF/EspHal.h"
#include "RadioLib.h"

namespace {

constexpr char TAG[] = "radio";

// Heltec WiFi LoRa 32 V4 SX1262 pins.
constexpr int PIN_NSS = 8;
constexpr int PIN_SCK = 9;
constexpr int PIN_MOSI = 10;
constexpr int PIN_MISO = 11;
constexpr int PIN_RST = 12;
constexpr int PIN_BUSY = 13;
constexpr int PIN_DIO1 = 14;

// Heltec V4.x RF FEM pins (same as the Meshtastic variant).
constexpr gpio_num_t PIN_FEM_POWER = GPIO_NUM_7;      // VFEM LDO enable, active high
constexpr gpio_num_t PIN_FEM_CSD = GPIO_NUM_2;        // GC1109 PA_EN / KCT8103L CSD, FEM detect
constexpr gpio_num_t PIN_GC1109_TX_EN = GPIO_NUM_46;  // CPS: high = full PA
constexpr gpio_num_t PIN_KCT8103L_CTX = GPIO_NUM_5;   // CTX: high = TX

constexpr uint32_t FEM_POWER_UP_DELAY_US = 1000;
constexpr uint32_t FEM_DETECT_DELAY_US = 1000;
constexpr uint32_t FEM_TX_DELAY_US = 1000;

EspHal s_hal(PIN_SCK, PIN_MISO, PIN_MOSI, SPI2_HOST);
Module s_mod(&s_hal, PIN_NSS, PIN_DIO1, PIN_RST, PIN_BUSY);
SX1262 s_radio(&s_mod);

bool s_initialized = false;
tracker_fem_t s_fem = TRACKER_FEM_AUTO;

void release_pin_hold(gpio_num_t pin)
{
    esp_err_t err = gpio_hold_dis(pin);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "gpio_hold_dis(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void hold_pin(gpio_num_t pin)
{
    esp_err_t err = gpio_hold_en(pin);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "gpio_hold_en(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void configure_pin(gpio_num_t pin, gpio_mode_t mode, bool level)
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << pin;
    io.mode = mode;
    io.pull_up_en = GPIO_PULLUP_DISABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type = GPIO_INTR_DISABLE;
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "gpio_config(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
    if (mode == GPIO_MODE_OUTPUT) {
        gpio_set_level(pin, level ? 1 : 0);
    }
}

void fem_release_holds(void)
{
    release_pin_hold(PIN_FEM_POWER);
    release_pin_hold(PIN_FEM_CSD);
    release_pin_hold(PIN_GC1109_TX_EN);
    release_pin_hold(PIN_KCT8103L_CTX);
}

tracker_fem_t fem_detect_and_init(tracker_fem_t requested)
{
    fem_release_holds();

    configure_pin(PIN_FEM_POWER, GPIO_MODE_OUTPUT, true);
    esp_rom_delay_us(FEM_POWER_UP_DELAY_US);

    tracker_fem_t fem = requested;
    if (fem == TRACKER_FEM_AUTO) {
        // Release CSD and read the board-revision level: high = KCT8103L, low = GC1109.
        configure_pin(PIN_FEM_CSD, GPIO_MODE_INPUT, false);
        esp_rom_delay_us(FEM_DETECT_DELAY_US);
        fem = gpio_get_level(PIN_FEM_CSD) == 1 ? TRACKER_FEM_KCT8103L : TRACKER_FEM_GC1109;
    }

    if (fem == TRACKER_FEM_KCT8103L) {
        configure_pin(PIN_FEM_CSD, GPIO_MODE_OUTPUT, true);
        configure_pin(PIN_KCT8103L_CTX, GPIO_MODE_OUTPUT, false);
    } else {
        configure_pin(PIN_FEM_CSD, GPIO_MODE_OUTPUT, true);
        configure_pin(PIN_GC1109_TX_EN, GPIO_MODE_OUTPUT, false);
    }
    return fem;
}

void fem_tx_on(tracker_fem_t fem)
{
    if (fem == TRACKER_FEM_KCT8103L) {
        gpio_set_level(PIN_FEM_POWER, 1);
        gpio_set_level(PIN_FEM_CSD, 1);
        gpio_set_level(PIN_KCT8103L_CTX, 1);
    } else {
        gpio_set_level(PIN_FEM_CSD, 1);
        gpio_set_level(PIN_GC1109_TX_EN, 1);
    }
    esp_rom_delay_us(FEM_TX_DELAY_US);
}

void fem_tx_off(tracker_fem_t fem)
{
    if (fem == TRACKER_FEM_KCT8103L) {
        gpio_set_level(PIN_KCT8103L_CTX, 0);
    } else {
        gpio_set_level(PIN_GC1109_TX_EN, 0);
    }
}

void fem_sleep_and_hold(tracker_fem_t fem)
{
    if (fem == TRACKER_FEM_KCT8103L) {
        gpio_set_level(PIN_FEM_CSD, 0);
        gpio_set_level(PIN_KCT8103L_CTX, 0);
        gpio_set_level(PIN_FEM_POWER, 0);
        hold_pin(PIN_FEM_POWER);
        hold_pin(PIN_FEM_CSD);
        hold_pin(PIN_KCT8103L_CTX);
    } else {
        // GC1109 PA_EN low drops the FEM to uA level; keep the rail enabled as Meshtastic does.
        gpio_set_level(PIN_FEM_CSD, 0);
        gpio_set_level(PIN_GC1109_TX_EN, 0);
        gpio_set_level(PIN_FEM_POWER, 1);
        hold_pin(PIN_FEM_POWER);
        hold_pin(PIN_FEM_CSD);
        hold_pin(PIN_GC1109_TX_EN);
    }
}

} // namespace

esp_err_t radio_init(const tracker_config_t *cfg)
{
    if (s_initialized) {
        return ESP_OK;
    }
    if (cfg == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    if (cfg->fem != TRACKER_FEM_AUTO && cfg->fem != TRACKER_FEM_GC1109 &&
        cfg->fem != TRACKER_FEM_KCT8103L) {
        ESP_LOGE(TAG, "Invalid FEM setting: %d", (int)cfg->fem);
        return ESP_ERR_INVALID_ARG;
    }

    s_fem = fem_detect_and_init(cfg->fem);

    s_radio.tcxoVoltage = RadioLibTCXOVoltage_t::Voltage1V8;
    s_radio.useRegulatorLDO = false;

    /* tx_power_dbm is the requested output at the FEM antenna port; subtract the
     * board-specific FEM gain (Meshtastic 2.7.26 powerConversion) before driving
     * the SX1262, and clamp to the chip minimum. */
    const int8_t chip_power_dbm = fem_power_convert((int)s_fem, cfg->tx_power_dbm);

    ConfigLoRa_t lora_cfg = {};
    lora_cfg.frequency = cfg->freq_hz;
    lora_cfg.bandwidth = (uint32_t)(cfg->bw_khz * 1000.0f + 0.5f);
    lora_cfg.spreadingFactor = cfg->sf;
    lora_cfg.codingRate = cfg->cr;
    lora_cfg.syncWord = cfg->sync_word;
    lora_cfg.power = chip_power_dbm;
    lora_cfg.preambleLength = cfg->preamble_len;

    int16_t state = s_radio.begin(lora_cfg);
    if (state == RADIOLIB_ERR_NONE) {
        state = s_radio.setDio2AsRfSwitch(true);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = s_radio.setCurrentLimit(140.0f);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = s_radio.setCRC(RADIOLIB_SX126X_LORA_CRC_ON);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = s_radio.explicitHeader();
    }

    if (state != RADIOLIB_ERR_NONE) {
        ESP_LOGE(TAG, "SX1262 init failed: %d", (int)state);
        (void)s_radio.sleep(true);
        fem_sleep_and_hold(s_fem);
        return ESP_FAIL;
    }

    s_initialized = true;
    ESP_LOGI(TAG, "LoRa ready (%s FEM, requested %d dBm -> SX1262 %d dBm)",
             s_fem == TRACKER_FEM_KCT8103L ? "KCT8103L" : "GC1109",
             (int)cfg->tx_power_dbm, (int)chip_power_dbm);
    return ESP_OK;
}

esp_err_t radio_tx(const uint8_t *data, size_t len)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data == nullptr || len == 0 || len > RADIOLIB_SX126X_MAX_PACKET_LENGTH) {
        return ESP_ERR_INVALID_ARG;
    }

    fem_tx_on(s_fem);
    int16_t state = s_radio.transmit(data, len);
    int16_t idle_state = s_radio.standby();
    fem_tx_off(s_fem);

    if (state != RADIOLIB_ERR_NONE) {
        ESP_LOGE(TAG, "LoRa TX failed: %d", (int)state);
        return ESP_FAIL;
    }
    if (idle_state != RADIOLIB_ERR_NONE) {
        ESP_LOGE(TAG, "LoRa standby failed: %d", (int)idle_state);
        return ESP_FAIL;
    }
    return ESP_OK;
}

void radio_sleep(void)
{
    if (!s_initialized) {
        /* Ensure FEM power/control pins are off even if the radio was never initialised. */
        fem_release_holds();
        configure_pin(PIN_FEM_POWER, GPIO_MODE_OUTPUT, false);
        configure_pin(PIN_FEM_CSD, GPIO_MODE_OUTPUT, false);
        configure_pin(PIN_GC1109_TX_EN, GPIO_MODE_OUTPUT, false);
        configure_pin(PIN_KCT8103L_CTX, GPIO_MODE_OUTPUT, false);
        hold_pin(PIN_FEM_POWER);
        hold_pin(PIN_FEM_CSD);
        hold_pin(PIN_KCT8103L_CTX);
        return;
    }

    int16_t state = s_radio.sleep(true);
    if (state != RADIOLIB_ERR_NONE) {
        ESP_LOGW(TAG, "SX1262 sleep failed: %d", (int)state);
    }
    fem_sleep_and_hold(s_fem);
    s_initialized = false;
}

tracker_fem_t radio_detected_fem(void)
{
    return s_fem;
}
