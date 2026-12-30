#pragma once

/* Applies board-level power rails (VEXT, PIN_POWER_EN, LORA_EN) described by the
 * selected board catalog entry. Safe to call repeatedly. */
void board_power_init(void);

/* Drives the rails to their off levels and holds them for deep sleep. */
void board_power_sleep(void);
