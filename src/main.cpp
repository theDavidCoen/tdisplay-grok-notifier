#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>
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
static int gLastRssi = 0;
static uint32_t gNightWakeUntil = 0;
static uint32_t gUnreachSince = 0;
static uint32_t gRateUntil = 0;
static uint32_t gMultiAt = 0;
static bool gWasMulti = false;
static int gPrevActive = -1;
static UiMode gPrevMode = MODE_BOOT;
static UiReaction gReact = REACT_NONE;
static uint32_t gReactStart = 0;
static uint32_t gReactUntil = 0;
static int gPendingNav = 0;  // 1 = A, 2 = B
static uint8_t gBrightness = 180;

static AppPhase gPhase = PHASE_PORTAL;
static int gWifiFails = 0;
static uint32_t gConnectStarted = 0;
static uint32_t gRetryAt = 0;
static uint32_t gBackoffMs = 5000;
static uint32_t gLostWifiAt = 0;
static bool gPollerStarted = false;
static bool gNtpStarted = false;
static bool gWifiEventsReady = false;
static volatile bool gStaConnecting = false;
static volatile bool gStaGotIp = false;
static volatile bool gStaDisconnected = false;
static char gApName[24];
static bool gSerialAnnounced = false;

static const char *kTz = "CET-1CEST,M3.5.0,M10.5.0/3";
static const uint32_t kConnectTimeoutMs = 20000;
static const int kFirstSetupFailLimit = 3;
static const uint32_t kBackoffMinMs = 5000;
static const uint32_t kBackoffMaxMs = 60000;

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

static bool nightHours() {
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  if (tm.tm_year <= 120) return false;
  return tm.tm_hour >= 23 || tm.tm_hour < 7;
}

static void wakeNight() { gNightWakeUntil = millis() + 45000; }

static void applyBrightness(bool night, bool nightIdle) {
  uint8_t bright = 180;
  if (gDimmed) {
    bright = 12;
  } else if (night) {
    bright = nightIdle ? 10 : 56;
  }
  if (bright != gBrightness) {
    gBrightness = bright;
    uiSetBrightness(bright);
  }
}

static void navigateA() {
  gManual = true;
  gManualUntil = millis() + 60000;
  int n = gUi.snap.count;
  if (gUi.multi && !gOverview) {
    gFocus = 0;
    for (int i = 0; i < n; ++i) {
      const AgentView &a = gUi.snap.agents[i];
      if (runIsActive(a.runStatus) ||
          (a.agentStatus == AGENT_ACTIVE && !runIsTerminal(a.runStatus))) {
        gFocus = i;
        break;
      }
    }
    gOverview = false;
    return;
  }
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
  } else if (n > 0) {
    gOverviewSel = (gOverviewSel + 1) % n;
  }
}

static void navigateB() {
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

static void startReaction(UiReaction reaction, int nav) {
  wakeNight();
  gReact = reaction;
  gReactStart = millis();
  gReactUntil = millis() + (reaction == REACT_HOP ? 1300 : 1200);
  gPendingNav = nav;
}

static void finishReactionIfDue() {
  if (!gPendingNav) return;
  if ((int32_t)(millis() - gReactUntil) < 0) return;
  if (gPendingNav == 1) navigateA();
  else if (gPendingNav == 2) navigateB();
  gPendingNav = 0;
  gReact = REACT_NONE;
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
    // A single list miss, or a run/detail timeout, must not replace the last good screen.
    if (r != API_TRANSIENT) {
      if (gLock && xSemaphoreTake(gLock, pdMS_TO_TICKS(200)) == pdTRUE) {
        gSnap = snap;
        gSnapReady = true;
        xSemaphoreGive(gLock);
      }
    }
    uint32_t waitMs = 15000;
    if (r == API_RATE_LIMITED && snap.retryAfterSec) waitMs = snap.retryAfterSec * 1000;
    if (r == API_NO_WIFI) waitMs = 8000;
    if (r == API_TRANSIENT) waitMs = 15000;
    if (r == API_UNREACHABLE) waitMs = 15000;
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
  xTaskCreatePinnedToCore(pollTask, "poll", 16384, nullptr, 1, nullptr, 0);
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

static void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_START:
      logLine("wifi: sta start");
      break;
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      gStaConnecting = true;
      logf("wifi: associated ch=%u", (unsigned)info.wifi_sta_connected.channel);
      break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      gStaGotIp = true;
      gStaConnecting = false;
      gStaDisconnected = false;
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      gStaConnecting = false;
      gStaGotIp = false;
      gStaDisconnected = true;
      logf("wifi: disconnected reason=%u", (unsigned)info.wifi_sta_disconnected.reason);
      break;
    default:
      break;
  }
}

