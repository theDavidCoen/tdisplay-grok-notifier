#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "agent_state.h"
#include "api_client.h"
#include "buttons.h"
#include "config_store.h"
#include "log.h"
#include "pins.h"
#include "portal.h"
#include "serial_cli.h"
#include "ui.h"

enum AppPhase { PHASE_PORTAL = 0, PHASE_CONNECT, PHASE_RUN };

static DeviceConfig gCfg;
static UiModel gUi;
static SemaphoreHandle_t gLock;
static ApiSnapshot gSnap;
static volatile bool gSnapReady = false;

static int gFocus = -1;
static int gOverviewSel = 0;
static bool gOverview = false;
static bool gManual = false;
static uint32_t gManualUntil = 0;
static int gSpotIdx = -1;
static int64_t gSpotUntil = 0;
static RunStatus gPrevRun[12];
static char gPrevId[12][48];
static bool gDimmed = false;
static uint32_t gLastFrame = 0;
static float gAnimT = 0;

static AppPhase gPhase = PHASE_PORTAL;
static int gWifiFails = 0;
static uint32_t gConnectStarted = 0;
static uint32_t gFailHoldUntil = 0;
static uint32_t gLostWifiAt = 0;
static bool gPollerStarted = false;
static bool gNtpStarted = false;
static char gApName[24];
static bool gSerialAnnounced = false;

static const char *kTz = "CET-1CEST,M3.5.0,M10.5.0/3";
static const uint32_t kConnectTimeoutMs = 20000;
static const int kWifiFailLimit = 3;

static void updateClock() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  if (tm.tm_year > 120) {
    strftime(gUi.clockHm, sizeof(gUi.clockHm), "%H:%M", &tm);
    strftime(gUi.dateLine, sizeof(gUi.dateLine), "%a %d %b", &tm);
  } else {
    strlcpy(gUi.clockHm, "--:--", sizeof(gUi.clockHm));
    strlcpy(gUi.dateLine, "", sizeof(gUi.dateLine));
  }
}

static void applyFocus(const ApiSnapshot &snap) {
  time_t now = time(nullptr);
  for (int i = 0; i < snap.count; ++i) {
    RunStatus prev = RUN_UNKNOWN;
    for (int j = 0; j < 12; ++j) {
      if (gPrevId[j][0] && strcmp(gPrevId[j], snap.agents[i].id) == 0) {
        prev = gPrevRun[j];
        break;
      }
    }
    if (shouldSpotlight(prev, snap.agents[i].runStatus)) {
      gSpotIdx = i;
      gSpotUntil = now + 25;
      gOverview = false;
      gManual = false;
    }
  }
  for (int i = 0; i < 12; ++i) {
    gPrevId[i][0] = 0;
    gPrevRun[i] = RUN_UNKNOWN;
  }
  for (int i = 0; i < snap.count && i < 12; ++i) {
    strlcpy(gPrevId[i], snap.agents[i].id, sizeof(gPrevId[i]));
    gPrevRun[i] = snap.agents[i].runStatus;
  }

  if (gManual && millis() < gManualUntil) {
    if (gFocus >= snap.count) gFocus = snap.count ? snap.count - 1 : -1;
    return;
  }
  gManual = false;
  gFocus = chooseAutoFocus(snap.agents, snap.count, now, gSpotIdx, gSpotUntil);
}

static void pollTask(void *) {
  for (;;) {
    ApiSnapshot snap;
    ApiResult r = apiPoll(snap);
    snap.result = r;
    if (gLock && xSemaphoreTake(gLock, pdMS_TO_TICKS(200)) == pdTRUE) {
      gSnap = snap;
      gSnapReady = true;
      xSemaphoreGive(gLock);
    }
    uint32_t waitMs = 12000;
    if (r == API_RATE_LIMITED && snap.retryAfterSec) waitMs = snap.retryAfterSec * 1000;
    if (r == API_NO_WIFI || r == API_UNREACHABLE) waitMs = 8000;
    if (r == API_UNAUTHORIZED || r == API_FORBIDDEN) waitMs = 20000;
    vTaskDelay(pdMS_TO_TICKS(waitMs));
  }
}

static void ensurePoller() {
  if (gPollerStarted) {
    apiSetConfig(gCfg);
    return;
  }
  apiBegin(gCfg);
  gLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(pollTask, "poll", 12288, nullptr, 1, nullptr, 0);
  gPollerStarted = true;
}

