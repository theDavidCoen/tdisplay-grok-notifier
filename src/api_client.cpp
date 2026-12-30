#include "api_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <string.h>
#include <time.h>

#include "log.h"

static DeviceConfig gCfg;
static WiFiClientSecure gTls;
static WiFiClient gPlain;
static HTTPClient gHttp;
static uint32_t gBackoffUntil = 0;
static uint32_t gLastHttpAt = 0;
static int gListFails = 0;

static const uint16_t kHttpTimeoutMs = 15000;
static const int32_t kConnectTimeoutMs = 12000;
static const uint32_t kRequestGapMs = 350;
static const int kListFailLimit = 3;
static const int kMaxDetailFetches = 4;
static const int kMaxRunFetches = 4;

struct AgentCache {
  char id[48];
  char repo[80];
  char latestRunId[48];
  int64_t updatedAt;
  RunStatus lastRun;
  bool used;
};

static AgentCache gCache[16];

static AgentCache *cacheFor(const char *id) {
  for (auto &c : gCache) {
    if (c.used && strcmp(c.id, id) == 0) return &c;
  }
  for (auto &c : gCache) {
    if (!c.used) {
      memset(&c, 0, sizeof(c));
      strncpy(c.id, id, sizeof(c.id) - 1);
      c.used = true;
      return &c;
    }
  }
  memset(&gCache[0], 0, sizeof(gCache[0]));
  strncpy(gCache[0].id, id, sizeof(gCache[0].id) - 1);
  gCache[0].used = true;
  return &gCache[0];
}

void apiBegin(const DeviceConfig &cfg) {
  apiSetConfig(cfg);
  gTls.setTimeout(15);
  gPlain.setTimeout(15);
  // Mozilla CA bundle shipped with the ESP-IDF / Arduino core. Validates the API host.
  gTls.useBuiltinCACertBundle();
  gHttp.setReuse(true);
  gHttp.useHTTP10(false);
  gHttp.setTimeout(kHttpTimeoutMs);
  gHttp.setConnectTimeout(kConnectTimeoutMs);
}

void apiSetConfig(const DeviceConfig &cfg) { gCfg = cfg; }

const char *apiResultText(ApiResult r) {
  switch (r) {
    case API_OK: return "OK";
    case API_NO_WIFI: return "No Wi-Fi";
    case API_UNAUTHORIZED: return "Invalid API key";
    case API_FORBIDDEN: return "API key rejected";
    case API_RATE_LIMITED: return "Rate limited";
    case API_UNREACHABLE: return "API unreachable";
    case API_BAD_PAYLOAD: return "Bad API response";
    case API_TRANSIENT: return "Retrying";
  }
  return "Error";
}

static bool baseIsHttp(const String &base) { return base.startsWith("http://"); }

static void dropConnection() {
  gHttp.setReuse(false);
  gHttp.end();
  gTls.stop();
  gPlain.stop();
  gHttp.setReuse(true);
}

static void paceRequests() {
  if (!gLastHttpAt) return;
  uint32_t elapsed = millis() - gLastHttpAt;
  if (elapsed < kRequestGapMs) delay(kRequestGapMs - elapsed);
}

static int httpGet(const String &url, String &body, uint32_t *retryAfter) {
  paceRequests();
  body = "";
  gHttp.setReuse(true);
  gHttp.useHTTP10(false);
  gHttp.setTimeout(kHttpTimeoutMs);
  gHttp.setConnectTimeout(kConnectTimeoutMs);

  bool okBegin = false;
  if (baseIsHttp(gCfg.apiBase)) {
    okBegin = gHttp.begin(gPlain, url);
  } else {
    okBegin = gHttp.begin(gTls, url);
  }
  if (!okBegin) {
    logf("HTTP -1 begin failed %s", url.c_str());
    dropConnection();
    gLastHttpAt = millis();
    return -1;
  }

  // Never log the key. Bearer is accepted by the Cloud Agents API.
  String auth = String("Bearer ") + gCfg.apiKey;
  gHttp.addHeader("Authorization", auth);
  gHttp.addHeader("Accept", "application/json");
  gHttp.addHeader("Connection", "keep-alive");
  const char *hdrs[] = {"Retry-After"};
  gHttp.collectHeaders(hdrs, 1);

  int code = gHttp.GET();
  if (code > 0) {
    body = gHttp.getString();
    if (retryAfter) {
      String ra = gHttp.header("Retry-After");
      *retryAfter = ra.length() ? (uint32_t)ra.toInt() : 0;
    }
  }
  logf("HTTP %d %s", code, url.c_str());
  if (code <= 0) {
    dropConnection();
  } else {
    gHttp.end();
  }
  gLastHttpAt = millis();
  // Wipe the Authorization copy from RAM as best-effort.
  for (size_t i = 0; i < auth.length(); ++i) auth.setCharAt(i, 'x');
  return code;
}

