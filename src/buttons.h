#pragma once

#include <Arduino.h>

enum ButtonEvent {
  BTN_NONE = 0,
  BTN_A_SHORT,
  BTN_B_SHORT,
  BTN_B_LONG,
  BTN_BOTH_LONG,
  BTN_A_HOLD_RESET
};

void buttonsBegin();
ButtonEvent buttonsPoll();
bool buttonsBothDown();
// Seconds remaining while a reset hold is in progress, else 0.
int buttonsResetCountdown();
