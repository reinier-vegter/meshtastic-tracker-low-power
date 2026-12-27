#include <stdio.h>
#include <stdint.h>
#include "fem_power.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

#define FEM_GC1109 1
#define FEM_KCT8103L 2
#define FEM_AUTO 0

int main(void)
{
    /* Default 20 dBm requested output: upstream selects 9 (GC1109) / 7 (KCT8103L) dBm chip drive. */
    CHECK(fem_power_convert(FEM_GC1109, 20) == 9);
    CHECK(fem_power_convert(FEM_KCT8103L, 20) == 7);

    /* Table edges and intermediate values; 27 dBm = EU limit setting. */
    CHECK(fem_power_convert(FEM_GC1109, 22) == 11);
    CHECK(fem_power_convert(FEM_KCT8103L, 22) == 9);
    CHECK(fem_power_convert(FEM_GC1109, 27) == 18);
    CHECK(fem_power_convert(FEM_KCT8103L, 27) == 16);
    CHECK(fem_power_convert(FEM_GC1109, 14) == 3);
    CHECK(fem_power_convert(FEM_KCT8103L, 14) == 1);
    CHECK(fem_power_convert(FEM_GC1109, 10) == -1);
    CHECK(fem_power_convert(FEM_KCT8103L, 8) == -5);

    /* Minimum clamp (-9 dBm). */
    CHECK(fem_power_convert(FEM_GC1109, -9) == -9);
    CHECK(fem_power_convert(FEM_KCT8103L, -9) == -9);
    CHECK(fem_power_convert(FEM_GC1109, 0) == -9); /* raw -11 clamped */
    CHECK(fem_power_convert(FEM_KCT8103L, 0) == -9);

    /* Unknown/unset FEM passes requested power through, still clamped. */
    CHECK(fem_power_convert(FEM_AUTO, 14) == 14);
    CHECK(fem_power_convert(FEM_AUTO, -20) == -9);

    printf("fem_power: all checks passed\n");
    return 0;
}
