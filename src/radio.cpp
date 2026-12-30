#include "radio.h"

#include "board.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "fem_power.h"
#include "hal/ESP-IDF/EspHal.h"
#include "RadioLib.h"

namespace {

constexpr char TAG[] = "radio";
constexpr uint32_t FEM_POWER_UP_DELAY_US = 1000;
constexpr uint32_t FEM_DETECT_DELAY_US = 1000;
constexpr uint32_t FEM_TX_DELAY_US = 1000;
constexpr uint32_t RADIO_POWER_UP_DELAY_US = 5000;
constexpr uint32_t RF95_SWITCH_DELAY_US = 200;
constexpr size_t RADIO_MAX_PACKET_LENGTH = 255;

struct ActiveRadio {
    EspHal *hal = nullptr;
    Module *mod = nullptr;
    SX126x *sx = nullptr;
    SX1278 *rf = nullptr;
    tracker_radio_desc_t desc = {};
};

ActiveRadio s_active;
bool s_initialized = false;
tracker_fem_t s_fem = TRACKER_FEM_AUTO;
tracker_fem_kind_t s_fem_kind = TRACKER_FEM_KIND_NONE;

enum class FemRequestResult { OK, INVALID };

void release_pin_hold(int8_t pin)
{
    if (pin < 0) {
        return;
    }
    esp_err_t err = gpio_hold_dis((gpio_num_t)pin);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "gpio_hold_dis(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void hold_pin(int8_t pin)
{
    if (pin < 0) {
        return;
    }
    esp_err_t err = gpio_hold_en((gpio_num_t)pin);
    if (err != ESP_OK && err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "gpio_hold_en(%d) failed: %s", (int)pin, esp_err_to_name(err));
    }
}

void configure_pin(int8_t pin, gpio_mode_t mode, bool level)
{
    if (pin < 0) {
        return;
    }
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
        gpio_set_level((gpio_num_t)pin, level ? 1 : 0);
    }
}

void foreach_fem_pin(const tracker_fem_desc_t *f, void (*fn)(int8_t, bool), bool arg)
{
    const int8_t pins[5] = {f->pa_power, f->gc_csd, f->gc_tx_en, f->kct_csd, f->kct_ctx};
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        int8_t p = pins[i];
        if (p < 0) {
            continue;
        }
        bool seen = false;
        for (size_t j = 0; j < i; j++) {
            if (pins[j] == p) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            fn(p, arg);
        }
    }
}

void release_pin_cb(int8_t pin, bool) { release_pin_hold(pin); }
void hold_pin_cb(int8_t pin, bool) { hold_pin(pin); }
void off_pin_cb(int8_t pin, bool) { configure_pin(pin, GPIO_MODE_OUTPUT, false); }

void fem_release_holds(void)
{
    const tracker_fem_desc_t *f = &board_current()->fem;
    if (board_current()->fem.kind == TRACKER_FEM_KIND_NONE) {
        return;
    }
    foreach_fem_pin(f, release_pin_cb, false);
}

FemRequestResult fem_begin(const tracker_config_t *cfg)
{
    const tracker_fem_desc_t *f = &board_current()->fem;
    s_fem_kind = f->kind;
    if (f->kind == TRACKER_FEM_KIND_NONE) {
        s_fem = TRACKER_FEM_AUTO;
        if (cfg->fem != TRACKER_FEM_AUTO) {
            ESP_LOGE(TAG, "FEM %d requested on a board without a supported FEM", (int)cfg->fem);
            return FemRequestResult::INVALID;
        }
        return FemRequestResult::OK;
    }
    if (f->kind == TRACKER_FEM_KIND_KCT8103L && cfg->fem == TRACKER_FEM_GC1109) {
        ESP_LOGE(TAG, "GC1109 requested on a KCT8103L-only board");
        return FemRequestResult::INVALID;
    }
    if (f->kind == TRACKER_FEM_KIND_GC1109 && cfg->fem == TRACKER_FEM_KCT8103L) {
        ESP_LOGE(TAG, "KCT8103L requested on a GC1109-only board");
        return FemRequestResult::INVALID;
    }

    fem_release_holds();
    configure_pin(f->pa_power, GPIO_MODE_OUTPUT, true);
    esp_rom_delay_us(FEM_POWER_UP_DELAY_US);

    if (f->kind == TRACKER_FEM_KIND_BOTH && cfg->fem == TRACKER_FEM_AUTO) {
        // Release CSD and read the board-revision level: high = KCT8103L, low = GC1109.
        const int8_t detect_pin = f->gc_csd >= 0 ? f->gc_csd : f->kct_csd;
        configure_pin(detect_pin, GPIO_MODE_INPUT, false);
        esp_rom_delay_us(FEM_DETECT_DELAY_US);
        s_fem = gpio_get_level((gpio_num_t)detect_pin) == 1 ? TRACKER_FEM_KCT8103L
                                                            : TRACKER_FEM_GC1109;
    } else if (f->kind == TRACKER_FEM_KIND_KCT8103L ||
               (f->kind == TRACKER_FEM_KIND_BOTH && cfg->fem == TRACKER_FEM_KCT8103L)) {
        s_fem = TRACKER_FEM_KCT8103L;
    } else {
        s_fem = TRACKER_FEM_GC1109;
    }

    if (s_fem == TRACKER_FEM_KCT8103L) {
        configure_pin(f->kct_csd, GPIO_MODE_OUTPUT, true);
        configure_pin(f->kct_ctx, GPIO_MODE_OUTPUT, false);
    } else {
        configure_pin(f->gc_csd, GPIO_MODE_OUTPUT, true);
        configure_pin(f->gc_tx_en, GPIO_MODE_OUTPUT, false);
    }
    return FemRequestResult::OK;
}

