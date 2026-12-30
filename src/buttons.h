#pragma once

#include <Arduino.h>

enum ButtonEvent {
  BTN_NONE = 0,
  BTN_A_SHORT,
  BTN_B_SHORT,
  BTN_B_LONG,
  BTN_BOTH_LONG
};

void buttonsBegin();
ButtonEvent buttonsPoll();
bool buttonsBothDown();
bool buttonsHeldAtBoot(uint32_t holdMs);
