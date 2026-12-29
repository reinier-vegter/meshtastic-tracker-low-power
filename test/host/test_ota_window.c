#include "ota_window.h"

#include <stdio.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define BASE_MS 300000u
#define EXT_MS 600000u

static int test_window(void)
{
    CHECK(ota_window_should_continue(0, BASE_MS, EXT_MS, false));
    CHECK(ota_window_should_continue(BASE_MS - 1, BASE_MS, EXT_MS, false));
    CHECK(ota_window_should_continue(BASE_MS - 1, BASE_MS, EXT_MS, true));

    CHECK(!ota_window_should_continue(BASE_MS, BASE_MS, EXT_MS, false));
    CHECK(ota_window_should_continue(BASE_MS, BASE_MS, EXT_MS, true));
    CHECK(ota_window_should_continue(BASE_MS + EXT_MS - 1, BASE_MS, EXT_MS, true));
    CHECK(!ota_window_should_continue(BASE_MS + EXT_MS, BASE_MS, EXT_MS, true));
    CHECK(!ota_window_should_continue(BASE_MS + EXT_MS, BASE_MS, EXT_MS, false));
    CHECK(!ota_window_should_continue(BASE_MS + EXT_MS + 1, BASE_MS, EXT_MS, true));
    return 0;
}

int main(void)
{
    if (test_window() != 0) {
        return 1;
    }
    printf("ota_window: ok\n");
    return 0;
}