void fem_tx_on(void)
{
    if (s_fem_kind == TRACKER_FEM_KIND_NONE) {
        return;
    }
    const tracker_fem_desc_t *f = &board_current()->fem;
    if (s_fem == TRACKER_FEM_KCT8103L) {
        configure_pin(f->pa_power, GPIO_MODE_OUTPUT, true);
        configure_pin(f->kct_csd, GPIO_MODE_OUTPUT, true);
        configure_pin(f->kct_ctx, GPIO_MODE_OUTPUT, true);
    } else {
        configure_pin(f->gc_csd, GPIO_MODE_OUTPUT, true);
        configure_pin(f->gc_tx_en, GPIO_MODE_OUTPUT, true);
    }
    esp_rom_delay_us(FEM_TX_DELAY_US);
}

void fem_tx_off(void)
{
    if (s_fem_kind == TRACKER_FEM_KIND_NONE) {
        return;
    }
    const tracker_fem_desc_t *f = &board_current()->fem;
    if (s_fem == TRACKER_FEM_KCT8103L) {
        configure_pin(f->kct_ctx, GPIO_MODE_OUTPUT, false);
    } else {
        configure_pin(f->gc_tx_en, GPIO_MODE_OUTPUT, false);
    }
}

void fem_sleep_and_hold(void)
{
    if (s_fem_kind == TRACKER_FEM_KIND_NONE) {
        return;
    }
    const tracker_fem_desc_t *f = &board_current()->fem;
    if (s_fem == TRACKER_FEM_KCT8103L) {
        configure_pin(f->kct_csd, GPIO_MODE_OUTPUT, false);
        configure_pin(f->kct_ctx, GPIO_MODE_OUTPUT, false);
        configure_pin(f->pa_power, GPIO_MODE_OUTPUT, false);
        hold_pin(f->pa_power);
        hold_pin(f->kct_csd);
        hold_pin(f->kct_ctx);
    } else {
        // GC1109 PA_EN low drops the FEM to uA level; keep the rail enabled as Meshtastic does.
        configure_pin(f->gc_csd, GPIO_MODE_OUTPUT, false);
        configure_pin(f->gc_tx_en, GPIO_MODE_OUTPUT, false);
        configure_pin(f->pa_power, GPIO_MODE_OUTPUT, true);
        hold_pin(f->pa_power);
        hold_pin(f->gc_csd);
        hold_pin(f->gc_tx_en);
    }
}

void fem_safe_off_all(void)
{
    const tracker_fem_desc_t *f = &board_current()->fem;
    if (f->kind == TRACKER_FEM_KIND_NONE) {
        return;
    }
    foreach_fem_pin(f, release_pin_cb, false);
    foreach_fem_pin(f, off_pin_cb, false);
    foreach_fem_pin(f, hold_pin_cb, false);
}

