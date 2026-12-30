#include "config_store.h"

#include <Preferences.h>

static const char *kNs = "grokntf";
static const char *kDefaultBase = "https://api.cursor.com";

// Slot 1 keeps the original keys so an app-only update keeps the saved network.
static const char *kSsidKey[kWifiSlots] = {"wifi_ssid", "wifi_ssid2", "wifi_ssid3"};
static const char *kPassKey[kWifiSlots] = {"wifi_pass", "wifi_pass2", "wifi_pass3"};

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

static void writeSlot(Preferences &p, int slot, const String &ssid, const String &pass) {
  if (slot < 0 || slot >= kWifiSlots) return;
  p.putString(kSsidKey[slot], ssid);
  p.putString(kPassKey[slot], pass);
}

bool configLoad(DeviceConfig &out) {
  Preferences p;
  p.begin(kNs, true);
  out.apiKey = p.getString("api_key", "");
  out.apiBase = p.getString("api_base", kDefaultBase);
  for (int i = 0; i < kWifiSlots; ++i) {
    out.wifiSsid[i] = p.getString(kSsidKey[i], "");
    out.wifiPass[i] = p.getString(kPassKey[i], "");
  }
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
  bool wifiChanged = false;
  for (int i = 0; i < kWifiSlots; ++i) {
    String oldSsid = p.getString(kSsidKey[i], "");
    String oldPass = p.getString(kPassKey[i], "");
    writeSlot(p, i, cfg.wifiSsid[i], cfg.wifiPass[i]);
    if (oldSsid != cfg.wifiSsid[i] || oldPass != cfg.wifiPass[i]) wifiChanged = true;
  }
  if (wifiChanged) p.putBool("wifi_ok", false);
  p.end();
}

void configSaveWifiSlot(int slot, const String &ssid, const String &pass) {
  if (slot < 0 || slot >= kWifiSlots) return;
  Preferences p;
  p.begin(kNs, false);
  String oldSsid = p.getString(kSsidKey[slot], "");
  String oldPass = p.getString(kPassKey[slot], "");
  writeSlot(p, slot, ssid, pass);
  if (oldSsid != ssid || oldPass != pass) p.putBool("wifi_ok", false);
  p.end();
}

int configAddWifi(DeviceConfig &cfg, const String &ssid, const String &pass) {
  if (ssid.isEmpty()) return -1;
  for (int i = 0; i < kWifiSlots; ++i) {
    if (cfg.wifiSsid[i] == ssid) {
      cfg.wifiPass[i] = pass;
      configSaveWifiSlot(i, ssid, pass);
      return i;
    }
  }
  for (int i = 0; i < kWifiSlots; ++i) {
    if (cfg.wifiSsid[i].isEmpty()) {
      cfg.wifiSsid[i] = ssid;
      cfg.wifiPass[i] = pass;
      configSaveWifiSlot(i, ssid, pass);
      return i;
    }
  }
  return -1;
}

bool configDelWifi(DeviceConfig &cfg, int slot1) {
  int slot = slot1 - 1;
  if (slot < 0 || slot >= kWifiSlots) return false;
  if (cfg.wifiSsid[slot].isEmpty()) return false;
  for (int i = slot; i < kWifiSlots - 1; ++i) {
    cfg.wifiSsid[i] = cfg.wifiSsid[i + 1];
    cfg.wifiPass[i] = cfg.wifiPass[i + 1];
  }
  cfg.wifiSsid[kWifiSlots - 1] = "";
  cfg.wifiPass[kWifiSlots - 1] = "";
  Preferences p;
  p.begin(kNs, false);
  for (int i = 0; i < kWifiSlots; ++i) writeSlot(p, i, cfg.wifiSsid[i], cfg.wifiPass[i]);
  p.putBool("wifi_ok", false);
  p.end();
  return true;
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

int configWifiCount(const DeviceConfig &cfg) {
  int n = 0;
  for (int i = 0; i < kWifiSlots; ++i) {
    if (cfg.wifiSsid[i].length()) ++n;
  }
  return n;
}

bool configHasWifi(const DeviceConfig &cfg) { return configWifiCount(cfg) > 0; }

const char *configWifiSsidOrEmpty(const DeviceConfig &cfg, int slot) {
  if (slot < 0 || slot >= kWifiSlots) return "";
  return cfg.wifiSsid[slot].c_str();
}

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
