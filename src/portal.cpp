#include "portal.h"

#include <WiFi.h>
#include <WiFiManager.h>
#include <string.h>

#include "ui.h"

static DeviceConfig *gCfgPtr = nullptr;
static char gApiKeyBuf[120];
static char gApiBaseBuf[96];

static void saveParams(WiFiManager *wm, WiFiManagerParameter *keyParam,
                       WiFiManagerParameter *baseParam) {
  (void)wm;
  if (!gCfgPtr) return;
  gCfgPtr->apiKey = keyParam->getValue();
  gCfgPtr->apiBase = baseParam->getValue();
  if (gCfgPtr->apiBase.isEmpty()) gCfgPtr->apiBase = "https://api.cursor.com";
  configSave(*gCfgPtr);
}

bool portalRun(DeviceConfig &cfg, const char *apName) {
  gCfgPtr = &cfg;
  strlcpy(gApiKeyBuf, cfg.apiKey.c_str(), sizeof(gApiKeyBuf));
  strlcpy(gApiBaseBuf,
          cfg.apiBase.length() ? cfg.apiBase.c_str() : "https://api.cursor.com",
          sizeof(gApiBaseBuf));

  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setConfigPortalTimeout(300);
  wm.setConnectTimeout(20);
  wm.setTitle("Grok Build notifier");

  WiFiManagerParameter keyParam("apikey", "Grok Build API key", gApiKeyBuf,
                                sizeof(gApiKeyBuf) - 1, "type=\"password\"");
  WiFiManagerParameter baseParam("apibase", "API base URL", gApiBaseBuf,
                                 sizeof(gApiBaseBuf) - 1);
  wm.addParameter(&keyParam);
  wm.addParameter(&baseParam);

  UiModel model{};
  model.mode = MODE_PORTAL;
  strlcpy(model.portalAp, apName, sizeof(model.portalAp));
  strlcpy(model.portalHint, "Enter Wi-Fi and API key", sizeof(model.portalHint));
  uiRender(model, 0);

  bool ok = wm.startConfigPortal(apName);
  cfg.apiKey = keyParam.getValue();
  cfg.apiBase = baseParam.getValue();
  if (cfg.apiBase.isEmpty()) cfg.apiBase = "https://api.cursor.com";
  if (cfg.apiKey.length() >= 8) {
    configSave(cfg);
    return true;
  }
  (void)ok;
  (void)saveParams;
  return configHasKey(cfg);
}