void radio_power_on_pins(void)
{
    const tracker_rails_desc_t *r = &board_current()->rails;
    release_pin_hold(r->sx_power_en);
    configure_pin(r->sx_power_en, GPIO_MODE_OUTPUT, true);
    release_pin_hold(r->ant_sw);
    configure_pin(r->ant_sw, GPIO_MODE_OUTPUT, true);
    if (r->sx_power_en >= 0) {
        esp_rom_delay_us(RADIO_POWER_UP_DELAY_US);
    }
}

void radio_power_off_pins(void)
{
    const tracker_rails_desc_t *r = &board_current()->rails;
    if (r->sx_power_en >= 0) {
        configure_pin(r->sx_power_en, GPIO_MODE_OUTPUT, false);
        hold_pin(r->sx_power_en);
    }
    if (r->ant_sw >= 0) {
        configure_pin(r->ant_sw, GPIO_MODE_OUTPUT, false);
        hold_pin(r->ant_sw);
    }
}

uint32_t pin_arg(int8_t pin)
{
    return pin < 0 ? (uint32_t)RADIOLIB_NC : (uint32_t)pin;
}

const char *radio_type_name(tracker_radio_type_t type)
{
    switch (type) {
    case TRACKER_RADIO_SX1262: return "SX1262";
    case TRACKER_RADIO_SX1268: return "SX1268";
    case TRACKER_RADIO_LLCC68: return "LLCC68";
    case TRACKER_RADIO_RF95: return "RF95";
    default: return "radio";
    }
}

RadioLibTCXOVoltage_t tcxo_from_tenths(int8_t tenths)
{
    switch (tenths) {
    case 16: return RadioLibTCXOVoltage_t::Voltage1V6;
    case 17: return RadioLibTCXOVoltage_t::Voltage1V7;
    case 18: return RadioLibTCXOVoltage_t::Voltage1V8;
    case 22: return RadioLibTCXOVoltage_t::Voltage2V2;
    case 24: return RadioLibTCXOVoltage_t::Voltage2V4;
    case 27: return RadioLibTCXOVoltage_t::Voltage2V7;
    case 30: return RadioLibTCXOVoltage_t::Voltage3V0;
    case 33: return RadioLibTCXOVoltage_t::Voltage3V3;
    default: return RadioLibTCXOVoltage_t::VoltageNone;
    }
}

int8_t effective_power(const tracker_radio_desc_t &rad, const tracker_config_t *cfg)
{
    int power = cfg->tx_power_dbm;
    if (s_fem_kind != TRACKER_FEM_KIND_NONE) {
        power = fem_power_convert((int)s_fem, power);
    }
    if (rad.type == TRACKER_RADIO_RF95) {
        const int max_power = rad.rf95_rfo ? 15 : rad.max_power;
        if (power > max_power) {
            power = max_power;
        }
        if (power < -4) {
            power = -4;
        }
    } else {
        if (power > rad.max_power) {
            power = rad.max_power;
        }
        if (power < -9) {
            power = -9;
        }
    }
    return (int8_t)power;
}

ConfigLoRa_t build_lora_config(const tracker_config_t *cfg, int8_t power)
{
    ConfigLoRa_t out = {};
    out.frequency = cfg->freq_hz;
    out.bandwidth = (uint32_t)(cfg->bw_khz * 1000.0f + 0.5f);
    out.spreadingFactor = cfg->sf;
    out.codingRate = cfg->cr;
    out.syncWord = cfg->sync_word;
    out.power = power;
    out.preambleLength = cfg->preamble_len;
    return out;
}

void destroy_sx()
{
    if (s_active.sx) {
        switch (s_active.desc.type) {
        case TRACKER_RADIO_SX1262:
            delete static_cast<SX1262 *>(s_active.sx);
            break;
        case TRACKER_RADIO_SX1268:
            delete static_cast<SX1268 *>(s_active.sx);
            break;
        case TRACKER_RADIO_LLCC68:
            delete static_cast<LLCC68 *>(s_active.sx);
            break;
        default:
            break;
        }
        s_active.sx = nullptr;
    }
    s_active.rf = nullptr;
}

void destroy_radio_objects()
{
    destroy_sx();
    if (s_active.mod) {
        delete s_active.mod;
        s_active.mod = nullptr;
    }
    if (s_active.hal) {
        delete s_active.hal;
        s_active.hal = nullptr;
    }
}

