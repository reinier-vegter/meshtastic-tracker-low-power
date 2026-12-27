#include <time.h>

/* UTC struct tm to epoch seconds; newlib in ESP-IDF does not provide timegm(). */
time_t minmea_timegm(const struct tm *tm)
{
    int y = tm->tm_year + 1900;
    unsigned m = (unsigned)(tm->tm_mon + 1);
    unsigned d = (unsigned)tm->tm_mday;
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? (unsigned)-3 : 9u)) + 2u) / 5u + d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    long long days = (long long)era * 146097LL + (long long)doe - 719468LL;
    return (time_t)(days * 86400LL + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec);
}