static void fillApName() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(gApName, sizeof(gApName), "GrokBuild-%02X%02X", mac[4], mac[5]);
}

static void setStatus(const char *line, const char *detail) {
  strlcpy(gUi.statusLine, line ? line : "", sizeof(gUi.statusLine));
  strlcpy(gUi.statusDetail, detail ? detail : "", sizeof(gUi.statusDetail));
}

static void enterPortal(const char *hint) {
  portalStop();
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP_STA);
  fillApName();
  gPhase = PHASE_PORTAL;
  gUi.mode = MODE_PORTAL;
  strlcpy(gUi.portalAp, gApName, sizeof(gUi.portalAp));
  strlcpy(gUi.portalHint, hint ? hint : "Join this AP to configure", sizeof(gUi.portalHint));
  setStatus("", "");
  portalStart(gCfg, gApName);
  logf("portal: started %s", gApName);
}

static void startConnect() {
  portalStop();
  gPhase = PHASE_CONNECT;
  gConnectStarted = millis();
  gFailHoldUntil = 0;
  gLostWifiAt = 0;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  const char *ssid = gCfg.wifiSsid.length() ? gCfg.wifiSsid.c_str() : "";
  if (ssid[0]) {
    WiFi.begin(ssid, gCfg.wifiPass.c_str());
  } else {
    WiFi.begin();
  }
  gUi.mode = MODE_CONNECTING;
  char line[48];
  snprintf(line, sizeof(line), "Connecting");
  setStatus(line, ssid[0] ? ssid : "saved network");
  logf("wifi: connecting ssid=%s attempt=%d", ssid[0] ? ssid : "(saved)", gWifiFails + 1);
}

static void onWifiUp() {
  gWifiFails = 0;
  gLostWifiAt = 0;
  gPhase = PHASE_RUN;
  logf("wifi: connected ssid=%s ip=%s", WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
  if (!gNtpStarted) {
    configTzTime(kTz, "pool.ntp.org", "time.nist.gov");
    gNtpStarted = true;
  }
  ensurePoller();
  if (!configHasKey(gCfg)) {
    gUi.mode = MODE_BAD_KEY;
    setStatus("No API key", "Portal or serial set-key");
  } else {
    gUi.mode = MODE_LIVE;
    setStatus("", "");
  }
}

static void onWifiFail() {
  gWifiFails++;
  logf("wifi: failed ssid=%s status=%d fails=%d",
       gCfg.wifiSsid.c_str(), (int)WiFi.status(), gWifiFails);
  if (gWifiFails >= kWifiFailLimit) {
    enterPortal("Wi-Fi failed, setup again");
    return;
  }
  gPhase = PHASE_CONNECT;
  gFailHoldUntil = millis() + 1500;
  gUi.mode = MODE_NO_WIFI;
  char detail[64];
  snprintf(detail, sizeof(detail), "Failed, retry %d/%d", gWifiFails + 1, kWifiFailLimit);
  setStatus(gCfg.wifiSsid.length() ? gCfg.wifiSsid.c_str() : "No Wi-Fi", detail);
}

static void clearConfigAndRestart() {
  logLine("config: clearing NVS");
  configClear();
  WiFi.disconnect(true, true);
  delay(80);
  ESP.restart();
}

static void handleSerial() {
  SerialCliAction a = serialCliPoll(gCfg);
  if (a == CLI_RESET || a == CLI_REBOOT) {
    delay(60);
    ESP.restart();
  }
  if (a == CLI_CONFIG_CHANGED) {
    apiSetConfig(gCfg);
    if (configHasWifi(gCfg)) {
      gWifiFails = 0;
      startConnect();
    } else if (gPhase != PHASE_PORTAL) {
      enterPortal("Need Wi-Fi SSID");
    }
  }
}

static void handleButtons() {
  ButtonEvent ev = buttonsPoll();
  if (ev == BTN_BOTH_LONG || ev == BTN_A_HOLD_RESET) {
    clearConfigAndRestart();
    return;
  }
  if (gPhase != PHASE_RUN) return;

  if (ev == BTN_B_LONG) {
    gDimmed = !gDimmed;
    uiSetBrightness(gDimmed ? 12 : 180);
  } else if (ev == BTN_A_SHORT) {
    gManual = true;
    gManualUntil = millis() + 60000;
    int n = gUi.snap.count;
    if (!gOverview) {
      if (n <= 0) {
        gOverview = true;
      } else if (gFocus < 0) {
        gOverview = true;
        gOverviewSel = 0;
      } else if (gFocus + 1 < n) {
        gFocus++;
      } else {
        gOverview = true;
        gOverviewSel = 0;
      }
    } else {
      if (n > 0) gOverviewSel = (gOverviewSel + 1) % n;
    }
  } else if (ev == BTN_B_SHORT) {
    gManual = true;
    gManualUntil = millis() + 60000;
    if (gOverview) {
      gFocus = gOverviewSel;
      gOverview = false;
    } else {
      gOverview = true;
      gOverviewSel = gFocus >= 0 ? gFocus : 0;
    }
  }
}

static void announceSerialIfNeeded() {
  if (!gSerialAnnounced && Serial) {
    gSerialAnnounced = true;
    Serial.println("Grok Build notifier ready");
    Serial.println("USB CDC 115200  help / show-config / reset-config");
  }
}

void setup() {
  logBegin();
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);

  buttonsBegin();
  uiBegin();
  configBegin();
  configLoad(gCfg);
  serialCliBegin();

  logf("boot: ssid=%s key=%s",
       gCfg.wifiSsid.length() ? gCfg.wifiSsid.c_str() : "(unset)",
       configHasKey(gCfg) ? "set" : "unset");

  gUi.mode = MODE_BOOT;
  uiRender(gUi, 0);

  WiFi.persistent(true);
  if (!configHasWifi(gCfg)) {
    enterPortal("Join this AP or use USB serial");
  } else {
    startConnect();
  }
}

