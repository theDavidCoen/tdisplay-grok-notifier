#pragma once

#include <Arduino.h>

struct DeviceConfig {
  String apiKey;
  String apiBase;  // default https://api.cursor.com
};

void configBegin();
bool configLoad(DeviceConfig &out);
void configSave(const DeviceConfig &cfg);
void configClear();
bool configHasKey(const DeviceConfig &cfg);