static void wifiEventsBegin() {
  if (gWifiEventsReady) return;
  WiFi.onEvent(onWifiEvent);
  gWifiEventsReady = true;
}

static void applyRadioPolicy() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  wifi_country_t country = {};
  memcpy(country.cc, "IT", 3);
  country.schan = 1;
  country.nchan = 13;
  country.max_tx_power = 20;
  country.policy = WIFI_COUNTRY_POLICY_MANUAL;
  esp_err_t err = esp_wifi_set_country(&country);
  logf("wifi: country IT channels 1-13 err=%d", (int)err);
  WiFi.setAutoReconnect(true);
}

static void stopStaClean() {
  // disconnect(true) turns the radio off so the next begin() is not racing a connect.
  WiFi.setAutoReconnect(false);
  gStaConnecting = false;
  WiFi.disconnect(true);
  uint32_t start = millis();
  while (millis() - start < 1200) {
    wl_status_t st = WiFi.status();
    if (!gStaConnecting &&
        (st == WL_IDLE_STATUS || st == WL_DISCONNECTED || st == WL_NO_SSID_AVAIL ||
         st == WL_CONNECT_FAILED || st == WL_STOPPED)) {
      break;
    }
    delay(40);
  }
  delay(150);
}

struct WifiCand {
  int slot;
  int32_t channel;
  uint8_t bssid[6];
  int rssi;
  bool seen;
};

static WifiCand gCand[kWifiSlots];
static int gCandCount = 0;
static int gCandIdx = 0;

static const char *candidateSsid() {
  if (gCandIdx < 0 || gCandIdx >= gCandCount) return "";
  return gCfg.wifiSsid[gCand[gCandIdx].slot].c_str();
}

static void scanKnownNetworks() {
  gCandCount = 0;
  int bestRssi[kWifiSlots];
  int bestScan[kWifiSlots];
  for (int s = 0; s < kWifiSlots; ++s) {
    bestRssi[s] = -127;
    bestScan[s] = -1;
  }

  int n = WiFi.scanNetworks(false, true);
  for (int i = 0; i < n; ++i) {
    int ch = WiFi.channel(i);
    if (ch < 1 || ch > 13) continue;  // ESP32-S3 is 2.4 GHz only
    String seen = WiFi.SSID(i);
    for (int s = 0; s < kWifiSlots; ++s) {
      if (gCfg.wifiSsid[s].isEmpty() || seen != gCfg.wifiSsid[s]) continue;
      if (WiFi.RSSI(i) > bestRssi[s]) {
        bestRssi[s] = WiFi.RSSI(i);
        bestScan[s] = i;
      }
    }
  }

  bool used[kWifiSlots] = {};
  for (int pass = 0; pass < kWifiSlots; ++pass) {
    int pick = -1;
    for (int s = 0; s < kWifiSlots; ++s) {
      if (used[s] || bestScan[s] < 0) continue;
      if (pick < 0 || bestRssi[s] > bestRssi[pick]) pick = s;
    }
    if (pick < 0) break;
    used[pick] = true;
    WifiCand &c = gCand[gCandCount++];
    c.slot = pick;
    c.channel = WiFi.channel(bestScan[pick]);
    c.rssi = bestRssi[pick];
    c.seen = true;
    const uint8_t *found = WiFi.BSSID(bestScan[pick]);
    if (found) memcpy(c.bssid, found, 6);
    else c.seen = false;
  }
  WiFi.scanDelete();

  // Saved networks that were not in the scan still get a join-by-SSID try.
  for (int s = 0; s < kWifiSlots; ++s) {
    if (used[s] || gCfg.wifiSsid[s].isEmpty()) continue;
    WifiCand &c = gCand[gCandCount++];
    c.slot = s;
    c.channel = 0;
    c.rssi = 0;
    c.seen = false;
    memset(c.bssid, 0, sizeof(c.bssid));
  }
}

