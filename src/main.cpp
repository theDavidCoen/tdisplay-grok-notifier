#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "agent_state.h"
#include "api_client.h"
#include "buttons.h"
#include "config_store.h"
#include "pins.h"
#include "portal.h"
#include "ui.h"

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

static const char *kTz = "CET-1CEST,M3.5.0,M10.5.0/3";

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
  // Detect newly finished / errored runs for spotlight.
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

static void startPortal() {
  char ap[24];
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(ap, sizeof(ap), "GrokBuild-%02X%02X", mac[4], mac[5]);
  gUi.mode = MODE_PORTAL;
  strlcpy(gUi.portalAp, ap, sizeof(gUi.portalAp));
  strlcpy(gUi.portalHint, "Join this AP to configure", sizeof(gUi.portalHint));
  uiRender(gUi, 0);
  portalRun(gCfg, ap);
}

static bool connectWifi() {
  gUi.mode = MODE_CONNECTING;
  uiRender(gUi, 0);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin();
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(200);
  }
  return WiFi.status() == WL_CONNECTED;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);

  buttonsBegin();
  uiBegin();
  configBegin();
  configLoad(gCfg);

  gUi.mode = MODE_BOOT;
  uiRender(gUi, 0);

  bool reset = false;
  if (buttonsBothDown()) {
    gUi.mode = MODE_BOOT;
    uiRender(gUi, 0);
    reset = buttonsHeldAtBoot(5000);
  }
  if (reset) {
    configClear();
    WiFi.disconnect(true, true);
    gCfg = DeviceConfig{};
    Serial.println("Config cleared");
  }

  if (!configHasKey(gCfg) || WiFi.SSID().isEmpty()) {
    startPortal();
    configLoad(gCfg);
  }

  if (!connectWifi()) {
    // Offer the portal again if STA failed.
    startPortal();
    connectWifi();
  }

  configTzTime(kTz, "pool.ntp.org", "time.nist.gov");
  apiBegin(gCfg);

  gLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(pollTask, "poll", 12288, nullptr, 1, nullptr, 0);

  gUi.mode = MODE_LIVE;
}

void loop() {
  ButtonEvent ev = buttonsPoll();
  if (ev == BTN_BOTH_LONG) {
    configClear();
    WiFi.disconnect(true, true);
    ESP.restart();
  } else if (ev == BTN_B_LONG) {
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

  if (gSnapReady && gLock && xSemaphoreTake(gLock, pdMS_TO_TICKS(10)) == pdTRUE) {
    gUi.snap = gSnap;
    gSnapReady = false;
    xSemaphoreGive(gLock);
    applyFocus(gUi.snap);
  }

  if (WiFi.status() != WL_CONNECTED) {
    gUi.mode = MODE_NO_WIFI;
  } else if (gUi.snap.result == API_UNAUTHORIZED || gUi.snap.result == API_FORBIDDEN) {
    gUi.mode = MODE_BAD_KEY;
  } else if (gUi.snap.result == API_UNREACHABLE || gUi.snap.result == API_BAD_PAYLOAD) {
    gUi.mode = MODE_UNREACHABLE;
  } else {
    gUi.mode = MODE_LIVE;
  }

  gUi.focusIndex = gFocus;
  gUi.overview = gOverview;
  gUi.overviewSel = gOverviewSel;
  gUi.dimmed = gDimmed;
  updateClock();

  uint32_t now = millis();
  if (now - gLastFrame >= 50) {
    float dt = (now - gLastFrame) / 1000.f;
    gLastFrame = now;
    gAnimT += dt;
    uiRender(gUi, gAnimT);
  }
}
