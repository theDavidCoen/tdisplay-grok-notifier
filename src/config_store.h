#pragma once

#include <Arduino.h>

static constexpr size_t kApiKeyMax = 512;
static constexpr size_t kApiBaseMax = 120;
static constexpr size_t kSsidMax = 32;
static constexpr size_t kWifiPassMax = 64;

struct DeviceConfig {
  String apiKey;
  String apiBase;  // default https://api.cursor.com
  String wifiSsid;
  String wifiPass;
};

void configBegin();
bool configLoad(DeviceConfig &out);
void configSave(const DeviceConfig &cfg);
void configSaveWifi(const String &ssid, const String &pass);
void configSaveKey(const String &key);
void configSaveUrl(const String &url);
void configClear();
bool configHasKey(const DeviceConfig &cfg);
bool configHasWifi(const DeviceConfig &cfg);
bool configWifiEverConnected();
void configMarkWifiConnected();
void configClearWifiConnected();
String configTrimSecret(const String &in);