static ApiResult classify(int code) {
  if (code == 401) return API_UNAUTHORIZED;
  if (code == 403) return API_FORBIDDEN;
  if (code == 429) return API_RATE_LIMITED;
  if (code <= 0) return API_TRANSIENT;
  if (code >= 500) return API_UNREACHABLE;
  if (code != 200) return API_BAD_PAYLOAD;
  return API_OK;
}

static void fillAgentFromList(AgentView &a, JsonObject item) {
  memset(&a, 0, sizeof(a));
  strlcpy(a.id, item["id"] | "", sizeof(a.id));
  strlcpy(a.name, item["name"] | "Agent", sizeof(a.name));
  strlcpy(a.latestRunId, item["latestRunId"] | "", sizeof(a.latestRunId));
  a.agentStatus = parseAgentStatus(item["status"] | "");
  parseIso8601Utc(item["createdAt"] | "", &a.createdAt);
  parseIso8601Utc(item["updatedAt"] | "", &a.updatedAt);
}

static void applyAgentDetail(AgentView &a, JsonObject obj) {
  if (obj["name"].is<const char *>()) {
    strlcpy(a.name, obj["name"].as<const char *>(), sizeof(a.name));
  }
  a.agentStatus = parseAgentStatus(obj["status"] | "");
  if (obj["latestRunId"].is<const char *>()) {
    strlcpy(a.latestRunId, obj["latestRunId"].as<const char *>(), sizeof(a.latestRunId));
  }
  parseIso8601Utc(obj["createdAt"] | "", &a.createdAt);
  parseIso8601Utc(obj["updatedAt"] | "", &a.updatedAt);
  JsonArray repos = obj["repos"].as<JsonArray>();
  if (!repos.isNull() && repos.size() > 0) {
    const char *url = repos[0]["url"] | "";
    shortRepo(url, a.repo, sizeof(a.repo));
  }
}

static void applyRun(AgentView &a, JsonObject obj) {
  a.hasRun = true;
  a.runStatus = parseRunStatus(obj["status"] | "");
  parseIso8601Utc(obj["createdAt"] | "", &a.runCreatedAt);
  parseIso8601Utc(obj["updatedAt"] | "", &a.runUpdatedAt);
  a.durationMs = obj["durationMs"] | 0;
  if (a.repo[0] == 0) {
    JsonArray branches = obj["git"]["branches"].as<JsonArray>();
    if (!branches.isNull() && branches.size() > 0) {
      const char *repoUrl = branches[0]["repoUrl"] | "";
      shortRepo(repoUrl, a.repo, sizeof(a.repo));
    }
  }
}

static void restoreCache(AgentView &a, AgentCache *c) {
  if (c->repo[0]) strlcpy(a.repo, c->repo, sizeof(a.repo));
  if (c->lastRun != RUN_UNKNOWN && strcmp(c->latestRunId, a.latestRunId) == 0) {
    a.runStatus = c->lastRun;
    a.hasRun = true;
  }
}

