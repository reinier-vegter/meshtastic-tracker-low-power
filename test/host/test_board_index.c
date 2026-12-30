#include <stdio.h>
#include <string.h>

#include "board.h"

#ifndef EXPECT_BOARD_ID
#error "EXPECT_BOARD_ID must be defined by the test harness"
#endif

int main(void)
{
    const tracker_board_t *b = board_current();
    if (!b || strcmp(b->id, EXPECT_BOARD_ID) != 0) {
        fprintf(stderr, "FAIL board index selected %s, expected %s\n",
                b ? b->id : "(null)", EXPECT_BOARD_ID);
        return 1;
    }
    printf("board_index: %s selected\n", b->id);
    return 0;
}
