#include "portal.h"

#include <WiFi.h>
#include <WiFiManager.h>
#include <string.h>

#include "log.h"

static DeviceConfig *gCfgPtr = nullptr;
static WiFiManager *gWm = nullptr;
static char gApiKeyBuf[kApiKeyMax + 1];
static char gApiBaseBuf[kApiBaseMax + 1];
// WiFiManagerParameter has a virtual method and a non-virtual destructor, so keep
// these alive for the whole firmware lifetime instead of deleting them.
static WiFiManagerParameter gKeyParam(
    "apikey", "Grok Build API key (leave blank to keep)", gApiKeyBuf, kApiKeyMax,
    "type=\"password\" maxlength=\"512\" autocomplete=\"off\"");
static WiFiManagerParameter gBaseParam("apibase", "API base URL", gApiBaseBuf, kApiBaseMax);
static bool gActive = false;
static bool gSaved = false;
static uint32_t gSavedAt = 0;

static void captureWifiFromForm() {
  if (!gCfgPtr || !gWm || !gWm->server) return;
  String ssid = gWm->server->arg("s");
  String pass = gWm->server->arg("p");
  ssid.trim();
  if (ssid.isEmpty()) return;
  if (ssid.length() > kSsidMax) ssid = ssid.substring(0, kSsidMax);
  String prevSsid = gCfgPtr->wifiSsid;
  gCfgPtr->wifiSsid = ssid;
  // Blank password on a reconfigure of the same SSID keeps the stored password.
  if (pass.length() == 0 && gCfgPtr->wifiPass.length() && ssid == prevSsid) {
    return;
  }
  gCfgPtr->wifiPass = pass;
}

static void persistPortalValues() {
  if (!gCfgPtr) return;
  captureWifiFromForm();

  String key = configTrimSecret(String(gKeyParam.getValue()));
  String base = String(gBaseParam.getValue());
  base.trim();
  if (base.isEmpty()) base = "https://api.cursor.com";
  if (key.length() > kApiKeyMax) key = key.substring(0, kApiKeyMax);
  // An empty key field keeps a previously stored key.
  if (key.length() >= 8) gCfgPtr->apiKey = key;
  gCfgPtr->apiBase = base;

  if (gCfgPtr->wifiSsid.isEmpty() && gWm) {
    String savedSsid = gWm->getWiFiSSID(true);
    if (savedSsid.length()) {
      gCfgPtr->wifiSsid = savedSsid;
      gCfgPtr->wifiPass = gWm->getWiFiPass(true);
    }
  }

  configSave(*gCfgPtr);
  gSaved = true;
  gSavedAt = millis();
  logf("portal: saved ssid=%s key=%s key_len=%u",
       gCfgPtr->wifiSsid.length() ? gCfgPtr->wifiSsid.c_str() : "(unset)",
       configHasKey(*gCfgPtr) ? "set" : "unset",
       (unsigned)gCfgPtr->apiKey.length());
}

void portalStart(DeviceConfig &cfg, const char *apName) {
  portalStop();
  gCfgPtr = &cfg;
  gSaved = false;
  gSavedAt = 0;
  memset(gApiKeyBuf, 0, sizeof(gApiKeyBuf));
  memset(gApiBaseBuf, 0, sizeof(gApiBaseBuf));
  // Do not echo the stored key back into the HTML form.
  gApiKeyBuf[0] = 0;
  strlcpy(gApiBaseBuf,
          cfg.apiBase.length() ? cfg.apiBase.c_str() : "https://api.cursor.com",
          sizeof(gApiBaseBuf));

  gKeyParam.setValue("", kApiKeyMax);
  gBaseParam.setValue(gApiBaseBuf, kApiBaseMax);

  gWm = new WiFiManager();
  gWm->setDebugOutput(false);
  gWm->setConfigPortalBlocking(false);
  gWm->setBreakAfterConfig(true);
  gWm->setConnectTimeout(12);
  gWm->setSaveConnectTimeout(12);
  gWm->setConfigPortalTimeout(0);
  gWm->setTitle("Grok Build notifier");
  gWm->addParameter(&gKeyParam);
  gWm->addParameter(&gBaseParam);
  gWm->setPreSaveConfigCallback([]() { captureWifiFromForm(); });
  gWm->setSaveParamsCallback([]() { persistPortalValues(); });
  gWm->setSaveConfigCallback([]() { persistPortalValues(); });

  logf("portal: AP %s  key field max %u", apName, (unsigned)kApiKeyMax);
  WiFi.mode(WIFI_AP_STA);
  gWm->startConfigPortal(apName);
  gActive = true;
}

bool portalActive() { return gActive; }
bool portalSaved() { return gSaved; }

bool portalPoll() {
  if (!gActive || !gWm) return false;
  gWm->process();
  if (gSaved && gSavedAt && millis() - gSavedAt > 600) {
    portalStop();
    return true;
  }
  return false;
}

void portalStop() {
  if (gWm) {
    gWm->stopConfigPortal();
    delete gWm;
    gWm = nullptr;
  }
  gActive = false;
}