void cleanup_failed_sx(EspHal *hal, Module *mod, SX126x *sx, const tracker_radio_desc_t &rad)
{
    if (sx) {
        (void)sx->sleep(true);
        switch (rad.type) {
        case TRACKER_RADIO_SX1262: delete static_cast<SX1262 *>(sx); break;
        case TRACKER_RADIO_SX1268: delete static_cast<SX1268 *>(sx); break;
        case TRACKER_RADIO_LLCC68: delete static_cast<LLCC68 *>(sx); break;
        default: break;
        }
    }
    delete mod;
    delete hal;
}

SX126x *make_sx(Module *mod, tracker_radio_type_t type)
{
    switch (type) {
    case TRACKER_RADIO_SX1262: return new SX1262(mod);
    case TRACKER_RADIO_SX1268: return new SX1268(mod);
    case TRACKER_RADIO_LLCC68: return new LLCC68(mod);
    default: return nullptr;
    }
}

bool start_sx_attempt(const tracker_radio_desc_t &rad, const tracker_config_t *cfg,
                      bool use_tcxo)
{
    EspHal *hal = new EspHal(rad.sck, rad.miso, rad.mosi, SPI2_HOST);
    Module *mod = new Module(hal, pin_arg(rad.cs), pin_arg(rad.irq), pin_arg(rad.rst),
                             pin_arg(rad.busy));
    SX126x *sx = make_sx(mod, rad.type);
    if (!sx) {
        delete mod;
        delete hal;
        return false;
    }
    sx->tcxoVoltage = use_tcxo ? tcxo_from_tenths(rad.tcxo_tenths_v)
                               : RadioLibTCXOVoltage_t::VoltageNone;
    sx->useRegulatorLDO = false;

    ConfigLoRa_t lora_cfg = build_lora_config(cfg, effective_power(rad, cfg));
    int16_t state = RADIOLIB_ERR_UNKNOWN;
    switch (rad.type) {
    case TRACKER_RADIO_SX1262:
        state = static_cast<SX1262 *>(sx)->begin(lora_cfg);
        break;
    case TRACKER_RADIO_SX1268:
        state = static_cast<SX1268 *>(sx)->begin(lora_cfg);
        break;
    case TRACKER_RADIO_LLCC68:
        state = static_cast<LLCC68 *>(sx)->begin(lora_cfg);
        break;
    default:
        break;
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = sx->setDio2AsRfSwitch(rad.dio2_rf_switch);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = sx->setCurrentLimit(140.0f);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = sx->setCRC(RADIOLIB_SX126X_LORA_CRC_ON);
    }
    if (state == RADIOLIB_ERR_NONE) {
        state = sx->explicitHeader();
    }
    if (state == RADIOLIB_ERR_NONE && rad.pa_ramp > 0) {
        state = sx->setPaRampTime((uint8_t)rad.pa_ramp);
    }
    if (state == RADIOLIB_ERR_NONE && (rad.rxen >= 0 || rad.txen >= 0)) {
        sx->setRfSwitchPins(pin_arg(rad.rxen), pin_arg(rad.txen));
    }
    if (state != RADIOLIB_ERR_NONE) {
        cleanup_failed_sx(hal, mod, sx, rad);
        return false;
    }
    s_active.hal = hal;
    s_active.mod = mod;
    s_active.sx = sx;
    s_active.desc = rad;
    s_active.rf = nullptr;
    ESP_LOGI(TAG, "radio ready: %s board=%s (%d dBm)", radio_type_name(rad.type),
             board_current()->id, (int)lora_cfg.power);
    return true;
}

void configure_rf95_switch(const tracker_radio_desc_t &rad, bool tx)
{
    if (rad.txen >= 0) {
        configure_pin(rad.txen, GPIO_MODE_OUTPUT, tx);
    }
    if (rad.rxen >= 0) {
        configure_pin(rad.rxen, GPIO_MODE_OUTPUT, !tx);
    }
    if (tx && (rad.rxen >= 0 || rad.txen >= 0)) {
        esp_rom_delay_us(RF95_SWITCH_DELAY_US);
    }
}

void cleanup_failed_rf95(EspHal *hal, Module *mod, SX1278 *rf)
{
    if (rf) {
        (void)rf->sleep();
        delete rf;
    }
    delete mod;
    delete hal;
}