static void connectCandidate() {
  gPhase = PHASE_CONNECT;
  gConnectStarted = millis();
  gRetryAt = 0;
  gLostWifiAt = 0;
  gStaGotIp = false;
  gStaDisconnected = false;

  stopStaClean();
  applyRadioPolicy();

  if (gCandIdx < 0 || gCandIdx >= gCandCount) {
    gStaConnecting = true;
    WiFi.begin();
    return;
  }

  const WifiCand &c = gCand[gCandIdx];
  const char *ssid = gCfg.wifiSsid[c.slot].c_str();
  const char *pass = gCfg.wifiPass[c.slot].c_str();
  if (c.seen) {
    gLastRssi = c.rssi;
    logf("wifi: slot=%d ssid=%s ch=%d rssi=%d", c.slot + 1, ssid, (int)c.channel, c.rssi);
    gStaConnecting = true;
    WiFi.begin(ssid, pass, c.channel, c.bssid);
  } else {
    logf("wifi: slot=%d ssid=%s not in scan, joining by SSID", c.slot + 1, ssid);
    gStaConnecting = true;
    WiFi.begin(ssid, pass);
  }
  gUi.mode = configWifiEverConnected() ? MODE_NO_WIFI : MODE_CONNECTING;
  setStatus(configWifiEverConnected() ? "No Wi-Fi" : "Connecting", ssid[0] ? ssid : "saved network");
  logf("wifi: connecting ssid=%s attempt=%d", ssid[0] ? ssid : "(saved)", gWifiFails + 1);
}

static void startConnect() {
  portalStop();
  wifiEventsBegin();
  gPhase = PHASE_CONNECT;
  gRetryAt = 0;
  stopStaClean();
  applyRadioPolicy();
  scanKnownNetworks();
  gCandIdx = 0;
  if (gCandCount == 0) {
    enterPortal("Need Wi-Fi SSID");
    return;
  }
  connectCandidate();
}

static void scheduleRetry(const char *why) {
  gPhase = PHASE_CONNECT;
  gRetryAt = millis() + gBackoffMs;
  gUi.mode = MODE_NO_WIFI;
  char detail[64];
  snprintf(detail, sizeof(detail), "%s, retry in %us", why, (unsigned)((gBackoffMs + 999) / 1000));
  const char *shown = candidateSsid();
  if (!shown[0]) shown = configWifiSsidOrEmpty(gCfg, 0);
  setStatus(shown[0] ? shown : "No Wi-Fi", detail);
  logf("wifi: %s, backoff %u ms", why, (unsigned)gBackoffMs);
  if (gBackoffMs < kBackoffMaxMs) {
    gBackoffMs *= 2;
    if (gBackoffMs > kBackoffMaxMs) gBackoffMs = kBackoffMaxMs;
  }
}

