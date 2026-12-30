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
static char gSsid2Buf[kSsidMax + 1];
static char gPass2Buf[kWifiPassMax + 1];
static char gSsid3Buf[kSsidMax + 1];
static char gPass3Buf[kWifiPassMax + 1];
static WiFiManagerParameter gSsid2Param("ssid2", "Wi-Fi 2 SSID (optional)", gSsid2Buf, kSsidMax);
static WiFiManagerParameter gPass2Param("pass2", "Wi-Fi 2 password", gPass2Buf, kWifiPassMax,
                                        "type=\"password\" maxlength=\"64\" autocomplete=\"off\"");
static WiFiManagerParameter gSsid3Param("ssid3", "Wi-Fi 3 SSID (optional)", gSsid3Buf, kSsidMax);
static WiFiManagerParameter gPass3Param("pass3", "Wi-Fi 3 password", gPass3Buf, kWifiPassMax,
                                        "type=\"password\" maxlength=\"64\" autocomplete=\"off\"");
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
  String prevSsid = gCfgPtr->wifiSsid[0];
  gCfgPtr->wifiSsid[0] = ssid;
  // Blank password on a reconfigure of the same SSID keeps the stored password.
  if (pass.length() == 0 && gCfgPtr->wifiPass[0].length() && ssid == prevSsid) {
    return;
  }
  gCfgPtr->wifiPass[0] = pass;
}

static void captureOptionalSlot(int slot, const char *ssidValue, const char *passValue) {
  if (!gCfgPtr || slot < 1 || slot >= kWifiSlots) return;
  String ssid = ssidValue ? String(ssidValue) : String();
  String pass = passValue ? String(passValue) : String();
  ssid.trim();
  if (ssid.length() > kSsidMax) ssid = ssid.substring(0, kSsidMax);
  if (ssid.isEmpty()) {
    gCfgPtr->wifiSsid[slot] = "";
    gCfgPtr->wifiPass[slot] = "";
    return;
  }
  String prevSsid = gCfgPtr->wifiSsid[slot];
  gCfgPtr->wifiSsid[slot] = ssid;
  if (pass.length() == 0 && gCfgPtr->wifiPass[slot].length() && ssid == prevSsid) return;
  gCfgPtr->wifiPass[slot] = pass;
}

static void persistPortalValues() {
  if (!gCfgPtr) return;
  captureWifiFromForm();
  if (gWm && gWm->server) {
    String ssid2 = gWm->server->arg("ssid2");
    String pass2 = gWm->server->arg("pass2");
    String ssid3 = gWm->server->arg("ssid3");
    String pass3 = gWm->server->arg("pass3");
    captureOptionalSlot(1, ssid2.c_str(), pass2.c_str());
    captureOptionalSlot(2, ssid3.c_str(), pass3.c_str());
  } else {
    captureOptionalSlot(1, gSsid2Param.getValue(), gPass2Param.getValue());
    captureOptionalSlot(2, gSsid3Param.getValue(), gPass3Param.getValue());
  }

  String key = configTrimSecret(String(gKeyParam.getValue()));
  String base = String(gBaseParam.getValue());
  base.trim();
  if (base.isEmpty()) base = "https://api.cursor.com";
  if (key.length() > kApiKeyMax) key = key.substring(0, kApiKeyMax);
  // An empty key field keeps a previously stored key.
  if (key.length() >= 8) gCfgPtr->apiKey = key;
  gCfgPtr->apiBase = base;

  if (gCfgPtr->wifiSsid[0].isEmpty() && gWm) {
    String savedSsid = gWm->getWiFiSSID(true);
    if (savedSsid.length()) {
      gCfgPtr->wifiSsid[0] = savedSsid;
      gCfgPtr->wifiPass[0] = gWm->getWiFiPass(true);
    }
  }

  configSave(*gCfgPtr);
  gSaved = true;
  gSavedAt = millis();
  logf("portal: saved ssid=%s key=%s key_len=%u",
       gCfgPtr->wifiSsid[0].length() ? gCfgPtr->wifiSsid[0].c_str() : "(unset)",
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
  memset(gSsid2Buf, 0, sizeof(gSsid2Buf));
  memset(gPass2Buf, 0, sizeof(gPass2Buf));
  memset(gSsid3Buf, 0, sizeof(gSsid3Buf));
  memset(gPass3Buf, 0, sizeof(gPass3Buf));
  strlcpy(gSsid2Buf, cfg.wifiSsid[1].c_str(), sizeof(gSsid2Buf));
  strlcpy(gSsid3Buf, cfg.wifiSsid[2].c_str(), sizeof(gSsid3Buf));
  // Do not echo the stored key back into the HTML form.
  gApiKeyBuf[0] = 0;
  strlcpy(gApiBaseBuf,
          cfg.apiBase.length() ? cfg.apiBase.c_str() : "https://api.cursor.com",
          sizeof(gApiBaseBuf));

  gKeyParam.setValue("", kApiKeyMax);
  gBaseParam.setValue(gApiBaseBuf, kApiBaseMax);
  gSsid2Param.setValue(gSsid2Buf, kSsidMax);
  gPass2Param.setValue("", kWifiPassMax);
  gSsid3Param.setValue(gSsid3Buf, kSsidMax);
  gPass3Param.setValue("", kWifiPassMax);

  gWm = new WiFiManager();
  gWm->setDebugOutput(false);
  gWm->setConfigPortalBlocking(false);
  gWm->setBreakAfterConfig(true);
  gWm->setConnectTimeout(12);
  gWm->setSaveConnectTimeout(12);
  gWm->setConfigPortalTimeout(0);
  gWm->setTitle("Grok Build notifier");
  gWm->addParameter(&gSsid2Param);
  gWm->addParameter(&gPass2Param);
  gWm->addParameter(&gSsid3Param);
  gWm->addParameter(&gPass3Param);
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
