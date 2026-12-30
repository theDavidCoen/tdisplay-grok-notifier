#pragma once

#include <Arduino.h>

static constexpr size_t kApiKeyMax = 512;
static constexpr size_t kApiBaseMax = 120;
static constexpr size_t kSsidMax = 32;
static constexpr size_t kWifiPassMax = 64;
static constexpr int kWifiSlots = 3;

struct DeviceConfig {
  String apiKey;
  String apiBase;  // default https://api.cursor.com
  String wifiSsid[kWifiSlots];
  String wifiPass[kWifiSlots];
};

void configBegin();
bool configLoad(DeviceConfig &out);
void configSave(const DeviceConfig &cfg);
void configSaveWifiSlot(int slot, const String &ssid, const String &pass);
int configAddWifi(DeviceConfig &cfg, const String &ssid, const String &pass);
bool configDelWifi(DeviceConfig &cfg, int slot1);
void configSaveKey(const String &key);
void configSaveUrl(const String &url);
void configClear();
bool configHasKey(const DeviceConfig &cfg);
bool configHasWifi(const DeviceConfig &cfg);
int configWifiCount(const DeviceConfig &cfg);
const char *configWifiSsidOrEmpty(const DeviceConfig &cfg, int slot);
bool configWifiEverConnected();
void configMarkWifiConnected();
void configClearWifiConnected();
String configTrimSecret(const String &in);
