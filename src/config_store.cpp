#include "config_store.h"

#include <Preferences.h>

static const char *kNs = "grokntf";
static const char *kDefaultBase = "https://api.cursor.com";

void configBegin() {}

String configTrimSecret(const String &in) {
  String s = in;
  s.trim();
  // Drop a UTF-8 BOM if a paste included one.
  if (s.length() >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB &&
      (uint8_t)s[2] == 0xBF) {
    s.remove(0, 3);
    s.trim();
  }
  return s;
}

bool configLoad(DeviceConfig &out) {
  Preferences p;
  p.begin(kNs, true);
  out.apiKey = p.getString("api_key", "");
  out.apiBase = p.getString("api_base", kDefaultBase);
  out.wifiSsid = p.getString("wifi_ssid", "");
  out.wifiPass = p.getString("wifi_pass", "");
  p.end();
  if (out.apiBase.isEmpty()) out.apiBase = kDefaultBase;
  while (out.apiBase.endsWith("/")) out.apiBase.remove(out.apiBase.length() - 1);
  out.apiKey = configTrimSecret(out.apiKey);
  return configHasKey(out);
}

void configSave(const DeviceConfig &cfg) {
  Preferences p;
  p.begin(kNs, false);
  p.putString("api_key", configTrimSecret(cfg.apiKey));
  String base = cfg.apiBase.isEmpty() ? String(kDefaultBase) : cfg.apiBase;
  while (base.endsWith("/")) base.remove(base.length() - 1);
  p.putString("api_base", base);
  if (cfg.wifiSsid.length()) {
    String oldSsid = p.getString("wifi_ssid", "");
    String oldPass = p.getString("wifi_pass", "");
    p.putString("wifi_ssid", cfg.wifiSsid);
    p.putString("wifi_pass", cfg.wifiPass);
    if (oldSsid != cfg.wifiSsid || oldPass != cfg.wifiPass) p.putBool("wifi_ok", false);
  }
  p.end();
}

void configSaveWifi(const String &ssid, const String &pass) {
  Preferences p;
  p.begin(kNs, false);
  String oldSsid = p.getString("wifi_ssid", "");
  String oldPass = p.getString("wifi_pass", "");
  p.putString("wifi_ssid", ssid);
  p.putString("wifi_pass", pass);
  if (oldSsid != ssid || oldPass != pass) p.putBool("wifi_ok", false);
  p.end();
}

void configSaveKey(const String &key) {
  Preferences p;
  p.begin(kNs, false);
  p.putString("api_key", configTrimSecret(key));
  p.end();
}

void configSaveUrl(const String &url) {
  Preferences p;
  p.begin(kNs, false);
  String base = url.isEmpty() ? String(kDefaultBase) : url;
  while (base.endsWith("/")) base.remove(base.length() - 1);
  p.putString("api_base", base);
  p.end();
}

void configClear() {
  Preferences p;
  p.begin(kNs, false);
  p.clear();
  p.end();
}

bool configHasKey(const DeviceConfig &cfg) { return cfg.apiKey.length() >= 8; }
bool configHasWifi(const DeviceConfig &cfg) { return cfg.wifiSsid.length() > 0; }

bool configWifiEverConnected() {
  Preferences p;
  p.begin(kNs, true);
  bool ok = p.getBool("wifi_ok", false);
  p.end();
  return ok;
}

void configMarkWifiConnected() {
  Preferences p;
  p.begin(kNs, false);
  p.putBool("wifi_ok", true);
  p.end();
}

void configClearWifiConnected() {
  Preferences p;
  p.begin(kNs, false);
  p.putBool("wifi_ok", false);
  p.end();
}
