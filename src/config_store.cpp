#include "config_store.h"

#include <Preferences.h>

static const char *kNs = "grokntf";
static const char *kDefaultBase = "https://api.cursor.com";

void configBegin() {}

bool configLoad(DeviceConfig &out) {
  Preferences p;
  p.begin(kNs, true);
  out.apiKey = p.getString("api_key", "");
  out.apiBase = p.getString("api_base", kDefaultBase);
  p.end();
  if (out.apiBase.isEmpty()) out.apiBase = kDefaultBase;
  while (out.apiBase.endsWith("/")) out.apiBase.remove(out.apiBase.length() - 1);
  return configHasKey(out);
}

void configSave(const DeviceConfig &cfg) {
  Preferences p;
  p.begin(kNs, false);
  p.putString("api_key", cfg.apiKey);
  String base = cfg.apiBase.isEmpty() ? String(kDefaultBase) : cfg.apiBase;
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
