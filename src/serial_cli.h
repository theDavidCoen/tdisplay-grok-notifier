#pragma once

#include "config_store.h"

enum SerialCliAction {
  CLI_NONE = 0,
  CLI_CONFIG_CHANGED,
  CLI_RESET,
  CLI_REBOOT
};

void serialCliBegin();
SerialCliAction serialCliPoll(DeviceConfig &cfg);
