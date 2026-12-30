#include <stdio.h>
#include <string.h>
#include <math.h>

#include "board.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static int test_heltec_v4_parity(void)
{
    const tracker_board_t *b = board_current();
    CHECK(b != NULL);
    CHECK(strcmp(b->id, "heltec_v4") == 0);
    CHECK(b == board_by_id("heltec_v4"));
    CHECK(b->hw_model == 110); /* HELTEC_V4 */
    CHECK(b->flash_mb == 16);
    CHECK(b->soc == TRACKER_BOARD_SOC_ESP32S3);

    /* Existing firmware deliberately does not manage Heltec V4 VEXT (GPIO36). */
    CHECK(!b->rails.vext_managed && b->rails.vext_pin < 0);
    CHECK(b->rails.pin_power_en < 0 && b->rails.sx_power_en < 0);

    CHECK(b->fem.kind == TRACKER_FEM_KIND_BOTH);
    CHECK(b->fem.pa_power == 7);
    CHECK(b->fem.gc_csd == 2 && b->fem.gc_tx_en == 46);
    CHECK(b->fem.kct_csd == 2 && b->fem.kct_ctx == 5);

    CHECK(b->radio_count == 1);
    const tracker_radio_desc_t *r = &b->radios[0];
    CHECK(r->type == TRACKER_RADIO_SX1262);
    CHECK(r->sck == 9 && r->miso == 11 && r->mosi == 10);
    CHECK(r->cs == 8 && r->irq == 14 && r->rst == 12 && r->busy == 13);
    CHECK(r->rxen < 0 && r->txen < 0);
    CHECK(r->dio2_rf_switch && r->tcxo_tenths_v == 18);
    CHECK(r->max_power == 22);

    CHECK(b->gnss.rx == 39 && b->gnss.tx == 38 && b->gnss.baud == 9600);
    CHECK(b->gnss.enable_pin == 34 && !b->gnss.enable_active_high);
    CHECK(b->gnss.reset_pin == 42 && !b->gnss.reset_assert_high);
    CHECK(b->gnss.standby_pin == 40);

    CHECK(b->battery.kind == TRACKER_BATTERY_KIND_ADC);
    CHECK(b->battery.adc_unit == 0 && b->battery.adc_channel == 0);
    CHECK(b->battery.gpio == 1);
    CHECK(b->battery.ctrl_pin == 37 && b->battery.ctrl_active_high);
    CHECK(!b->battery.ctrl_pullup);
    CHECK(fabsf(b->battery.atten_db - 2.5f) < 0.001f);
    CHECK(fabsf(b->battery.multiplier - 5.1205f) < 0.001f);
    CHECK(!b->battery.has_custom_ocv);
    CHECK(b->battery.absent_mv == 2600);
    return 0;
}

static int test_catalog_invariants(void)
{
    const size_t n = board_count();
    CHECK(n >= 30);
    bool have_esp32 = false, have_s3 = false, have_c3 = false;
    bool have_rf95 = false, have_sx1262 = false, have_sx1268 = false, have_llcc68 = false;
    bool have_fem_both = false, have_fem_kct = false;
    bool have_no_battery = false, have_custom_ocv = false;

    for (size_t k = 0; k < n; k++) {
        const tracker_board_t *b = board_at(k);
        CHECK(b != NULL);
        CHECK(board_by_id(b->id) == b);
        CHECK(b->id != NULL && b->display_name != NULL && b->display_name[0] != '\0');
        CHECK(b->hw_model > 0 && b->hw_model <= 255);
        CHECK(b->flash_mb == 4 || b->flash_mb == 8 || b->flash_mb == 16);
        if (b->soc == TRACKER_BOARD_SOC_ESP32) have_esp32 = true;
        if (b->soc == TRACKER_BOARD_SOC_ESP32S3) have_s3 = true;
        if (b->soc == TRACKER_BOARD_SOC_ESP32C3) have_c3 = true;
        CHECK(b->radio_count >= 1 && b->radio_count <= 4);
        for (uint8_t i = 0; i < b->radio_count; i++) {
            const tracker_radio_desc_t *r = &b->radios[i];
            CHECK(r->sck >= 0 && r->miso >= 0 && r->mosi >= 0);
            CHECK(r->cs >= 0 && r->irq >= 0);
            CHECK(r->tcxo_tenths_v == 0 || r->tcxo_tenths_v == 16 || r->tcxo_tenths_v == 17 ||
                  r->tcxo_tenths_v == 18 || r->tcxo_tenths_v == 22 || r->tcxo_tenths_v == 24 ||
                  r->tcxo_tenths_v == 27 || r->tcxo_tenths_v == 30 || r->tcxo_tenths_v == 33);
            CHECK(r->max_power >= 0 && r->max_power <= 22);
            switch (r->type) {
            case TRACKER_RADIO_RF95: have_rf95 = true; break;
            case TRACKER_RADIO_SX1262: have_sx1262 = true; break;
            case TRACKER_RADIO_SX1268: have_sx1268 = true; break;
            case TRACKER_RADIO_LLCC68: have_llcc68 = true; break;
            default: CHECK(false);
            }
        }
        if (b->fem.kind != TRACKER_FEM_KIND_NONE) {
            CHECK(b->fem.pa_power >= 0);
            if (b->fem.kind == TRACKER_FEM_KIND_BOTH) {
                have_fem_both = true;
                CHECK(b->fem.gc_csd >= 0 && b->fem.gc_tx_en >= 0);
                CHECK(b->fem.kct_csd >= 0 && b->fem.kct_ctx >= 0);
            } else if (b->fem.kind == TRACKER_FEM_KIND_KCT8103L) {
                have_fem_kct = true;
                CHECK(b->fem.kct_csd >= 0 && b->fem.kct_ctx >= 0);
            } else if (b->fem.kind == TRACKER_FEM_KIND_GC1109) {
                CHECK(b->fem.gc_csd >= 0 && b->fem.gc_tx_en >= 0);
            }
        }
        CHECK(b->gnss.rx >= 0 && b->gnss.tx >= 0);
        CHECK(b->gnss.baud >= 1200 && b->gnss.baud <= 921600);
        CHECK(b->gnss.enable_pin >= -1 && b->gnss.reset_pin >= -1 && b->gnss.standby_pin >= -1);

        if (b->battery.kind == TRACKER_BATTERY_KIND_NONE) {
            have_no_battery = true;
        } else {
            CHECK(b->battery.kind == TRACKER_BATTERY_KIND_ADC);
            CHECK(b->battery.adc_unit <= 1);
            CHECK(b->battery.adc_channel <= 9);
            CHECK(b->battery.gpio <= 48);
            CHECK(b->battery.ctrl_pin >= -1 && b->battery.ctrl_pin <= 48);
            CHECK(b->battery.multiplier > 0.0f);
            if (b->battery.has_custom_ocv) {
                have_custom_ocv = true;
                CHECK(b->battery.ocv_mv[0] > b->battery.ocv_mv[1]);
                CHECK(b->battery.absent_mv > 0);
            }
        }
    }
    CHECK(have_esp32 && have_s3 && have_c3);
    CHECK(have_rf95 && have_sx1262 && have_sx1268 && have_llcc68);
    CHECK(have_fem_both && have_fem_kct);
    CHECK(have_no_battery && have_custom_ocv);
    CHECK(board_by_id("not-a-board") == NULL);
    CHECK(board_by_id(NULL) == NULL);
    return 0;
}

int main(void)
{
    if (test_heltec_v4_parity() || test_catalog_invariants()) {
        return 1;
    }
    printf("board: all checks passed\n");
    return 0;
}