void loop() {
  announceSerialIfNeeded();
  handleSerial();
  handleButtons();

  if (gPhase == PHASE_PORTAL) {
    gUi.mode = MODE_PORTAL;
    if (portalPoll()) {
      configLoad(gCfg);
      if (configHasWifi(gCfg)) {
        gWifiFails = 0;
        startConnect();
      } else {
        enterPortal("Wi-Fi SSID missing");
      }
    }
  } else if (gPhase == PHASE_CONNECT) {
    if (gFailHoldUntil) {
      gUi.mode = MODE_NO_WIFI;
      if ((int32_t)(millis() - gFailHoldUntil) >= 0) startConnect();
    } else if (WiFi.status() == WL_CONNECTED) {
      onWifiUp();
    } else if (millis() - gConnectStarted >= kConnectTimeoutMs) {
      onWifiFail();
    } else {
      gUi.mode = MODE_CONNECTING;
    }
  } else {
    if (WiFi.status() != WL_CONNECTED) {
      if (!gLostWifiAt) gLostWifiAt = millis();
      gUi.mode = MODE_NO_WIFI;
      setStatus(gCfg.wifiSsid.c_str(), "Wi-Fi lost, retrying");
      if (millis() - gLostWifiAt > 8000) {
        startConnect();
      }
    } else {
      gLostWifiAt = 0;
      if (gSnapReady && gLock && xSemaphoreTake(gLock, pdMS_TO_TICKS(10)) == pdTRUE) {
        gUi.snap = gSnap;
        gSnapReady = false;
        xSemaphoreGive(gLock);
        applyFocus(gUi.snap);
      }
      if (!configHasKey(gCfg)) {
        gUi.mode = MODE_BAD_KEY;
        setStatus("No API key", "Portal or serial set-key");
      } else if (gUi.snap.result == API_UNAUTHORIZED || gUi.snap.result == API_FORBIDDEN) {
        gUi.mode = MODE_BAD_KEY;
        setStatus("Invalid key", "401/403 — set-key or portal");
      } else if (gUi.snap.result == API_UNREACHABLE || gUi.snap.result == API_BAD_PAYLOAD) {
        gUi.mode = MODE_UNREACHABLE;
        setStatus("", gUi.snap.detail);
      } else if (gUi.snap.result == API_NO_WIFI) {
        gUi.mode = MODE_NO_WIFI;
      } else {
        gUi.mode = MODE_LIVE;
      }
    }
  }

  gUi.focusIndex = gFocus;
  gUi.overview = gOverview;
  gUi.overviewSel = gOverviewSel;
  gUi.dimmed = gDimmed;
  gUi.resetCountdown = buttonsResetCountdown();
  updateClock();

  uint32_t now = millis();
  if (now - gLastFrame >= 50) {
    float dt = (now - gLastFrame) / 1000.f;
    gLastFrame = now;
    gAnimT += dt;
    uiRender(gUi, gAnimT);
  }
}
