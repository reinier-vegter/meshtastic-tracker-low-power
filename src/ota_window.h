#pragma once

#include <stdbool.h>
#include <stdint.h>

/* Base window always runs; while connected it may extend by extension_ms. */
static inline bool ota_window_should_continue(uint32_t elapsed_ms, uint32_t window_ms,
                                              uint32_t extension_ms, bool connected)
{
    if (elapsed_ms < window_ms) {
        return true;
    }
    return connected && elapsed_ms < window_ms + extension_ms;
}