bool start_rf95(const tracker_radio_desc_t &rad, const tracker_config_t *cfg)
{
    configure_rf95_switch(rad, false);
    EspHal *hal = new EspHal(rad.sck, rad.miso, rad.mosi, SPI2_HOST);
    Module *mod = new Module(hal, pin_arg(rad.cs), pin_arg(rad.irq), pin_arg(rad.rst),
                             RADIOLIB_NC);
    SX1278 *rf = new SX1278(mod);
    ConfigLoRa_t lora_cfg = build_lora_config(cfg, effective_power(rad, cfg));
    int16_t state = rf->begin(lora_cfg);
    if (state == RADIOLIB_ERR_NONE) {
        state = rf->setCurrentLimit(140);
    }
    if (state == RADIOLIB_ERR_NONE && rad.rf95_rfo) {
        state = rf->setOutputPower(lora_cfg.power, true);
    }
    if (state != RADIOLIB_ERR_NONE) {
        cleanup_failed_rf95(hal, mod, rf);
        return false;
    }
    s_active.hal = hal;
    s_active.mod = mod;
    s_active.rf = rf;
    s_active.sx = nullptr;
    s_active.desc = rad;
    ESP_LOGI(TAG, "radio ready: RF95 board=%s (%d dBm)", board_current()->id,
             (int)lora_cfg.power);
    return true;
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
    if (board_current()->radio_count == 0) {
        ESP_LOGE(TAG, "board %s has no supported radio descriptor", board_current()->id);
        return ESP_ERR_INVALID_ARG;
    }
    if (fem_begin(cfg) != FemRequestResult::OK) {
        return ESP_ERR_INVALID_ARG;
    }
    radio_power_on_pins();

    const tracker_board_t *board = board_current();
    for (uint8_t i = 0; i < board->radio_count; i++) {
        const tracker_radio_desc_t &rad = board->radios[i];
        bool selected = false;
        if (rad.type == TRACKER_RADIO_RF95) {
            selected = start_rf95(rad, cfg);
        } else {
            const bool use_tcxo = rad.tcxo_tenths_v != 0;
            selected = start_sx_attempt(rad, cfg, use_tcxo);
            if (!selected && rad.tcxo_optional && use_tcxo) {
                // Bounded retry for TCXO_OPTIONAL boards: try XTAL instead.
                selected = start_sx_attempt(rad, cfg, false);
            }
        }
        if (selected) {
            s_initialized = true;
            if (s_fem_kind != TRACKER_FEM_KIND_NONE) {
                ESP_LOGI(TAG, "LoRa ready (%s FEM, requested %d dBm)",
                         s_fem == TRACKER_FEM_KCT8103L ? "KCT8103L" : "GC1109",
                         (int)cfg->tx_power_dbm);
            }
            return ESP_OK;
        }
        destroy_radio_objects();
    }

    ESP_LOGE(TAG, "no supported radio responded on board %s", board->id);
    if (s_fem_kind != TRACKER_FEM_KIND_NONE) {
        fem_sleep_and_hold();
    }
    radio_power_off_pins();
    return ESP_FAIL;
}

esp_err_t radio_tx(const uint8_t *data, size_t len)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (data == nullptr || len == 0 || len > RADIO_MAX_PACKET_LENGTH) {
        return ESP_ERR_INVALID_ARG;
    }

    fem_tx_on();
    bool rf95_tx_switch = false;
    if (s_active.rf) {
        configure_rf95_switch(s_active.desc, true);
        rf95_tx_switch = true;
    }
    int16_t state = s_active.sx ? s_active.sx->transmit(data, len)
                                : s_active.rf->transmit(data, len);
    int16_t idle_state = s_active.sx ? s_active.sx->standby() : s_active.rf->standby();
    if (rf95_tx_switch) {
        configure_rf95_switch(s_active.desc, false);
    }
    fem_tx_off();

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
        /* Ensure power/FEM pins are safe even if the radio was never initialised. */
        fem_safe_off_all();
        radio_power_off_pins();
        return;
    }

    if (s_active.sx) {
        int16_t state = s_active.sx->sleep(true);
        if (state != RADIOLIB_ERR_NONE) {
            ESP_LOGW(TAG, "SX126x sleep failed: %d", (int)state);
        }
    } else if (s_active.rf) {
        int16_t state = s_active.rf->sleep();
        if (state != RADIOLIB_ERR_NONE) {
            ESP_LOGW(TAG, "RF95 sleep failed: %d", (int)state);
        }
        configure_rf95_switch(s_active.desc, false);
    }
    destroy_radio_objects();
    fem_sleep_and_hold();
    radio_power_off_pins();
    s_initialized = false;
}

tracker_fem_t radio_detected_fem(void)
{
    return s_fem;
}
