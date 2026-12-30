#include "board.h"

#include "boards_generated.h"

#include <string.h>

#ifndef TRACKER_BOARD_INDEX
#define TRACKER_BOARD_INDEX 0
#endif

_Static_assert(TRACKER_BOARD_INDEX >= 0 &&
                   (size_t)TRACKER_BOARD_INDEX < sizeof(g_boards) / sizeof(g_boards[0]),
               "TRACKER_BOARD_INDEX does not name a generated board");

size_t board_count(void)
{
    return sizeof(g_boards) / sizeof(g_boards[0]);
}

const tracker_board_t *board_current(void)
{
    return &g_boards[TRACKER_BOARD_INDEX];
}

const tracker_board_t *board_at(size_t index)
{
    return index < board_count() ? &g_boards[index] : NULL;
}

const tracker_board_t *board_by_id(const char *id)
{
    if (!id) {
        return NULL;
    }
    for (size_t i = 0; i < board_count(); i++) {
        if (strcmp(g_boards[i].id, id) == 0) {
            return &g_boards[i];
        }
    }
    return NULL;
}