static void onWifiUp() {
  gWifiFails = 0;
  gLostWifiAt = 0;
  gBackoffMs = kBackoffMinMs;
  gRetryAt = 0;
  gStaConnecting = false;
  configMarkWifiConnected();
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
  gStaConnecting = false;
  const char *ssid = candidateSsid();
  logf("wifi: failed ssid=%s status=%d fails=%d",
       ssid[0] ? ssid : "(saved)", (int)WiFi.status(), gWifiFails);
  if (gCandIdx + 1 < gCandCount) {
    gCandIdx++;
    logf("wifi: trying next saved network slot=%d", gCand[gCandIdx].slot + 1);
    connectCandidate();
    return;
  }
  gWifiFails++;
  // After one successful join, never reopen the portal on a drop.
  if (!configWifiEverConnected() && gWifiFails >= kFirstSetupFailLimit) {
    enterPortal("Wi-Fi failed, setup again");
    return;
  }
  scheduleRetry("No Wi-Fi");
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
  if (ev == BTN_B_LONG) {
    wakeNight();
    gDimmed = !gDimmed;
    gBrightness = 0;
    applyBrightness(nightHours(), gUi.nightIdle);
    return;
  }
  if (gPhase != PHASE_RUN) return;
  if (gPendingNav) return;

  if (ev == BTN_A_SHORT) {
    startReaction(REACT_WINK, 1);
  } else if (ev == BTN_B_SHORT) {
    startReaction(REACT_HOP, 2);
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

  logf("boot: wifi1=%s wifi2=%s wifi3=%s key=%s",
       gCfg.wifiSsid[0].length() ? gCfg.wifiSsid[0].c_str() : "(unset)",
       gCfg.wifiSsid[1].length() ? gCfg.wifiSsid[1].c_str() : "(unset)",
       gCfg.wifiSsid[2].length() ? gCfg.wifiSsid[2].c_str() : "(unset)",
       configHasKey(gCfg) ? "set" : "unset");

  gUi.mode = MODE_BOOT;
  uint32_t bootStarted = millis();
  while (millis() - bootStarted < 3600) {
    gUi.bootT = (millis() - bootStarted) / 1000.f;
    uiRender(gUi, gUi.bootT);
    delay(50);
  }

  WiFi.persistent(true);
  wifiEventsBegin();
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
  finishReactionIfDue();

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
    if (gRetryAt) {
      gUi.mode = MODE_NO_WIFI;
      if ((int32_t)(millis() - gRetryAt) >= 0) startConnect();
    } else if (WiFi.status() == WL_CONNECTED || gStaGotIp) {
      onWifiUp();
    } else if (millis() - gConnectStarted >= kConnectTimeoutMs) {
      onWifiFail();
    } else {
      gUi.mode = configWifiEverConnected() ? MODE_NO_WIFI : MODE_CONNECTING;
    }
  } else {
    if (WiFi.status() != WL_CONNECTED) {
      if (!gLostWifiAt) gLostWifiAt = millis();
      gUi.mode = MODE_NO_WIFI;
      String lost = WiFi.SSID();
      setStatus(lost.length() ? lost.c_str() : "No Wi-Fi", "Wi-Fi lost, retrying");
      // Give auto-reconnect a moment. Do not begin() while STA is connecting.
      if (!gStaConnecting && millis() - gLostWifiAt > 4000) {
        gWifiFails = 0;
        scheduleRetry("Wi-Fi lost");
      }
    } else {
      gLostWifiAt = 0;
      if (gSnapReady && gLock && xSemaphoreTake(gLock, pdMS_TO_TICKS(10)) == pdTRUE) {
        gUi.snap = gSnap;
        gSnapReady = false;
        xSemaphoreGive(gLock);
        if (gUi.snap.result == API_RATE_LIMITED) {
          uint32_t waitSec = gUi.snap.retryAfterSec ? gUi.snap.retryAfterSec : 15;
          gRateUntil = millis() + waitSec * 1000UL;
        }
        applyFocus(gUi.snap);
      }
      if (!configHasKey(gCfg)) {
        gUi.mode = MODE_BAD_KEY;
        setStatus("No API key", "Portal or serial set-key");
      } else if (gUi.snap.result == API_UNAUTHORIZED || gUi.snap.result == API_FORBIDDEN) {
        gUi.mode = MODE_BAD_KEY;
        setStatus("Invalid key", "401/403, set-key or portal");
      } else if (gUi.snap.result == API_RATE_LIMITED) {
        gUi.mode = MODE_RATE_LIMITED;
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

  if (WiFi.status() == WL_CONNECTED) gLastRssi = WiFi.RSSI();
  gUi.wifiRssi = gLastRssi;

  if (gUi.mode == MODE_RATE_LIMITED) {
    int left = 0;
    if (gRateUntil) {
      int32_t ms = (int32_t)(gRateUntil - millis());
      left = ms > 0 ? (int)((ms + 999) / 1000) : 0;
    }
    gUi.retrySec = left;
  } else {
    gRateUntil = 0;
  }

  if (gUi.mode == MODE_UNREACHABLE) {
    if (!gUnreachSince) gUnreachSince = millis();
    int left = 15 - (int)((millis() - gUnreachSince) / 1000);
    if (left < 0) {
      gUnreachSince = millis();
      left = 15;
    }
    gUi.retrySec = left;
  } else {
    gUnreachSince = 0;
  }

  bool night = nightHours();
  int active = countActive(gUi.snap.agents, gUi.snap.count);
  bool spot = gSpotIdx >= 0 && time(nullptr) < gSpotUntil;
  bool multi = gUi.mode == MODE_LIVE && !gOverview && !gManual && !spot && active >= 2 && active <= 4;
  if (multi && !gWasMulti) gMultiAt = millis();
  gWasMulti = multi;
  gUi.multi = multi;
  gUi.multiT = multi ? (millis() - gMultiAt) / 1000.f : 0;

  if (gUi.mode != gPrevMode || active != gPrevActive) {
    if (gPrevMode != MODE_BOOT) wakeNight();
    gPrevMode = gUi.mode;
    gPrevActive = active;
  }
  bool woken = gNightWakeUntil && (int32_t)(millis() - gNightWakeUntil) < 0;
  gUi.nightIdle = night && !woken && gUi.mode == MODE_LIVE && !gOverview && active == 0 &&
                  (gFocus < 0 || gUi.snap.count == 0);
  applyBrightness(night, gUi.nightIdle);

  if (gReact != REACT_NONE && gPendingNav) {
    gUi.reaction = gReact;
    gUi.reactionT = (millis() - gReactStart) / 1000.f;
  } else {
    gUi.reaction = REACT_NONE;
    gUi.reactionT = 0;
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
