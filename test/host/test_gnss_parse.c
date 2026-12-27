#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "gnss_parse.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static const char *const k_gga =
    "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
static const char *const k_gsa =
    "$GPGSA,A,3,04,05,09,12,24,,,,,,,,2.5,1.3,2.1*39";
static const char *const k_rmc =
    "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A";
static const char *const k_rmc_zero =
    "$GPRMC,123519,A,0000.000,N,00000.000,E,0.0,0.0,230394,0.0,W*66";
static const char *const k_gga_zero =
    "$GPGGA,123519,0000.000,N,00000.000,E,1,08,0.9,10.0,M,0.0,M,,*4F";
static const char *const k_gga_nohdop =
    "$GPGGA,123519,4807.038,N,01131.000,E,1,08,,545.4,M,46.9,M,,*60";
static const char *const k_rmc_v =
    "$GPRMC,123519,V,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*7D";
static const char *const k_gga_q0 =
    "$GPGGA,123519,4807.038,N,01131.000,E,0,08,0.9,545.4,M,46.9,M,,*46";
static const char *const k_rmc_nodate =
    "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,,003.1,W*65";
static const char *const k_gga_gn =
    "$GNGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*59";
static const char *const k_rmc_gn =
    "$GNRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*74";

static long absl(long v)
{
    return v < 0 ? -v : v;
}

static int expect_basic_fix(const gnss_fix_data_t *fix)
{
    const int32_t want_lat = 481173000; /* 48.1173 deg * 1e7 */
    const int32_t want_lon = 115166667; /* 11 deg 31.000' = 11.5166667 deg */
    CHECK(fix->valid);
    CHECK(absl((long)fix->lat_e7 - want_lat) <= 100);
    CHECK(absl((long)fix->lon_e7 - want_lon) <= 100);
    CHECK(fix->alt_m == 545);
    CHECK(fix->epoch_s == 764426119u); /* 1994-03-23 12:35:19 UTC */
    CHECK(fix->sats == 8);
    return 0;
}

static int test_basic_and_gsa(void)
{
    gnss_parser_t p;
    gnss_parser_init(&p);
    gnss_fix_data_t fix;

    gnss_parser_feed(&p, k_gga);
    CHECK(!gnss_parser_take_fix(&p, &fix)); /* needs RMC too */

    gnss_parser_feed(&p, k_gsa);
    gnss_parser_feed(&p, k_rmc);
    CHECK(gnss_parser_take_fix(&p, &fix));
    if (expect_basic_fix(&fix) != 0) return 1;
    CHECK(fix.hdop_centi == 90); /* GGA HDOP 0.9 preferred over GSA */
    CHECK(fix.pdop_centi == 250);
    CHECK(fix.vdop_centi == 210);
    return 0;
}

static int test_gsa_hdop_fallback(void)
{
    gnss_parser_t p;
    gnss_parser_init(&p);
    gnss_fix_data_t fix;

    gnss_parser_feed(&p, k_gga_nohdop);
    gnss_parser_feed(&p, k_gsa);
    gnss_parser_feed(&p, k_rmc);
    CHECK(gnss_parser_take_fix(&p, &fix));
    if (expect_basic_fix(&fix) != 0) return 1;
    CHECK(fix.hdop_centi == 130); /* GSA HDOP fallback 1.3 */
    return 0;
}

static int test_rejections(void)
{
    gnss_parser_t p;
    gnss_fix_data_t fix;
    gnss_parser_init(&p);

    /* Bad checksum, quality 0 GGA and status V RMC must be ignored. */
    gnss_parser_feed(&p, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*00");
    gnss_parser_feed(&p, k_gga_q0);
    gnss_parser_feed(&p, k_rmc_v);
    gnss_parser_feed(&p, k_rmc_nodate);
    CHECK(!gnss_parser_take_fix(&p, &fix));

    /* Valid GGA + RMC with invalid (0,0) coordinates is rejected and resets the pair. */
    gnss_parser_init(&p);
    gnss_parser_feed(&p, k_gga_zero);
    gnss_parser_feed(&p, k_rmc_zero);
    CHECK(!gnss_parser_take_fix(&p, &fix));

    /* A following good pair is accepted. */
    gnss_parser_feed(&p, k_gga);
    gnss_parser_feed(&p, k_rmc);
    CHECK(gnss_parser_take_fix(&p, &fix));
    if (expect_basic_fix(&fix) != 0) return 1;

    /* Non-GNSS talker ignored. */
    gnss_parser_init(&p);
    gnss_parser_feed(&p, "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47");
    gnss_parser_feed(&p, "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A");
    CHECK(gnss_parser_take_fix(&p, &fix));
    return 0;
}

static int test_gn_talker(void)
{
    gnss_parser_t p;
    gnss_fix_data_t fix;
    gnss_parser_init(&p);
    gnss_parser_feed(&p, k_gga_gn);
    gnss_parser_feed(&p, k_rmc_gn);
    CHECK(gnss_parser_take_fix(&p, &fix));
    if (expect_basic_fix(&fix) != 0) return 1;
    return 0;
}

int main(void)
{
    if (test_basic_and_gsa() != 0) return 1;
    if (test_gsa_hdop_fallback() != 0) return 1;
    if (test_rejections() != 0) return 1;
    if (test_gn_talker() != 0) return 1;
    printf("gnss_parse: all checks passed\n");
    return 0;
}