ApiResult apiPoll(ApiSnapshot &snap) {
  memset(&snap, 0, sizeof(snap));
  snap.result = API_OK;

  if (WiFi.status() != WL_CONNECTED) {
    snap.result = API_NO_WIFI;
    strlcpy(snap.detail, "Wi-Fi disconnected", sizeof(snap.detail));
    return snap.result;
  }

  uint32_t nowMs = millis();
  if (gBackoffUntil && (int32_t)(nowMs - gBackoffUntil) < 0) {
    snap.result = API_RATE_LIMITED;
    snap.retryAfterSec = (gBackoffUntil - nowMs + 999) / 1000;
    strlcpy(snap.detail, "Waiting after 429", sizeof(snap.detail));
    return snap.result;
  }

  String body;
  uint32_t retryAfter = 0;
  String listUrl = gCfg.apiBase + "/v1/agents?limit=12&includeArchived=false";
  int code = httpGet(listUrl, body, &retryAfter);
  ApiResult cr = classify(code);
  if (cr == API_UNAUTHORIZED || cr == API_FORBIDDEN) {
    gListFails = 0;
    snap.result = cr;
    snprintf(snap.detail, sizeof(snap.detail), "HTTP %d", code);
    return cr;
  }
  if (cr == API_RATE_LIMITED) {
    if (retryAfter == 0) retryAfter = 15;
    snap.retryAfterSec = retryAfter;
    gBackoffUntil = millis() + retryAfter * 1000;
    snap.result = cr;
    snprintf(snap.detail, sizeof(snap.detail), "HTTP %d", code);
    return cr;
  }
  if (cr != API_OK) {
    gListFails++;
    logf("list poll failed HTTP %d (%d/%d)", code, gListFails, kListFailLimit);
    if (gListFails >= kListFailLimit) {
      snap.result = API_UNREACHABLE;
      snprintf(snap.detail, sizeof(snap.detail), "List failed %d times", gListFails);
      return API_UNREACHABLE;
    }
    snap.result = API_TRANSIENT;
    snprintf(snap.detail, sizeof(snap.detail), "List retry %d/%d", gListFails, kListFailLimit);
    return API_TRANSIENT;
  }
  gListFails = 0;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  if (err) {
    gListFails++;
    logf("list JSON parse failed (%d/%d)", gListFails, kListFailLimit);
    if (gListFails >= kListFailLimit) {
      snap.result = API_BAD_PAYLOAD;
      strlcpy(snap.detail, "List JSON parse failed", sizeof(snap.detail));
      return snap.result;
    }
    snap.result = API_TRANSIENT;
    return API_TRANSIENT;
  }

  JsonArray items = doc["items"].as<JsonArray>();
  if (items.isNull()) {
    gListFails++;
    if (gListFails >= kListFailLimit) {
      snap.result = API_BAD_PAYLOAD;
      strlcpy(snap.detail, "Missing items[]", sizeof(snap.detail));
      return snap.result;
    }
    snap.result = API_TRANSIENT;
    return API_TRANSIENT;
  }

  int n = 0;
  for (JsonObject item : items) {
    if (n >= 12) break;
    fillAgentFromList(snap.agents[n], item);
    if (snap.agents[n].agentStatus == AGENT_ARCHIVED) continue;
    ++n;
  }
  snap.count = n;

  int detailFetches = 0;
  int runFetches = 0;

  // Active agents first, then recently changed ones.
  for (int pass = 0; pass < 2; ++pass) {
    for (int i = 0; i < n; ++i) {
      AgentView &a = snap.agents[i];
      AgentCache *c = cacheFor(a.id);
      restoreCache(a, c);

      bool changed = c->updatedAt != a.updatedAt || strcmp(c->latestRunId, a.latestRunId) != 0;
      bool active = a.agentStatus == AGENT_ACTIVE || runIsActive(c->lastRun);
      if (pass == 0 && !active) continue;
      if (pass == 1 && active) continue;

      bool needDetail = (a.repo[0] == 0 || changed) && detailFetches < kMaxDetailFetches;
      if (needDetail) {
        String url = gCfg.apiBase + "/v1/agents/" + a.id;
        String dbody;
        uint32_t ra = 0;
        int dc = httpGet(url, dbody, &ra);
        detailFetches++;
        ApiResult dr = classify(dc);
        if (dr == API_UNAUTHORIZED || dr == API_FORBIDDEN) {
          snap.result = dr;
          return dr;
        }
        if (dr == API_RATE_LIMITED) {
          if (ra == 0) ra = 15;
          gBackoffUntil = millis() + ra * 1000;
          snap.retryAfterSec = ra;
          // Keep the list snapshot. A single detail miss is not an outage.
          logf("detail rate limited, keeping last state");
        } else if (dr == API_OK) {
          JsonDocument ddoc;
          if (!deserializeJson(ddoc, dbody)) {
            applyAgentDetail(a, ddoc.as<JsonObject>());
            strlcpy(c->repo, a.repo, sizeof(c->repo));
            c->updatedAt = a.updatedAt;
          }
        } else {
          logf("detail HTTP %d, keeping last state for %s", dc, a.id);
          restoreCache(a, c);
        }
      }

      bool neverFetched = c->latestRunId[0] == 0 && a.latestRunId[0];
      bool needRun = a.latestRunId[0] && runFetches < kMaxRunFetches &&
                     (active || changed || neverFetched);
      if (!needRun) continue;

      String url = gCfg.apiBase + "/v1/agents/" + a.id + "/runs/" + a.latestRunId;
      String rbody;
      uint32_t ra = 0;
      int rc = httpGet(url, rbody, &ra);
      runFetches++;
      ApiResult rr = classify(rc);
      if (rr == API_UNAUTHORIZED || rr == API_FORBIDDEN) {
        snap.result = rr;
        return rr;
      }
      if (rr == API_RATE_LIMITED) {
        if (ra == 0) ra = 15;
        gBackoffUntil = millis() + ra * 1000;
        snap.retryAfterSec = ra;
        logf("run rate limited, keeping last state");
        continue;
      }
      if (rr == API_OK) {
        JsonDocument rdoc;
        if (!deserializeJson(rdoc, rbody)) {
          applyRun(a, rdoc.as<JsonObject>());
          strlcpy(c->latestRunId, a.latestRunId, sizeof(c->latestRunId));
          c->lastRun = a.runStatus;
          c->updatedAt = a.updatedAt;
        }
      } else {
        // -1 connection refused and -11 read timeout are common on run fetches.
        logf("run HTTP %d, keeping last state for %s", rc, a.id);
        restoreCache(a, c);
      }
    }
  }

  snap.result = API_OK;
  return API_OK;
}
