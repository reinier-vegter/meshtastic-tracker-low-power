#include "gnss_parse.h"

#include <limits.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "minmea.h"

static bool coords_valid(float lat, float lon)
{
    if (!isfinite(lat) || !isfinite(lon)) {
        return false;
    }
    if (lat < -90.0f || lat > 90.0f || lon < -180.0f || lon > 180.0f) {
        return false;
    }
    if (lat == 0.0f && lon == 0.0f) {
        return false;
    }
    return true;
}

static uint16_t dop_centi(const struct minmea_float *f)
{
    if (!f || f->scale == 0) {
        return 0;
    }
    float v = minmea_tofloat(f);
    if (!isfinite(v) || v < 0.0f) {
        return 0;
    }
    long rounded = lroundf(v * 100.0f);
    if (rounded < 0) {
        rounded = 0;
    }
    if (rounded > UINT16_MAX) {
        rounded = UINT16_MAX;
    }
    return (uint16_t)rounded;
}

static bool talker_supported(const char *line)
{
    char talker[3];
    if (!minmea_talker_id(talker, line)) {
        return false;
    }
    if (talker[0] != 'G') {
        return false;
    }
    return talker[1] == 'P' || talker[1] == 'N' || talker[1] == 'L' || talker[1] == 'B';
}

static void handle_gga(gnss_parser_t *st, const char *line)
{
    struct minmea_sentence_gga gga;
    if (!minmea_parse_gga(&gga, line) || gga.fix_quality <= 0) {
        return;
    }

    st->gga_lat = minmea_tocoord(&gga.latitude);
    st->gga_lon = minmea_tocoord(&gga.longitude);
    st->gga_coords_ok = coords_valid(st->gga_lat, st->gga_lon);

    float alt = minmea_tofloat(&gga.altitude);
    st->alt_m = isfinite(alt) ? (int32_t)lroundf(alt) : 0;

    int sats = gga.satellites_tracked;
    st->sats = sats < 0 ? 0 : (sats > 255 ? 255 : (uint8_t)sats);
    st->gga_hdop_centi = dop_centi(&gga.hdop);
    st->have_gga = true;
}

static void handle_rmc(gnss_parser_t *st, const char *line)
{
    struct minmea_sentence_rmc rmc;
    if (!minmea_parse_rmc(&rmc, line) || !rmc.valid) {
        return;
    }

    struct timespec ts;
    if (minmea_gettime(&ts, &rmc.date, &rmc.time) != 0) {
        return;
    }
    if (ts.tv_sec <= 0 || (uint64_t)ts.tv_sec > (uint64_t)UINT32_MAX) {
        return;
    }

    st->rmc_lat = minmea_tocoord(&rmc.latitude);
    st->rmc_lon = minmea_tocoord(&rmc.longitude);
    st->rmc_coords_ok = coords_valid(st->rmc_lat, st->rmc_lon);
    st->epoch_s = (uint32_t)ts.tv_sec;
    st->have_rmc = true;
}

static void handle_gsa(gnss_parser_t *st, const char *line)
{
    struct minmea_sentence_gsa gsa;
    if (!minmea_parse_gsa(&gsa, line)) {
        return;
    }
    if (gsa.fix_type < MINMEA_GPGSA_FIX_2D) {
        return;
    }
    /* Prefer the first GSA that reports a fix; ignore later constellation duplicates. */
    if (st->have_gsa) {
        return;
    }
    st->gsa_pdop_centi = dop_centi(&gsa.pdop);
    st->gsa_vdop_centi = dop_centi(&gsa.vdop);
    st->gsa_hdop_centi = dop_centi(&gsa.hdop);
    st->have_gsa = true;
}

void gnss_parser_init(gnss_parser_t *p)
{
    if (p != NULL) {
        memset(p, 0, sizeof(*p));
    }
}

void gnss_parser_feed(gnss_parser_t *p, const char *line)
{
    if (p == NULL || line == NULL || !talker_supported(line)) {
        return;
    }
    switch (minmea_sentence_id(line, true)) {
    case MINMEA_SENTENCE_GGA:
        handle_gga(p, line);
        break;
    case MINMEA_SENTENCE_RMC:
        handle_rmc(p, line);
        break;
    case MINMEA_SENTENCE_GSA:
        handle_gsa(p, line);
        break;
    default:
        break;
    }
}

bool gnss_parser_take_fix(gnss_parser_t *p, gnss_fix_data_t *fix)
{
    if (p == NULL || fix == NULL || !p->have_gga || !p->have_rmc) {
        return false;
    }

    float lat;
    float lon;
    if (p->gga_coords_ok) {
        lat = p->gga_lat;
        lon = p->gga_lon;
    } else if (p->rmc_coords_ok) {
        lat = p->rmc_lat;
        lon = p->rmc_lon;
    } else {
        /* Invalid coordinates: drop the pair and keep listening. */
        p->have_gga = false;
        p->have_rmc = false;
        return false;
    }

    memset(fix, 0, sizeof(*fix));
    fix->lat_e7 = (int32_t)llround((double)lat * 1e7);
    fix->lon_e7 = (int32_t)llround((double)lon * 1e7);
    fix->alt_m = p->alt_m;
    fix->epoch_s = p->epoch_s;
    fix->sats = p->sats;
    fix->hdop_centi = p->gga_hdop_centi ? p->gga_hdop_centi : p->gsa_hdop_centi;
    fix->pdop_centi = p->have_gsa ? p->gsa_pdop_centi : 0;
    fix->vdop_centi = p->have_gsa ? p->gsa_vdop_centi : 0;
    fix->valid = true;
    return true;
}
