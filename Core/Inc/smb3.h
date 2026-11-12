#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * Super Mario Bros. 3 on the stock NES core (smb3_mario.c).
 */

/** Mode 0x20 holds SMB3 (running, or suspended behind the clock). */
bool smb3_is_loaded(void);
/** SMB3 is the running game. */
bool smb3_is_running(void);

/**
 * The game-select menu picked SMB3 (`smb3`) or SMB2 while `mode_on_open` was
 * running. Returns true if the menu has to force the switch (both are mode
 * 0x20, which stock takes for "already running").
 */
bool smb3_pick(bool smb3, uint16_t mode_on_open);

gamepad_t smb3_buttons(gamepad_t gamepad);
