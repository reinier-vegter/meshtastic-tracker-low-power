#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Parsed GNSS fix, independent of ESP-IDF (host-testable). */
typedef struct {
    bool valid;
    int32_t lat_e7;
    int32_t lon_e7;
    int32_t alt_m;
    uint32_t epoch_s;
    uint8_t sats;
    uint16_t hdop_centi;
    uint16_t pdop_centi;
    uint16_t vdop_centi;
} gnss_fix_data_t;

typedef struct {
    bool have_gga;
    bool gga_coords_ok;
    float gga_lat;
    float gga_lon;
    int32_t alt_m;
    uint8_t sats;
    uint16_t gga_hdop_centi;

    bool have_rmc;
    bool rmc_coords_ok;
    float rmc_lat;
    float rmc_lon;
    uint32_t epoch_s;

    bool have_gsa;
    uint16_t gsa_pdop_centi;
    uint16_t gsa_vdop_centi;
    uint16_t gsa_hdop_centi;
} gnss_parser_t;

void gnss_parser_init(gnss_parser_t *p);

/* Feeds one complete NMEA sentence starting with '$' (without CR/LF). Recognizes
 * GP/GN/GL/GB talkers; accepts GGA with fix_quality > 0 and RMC with status A and a
 * valid date/time; uses the first GSA with a 2D/3D fix for DOP fallback. */
void gnss_parser_feed(gnss_parser_t *p, const char *line);

/* When both GGA and RMC are present and at least one carries valid non-zero
 * coordinates, fills *fix and returns true. Rejects (0,0)/out-of-range pairs. */
bool gnss_parser_take_fix(gnss_parser_t *p, gnss_fix_data_t *fix);
